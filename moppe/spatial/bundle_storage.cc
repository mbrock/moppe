#include <moppe/spatial/bundle_storage.hh>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <functional>
#include <memory>
#include <zstd.h>

#if defined(MOPPE_SPATIAL_USE_MMAP)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace moppe::spatial::detail {
  using nanoarrow::UniqueBuffer;
  using nanoarrow::ipc::UniqueEncoder;
  using nanoarrow::ipc::UniqueInputStream;
  using nanoarrow::ipc::UniqueOutputStream;
  using nanoarrow::ipc::UniqueWriter;

  ArrowStringView arrow_string_view (std::string_view value) {
    return { value.data (), static_cast<std::int64_t> (value.size ()) };
  }

  bool set_metadata (ArrowSchema& schema, const Metadata& entries) {
    UniqueBuffer metadata;
    if (!ok (ArrowMetadataBuilderInit (metadata.get (), nullptr)))
      return false;
    for (const auto& [key, value] : entries)
      if (!ok (ArrowMetadataBuilderAppend (metadata.get (),
                                           arrow_string_view (key),
                                           arrow_string_view (value))))
        return false;
    return ok (ArrowSchemaSetMetadata (
      &schema, reinterpret_cast<const char*> (metadata->data)));
  }

  std::optional<std::string_view> metadata_value (const ArrowSchema& schema,
                                                  std::string_view key) {
    if (!schema.metadata ||
        !ArrowMetadataHasKey (schema.metadata, arrow_string_view (key)))
      return std::nullopt;
    ArrowStringView value {};
    if (!ok (ArrowMetadataGetValue (
          schema.metadata, arrow_string_view (key), &value)))
      return std::nullopt;
    return std::string_view (value.data,
                             static_cast<std::size_t> (value.size_bytes));
  }

  bool metadata_matches (const ArrowSchema& schema, const Metadata& expected) {
    for (const auto& [key, value] : expected)
      if (metadata_value (schema, key) != value)
        return false;
    return true;
  }

  std::string fixed_axis_name (std::size_t axis, std::size_t extent) {
    constexpr std::array<const char*, 4> names { "x", "y", "z", "w" };
    if (extent <= names.size ())
      return names[axis];
    return std::to_string (axis);
  }

  std::string fixed_vector_storage_name (std::size_t extent) {
    return std::format ("{}[{}]", fixed16_storage, extent);
  }

  template <typename Integer>
  std::optional<Integer> parse_integer (std::string_view text) {
    Integer value {};
    const auto [end, error] =
      std::from_chars (text.data (), text.data () + text.size (), value);
    if (error != std::errc () || end != text.data () + text.size ())
      return std::nullopt;
    return value;
  }

  std::optional<Fixed16> parse_fixed16_grid (const ArrowSchema& field) {
    const std::optional exponent = metadata_value (field, fixed_exponent_key);
    const std::optional origin = metadata_value (field, fixed_origin_key);
    if (!exponent || !origin)
      return std::nullopt;
    const std::optional e = parse_integer<int> (*exponent);
    const std::optional o = parse_integer<std::int64_t> (*origin);
    if (!e || !o)
      return std::nullopt;
    return Fixed16 { *e, *o };
  }

  Metadata fixed16_grid_metadata (const Fixed16& grid) {
    return {
      { std::string (fixed_exponent_key), std::to_string (grid.exponent) },
      { std::string (fixed_origin_key), std::to_string (grid.origin) },
    };
  }

  bool schema_shape_matches (const ArrowSchema& actual,
                             const ArrowSchema& expected) {
    if (!actual.format || !expected.format ||
        std::string_view (actual.format) != expected.format ||
        actual.flags != expected.flags ||
        actual.n_children != expected.n_children)
      return false;
    if ((actual.name || expected.name) &&
        (!actual.name || !expected.name ||
         std::string_view (actual.name) != expected.name))
      return false;
    for (std::int64_t child = 0; child < actual.n_children; ++child)
      if (!actual.children || !expected.children || !actual.children[child] ||
          !expected.children[child] ||
          !schema_shape_matches (*actual.children[child],
                                 *expected.children[child]))
        return false;
    return true;
  }

  std::string hex_encode (std::string_view bytes) {
    constexpr std::string_view digits = "0123456789abcdef";
    std::string encoded;
    encoded.reserve (bytes.size () * 2);
    for (const unsigned char byte : bytes) {
      encoded.push_back (digits[byte >> 4]);
      encoded.push_back (digits[byte & 0x0f]);
    }
    return encoded;
  }

  std::optional<std::string> hex_decode (std::string_view encoded) {
    const auto nibble = [] (char digit) -> std::optional<unsigned char> {
      if (digit >= '0' && digit <= '9')
        return static_cast<unsigned char> (digit - '0');
      if (digit >= 'a' && digit <= 'f')
        return static_cast<unsigned char> (digit - 'a' + 10);
      return std::nullopt;
    };
    if (encoded.size () % 2 != 0)
      return std::nullopt;

    std::string bytes;
    bytes.reserve (encoded.size () / 2);
    for (std::size_t index = 0; index < encoded.size (); index += 2) {
      const std::optional high = nibble (encoded[index]);
      const std::optional low = nibble (encoded[index + 1]);
      if (!high || !low)
        return std::nullopt;
      bytes.push_back (
        static_cast<char> (static_cast<unsigned char> (*high << 4) | *low));
    }
    return bytes;
  }

  constexpr std::int64_t round_up_8 (std::int64_t size) noexcept {
    return (size + 7) & ~std::int64_t { 7 };
  }

  bool write_all (std::ostream& out, const void* data, std::size_t n) {
    if (n == 0)
      return true;
    out.write (static_cast<const char*> (data),
               static_cast<std::streamsize> (n));
    return static_cast<bool> (out);
  }

  // One entry per IPC buffer, including absent validity bitmaps. First
  // measure the plain layout. For Zstd, rewrite the fixed-size header
  // with the actual lengths after streaming the body to a seekable file.
  struct BatchLayout {
    struct Buffer {
      ArrowBufferView source;
      std::int64_t length;
    };
    std::vector<Buffer> buffers;
    std::size_t cursor = 0;

    static ArrowErrorCode measure (ArrowBufferView source,
                                   ArrowIpcEncoder*,
                                   ArrowIpcBufferEncoder* encoder,
                                   std::int64_t* offset,
                                   std::int64_t* length,
                                   ArrowError*) {
      auto& layout = *static_cast<BatchLayout*> (encoder->encode_buffer_state);
      if (layout.cursor == layout.buffers.size ()) {
        try {
          layout.buffers.push_back ({ source, source.size_bytes });
        } catch (...) {
          return ENOMEM;
        }
      }
      *offset = encoder->body_length;
      *length = layout.buffers[layout.cursor++].length;
      encoder->body_length += round_up_8 (*length);
      return NANOARROW_OK;
    }
  };

  // Arrow IPC uses an independent frame per nonempty buffer, prefixed
  // with its original byte count. Bound scratch space even for 8K maps.
  bool write_compressed (std::ostream& out,
                         BatchLayout::Buffer& buffer,
                         ZSTD_CCtx* context,
                         std::vector<char>& scratch) {
    const auto size = buffer.source.size_bytes;
    if (!write_all (out, &size, sizeof size))
      return false;
    buffer.length = sizeof size;
    ZSTD_inBuffer input { buffer.source.data.data,
                          static_cast<std::size_t> (size),
                          0 };
    for (;;) {
      ZSTD_outBuffer output { scratch.data (), scratch.size (), 0 };
      const auto remaining =
        ZSTD_compressStream2 (context, &output, &input, ZSTD_e_end);
      if (ZSTD_isError (remaining) ||
          !write_all (out, scratch.data (), output.pos))
        return false;
      buffer.length += output.pos;
      if (!remaining)
        return true;
    }
  }

  bool write_ipc_stream_streaming (std::ostream& out,
                                   const ArrowSchema& schema,
                                   ArrowArrayView& view,
                                   ArrowError& error,
                                   Compression compression) {
    UniqueEncoder encoder;
    UniqueBuffer header;
    if (!ok (ArrowIpcEncoderInit (encoder.get ())) ||
        !ok (ArrowIpcEncoderEncodeSchema (encoder.get (), &schema, &error)) ||
        !ok (
          ArrowIpcEncoderFinalizeBuffer (encoder.get (), 1, header.get ())) ||
        !write_all (out, header->data, header->size_bytes))
      return false;

    const bool compress = compression == Compression::zstd;
    BatchLayout layout;
    const auto write_header = [&] {
      layout.cursor = 0;
      ArrowIpcBufferEncoder body { BatchLayout::measure, &layout, 0, compress };
      return ok (ArrowBufferResize (header.get (), 0, 0)) &&
             ok (ArrowIpcEncoderEncodeRecordBatch (
               encoder.get (), &body, &view, &error)) &&
             ok (ArrowIpcEncoderFinalizeBuffer (
               encoder.get (), 1, header.get ())) &&
             write_all (out, header->data, header->size_bytes);
    };

    const auto start = compress ? out.tellp () : std::streampos (0);
    if (start == std::streampos (-1) || !write_header ())
      return false;
    const auto header_size = header->size_bytes;
    std::unique_ptr<ZSTD_CCtx, decltype (&ZSTD_freeCCtx)> context (
      compress ? ZSTD_createCCtx () : nullptr, ZSTD_freeCCtx);
    std::vector<char> scratch;
    if (compress) {
      if (!context ||
          ZSTD_isError (ZSTD_CCtx_setParameter (
            context.get (), ZSTD_c_compressionLevel, 1)) ||
          ZSTD_isError (
            ZSTD_CCtx_setParameter (context.get (), ZSTD_c_checksumFlag, 1)))
        return false;
      scratch.resize (ZSTD_CStreamOutSize ());
    }

    static constexpr std::array<std::uint8_t, 8> zeros {};
    for (auto& buffer : layout.buffers) {
      if (!buffer.length)
        continue;
      if (compress) {
        if (!write_compressed (out, buffer, context.get (), scratch))
          return false;
      } else if (!write_all (out, buffer.source.data.data, buffer.length))
        return false;
      const auto pad = round_up_8 (buffer.length) - buffer.length;
      if (!write_all (out, zeros.data (), pad))
        return false;
    }
    if (compress) {
      const auto end = out.tellp ();
      if (!out.seekp (start) || !write_header () ||
          header->size_bytes != header_size || !out.seekp (end))
        return false;
    }
    static constexpr std::array<std::int32_t, 2> eos { -1, 0 };
    return write_all (out, eos.data (), sizeof (eos));
  }

  bool write_ipc_stream_buffered (std::ostream& out,
                                  const ArrowSchema& schema,
                                  const ArrowArrayView& view,
                                  ArrowError& error) {
    UniqueOutputStream output;
    output->private_data = &out;
    output->release = [] (ArrowIpcOutputStream* self) {
      self->release = nullptr;
    };
    output->write = [] (ArrowIpcOutputStream* self,
                        const void* data,
                        int64_t size,
                        int64_t* written,
                        ArrowError*) -> ArrowErrorCode {
      auto& dst = *static_cast<std::ostream*> (self->private_data);
      try {
        dst.write (static_cast<const char*> (data),
                   static_cast<std::streamsize> (size));
      } catch (...) {
        *written = 0;
        return EIO;
      }
      if (!dst) {
        *written = 0;
        return EIO;
      }
      *written = size;
      return NANOARROW_OK;
    };

    UniqueWriter writer;
    if (!ok (ArrowIpcWriterInit (writer.get (), output.get ())))
      return false;
    return ok (ArrowIpcWriterWriteSchema (writer.get (), &schema, &error)) &&
           ok (ArrowIpcWriterWriteArrayView (writer.get (), &view, &error)) &&
           ok (ArrowIpcWriterWriteArrayView (writer.get (), nullptr, &error));
  }

  bool write_ipc_stream (std::ostream& out,
                         const ArrowSchema& schema,
                         ArrowArrayView& view,
                         ArrowError& error,
                         Compression compression) {
    if constexpr (std::endian::native == std::endian::little) {
      if (view.offset == 0 && view.null_count == 0)
        return write_ipc_stream_streaming (
          out, schema, view, error, compression);
    }
    return write_ipc_stream_buffered (out, schema, view, error);
  }

  bool read_ipc_stream (std::istream& in, UniqueArrayStream& stream) {
    // Nanoarrow owns its decoded batch. Stream the encoded IPC bytes
    // directly into its buffers, even for a non-seekable input.
    UniqueInputStream input;
    input->private_data = &in;
    input->release = [] (ArrowIpcInputStream* self) {
      self->release = nullptr;
    };
    input->read = [] (ArrowIpcInputStream* self,
                      uint8_t* out,
                      int64_t count,
                      int64_t* received,
                      ArrowError*) -> ArrowErrorCode {
      auto& src = *static_cast<std::istream*> (self->private_data);
      // Never unwind a C callback if the stream enables exceptions.
      try {
        src.read (reinterpret_cast<char*> (out), count);
      } catch (const std::ios_base::failure&) {
        if (!src.eof ())
          return EIO;
      } catch (...) {
        return EIO;
      }
      *received = src.gcount ();
      return src.bad () ? EIO : NANOARROW_OK;
    };
    return ok (
      ArrowIpcArrayStreamReaderInit (stream.get (), input.get (), nullptr));
  }

  // A bundle is exactly one record batch, so a second one means this file
  // is telling some other story.
  bool read_only_batch (ArrowArrayStream& stream,
                        UniqueArray& array,
                        ArrowError& error) {
    if (!ok (ArrowArrayStreamGetNext (&stream, array.get (), &error)) ||
        !array->release)
      return false;

    UniqueArray end;
    return ok (ArrowArrayStreamGetNext (&stream, end.get (), &error)) &&
           !end->release;
  }

  bool view_batch (UniqueArrayView& view,
                   ArrowSchema& schema,
                   ArrowArray& array,
                   ArrowError& error) {
    return ok (ArrowArrayViewInitFromSchema (view.get (), &schema, &error)) &&
           ok (ArrowArrayViewSetArray (view.get (), &array, &error)) &&
           ok (ArrowArrayViewValidate (
             view.get (), NANOARROW_VALIDATION_LEVEL_FULL, &error));
  }

#if defined(MOPPE_SPATIAL_USE_MMAP)
  std::optional<ArrowBufferView>
  read_message (ArrowIpcDecoder& decoder,
                ArrowIpcMessageType type,
                std::span<const std::uint8_t>& bytes,
                ArrowError& error) {
    const auto input = arrow_buffer_view (bytes.data (), bytes.size ());
    if (bytes.empty () ||
        !ok (ArrowIpcDecoderVerifyHeader (&decoder, input, &error)) ||
        decoder.message_type != type || decoder.header_size_bytes < 0 ||
        decoder.body_size_bytes < 0)
      return std::nullopt;
    const auto header = static_cast<std::size_t> (decoder.header_size_bytes);
    const auto body = static_cast<std::size_t> (decoder.body_size_bytes);
    if (header > bytes.size () || body > bytes.size () - header ||
        !ok (ArrowIpcDecoderDecodeHeader (&decoder, input, &error)))
      return std::nullopt;
    const auto result = arrow_buffer_view (bytes.data () + header, body);
    bytes = bytes.subspan (header + body);
    return result;
  }

  ArrowIpcDecompressor HeldBuffers::decompressor () {
    ArrowIpcDecompressor hold {};
    hold.decompress_add = [] (ArrowIpcDecompressor* self,
                              ArrowIpcCompressionType type,
                              ArrowBufferView packed,
                              std::uint8_t* place,
                              std::int64_t size,
                              ArrowError*) -> ArrowErrorCode {
      if (type != NANOARROW_IPC_COMPRESSION_TYPE_ZSTD || size < 0)
        return ENOTSUP;
      try {
        static_cast<HeldBuffers*> (self->private_data)
          ->m_held.push_back (
            { { packed.data.as_uint8,
                static_cast<std::size_t> (packed.size_bytes) },
              place,
              static_cast<std::size_t> (size) });
      } catch (...) {
        return ENOMEM;
      }
      return NANOARROW_OK;
    };
    hold.decompress_wait =
      [] (ArrowIpcDecompressor*, std::int64_t, ArrowError*) -> ArrowErrorCode {
      return NANOARROW_OK;
    };
    hold.release = [] (ArrowIpcDecompressor* self) { self->release = nullptr; };
    hold.private_data = this;
    return hold;
  }

  const HeldBuffers::Held* HeldBuffers::find (const void* place) const {
    const auto it = std::ranges::find (m_held, place, &Held::place);
    return it == m_held.end () ? nullptr : &*it;
  }

  bool
  HeldBuffers::unpack (const void* place, void* out, std::size_t size) const {
    const Held* held = find (place);
    // A buffer that would not shrink was stored as it is.
    if (!held) {
      std::memcpy (out, place, size);
      return true;
    }
    return held->size == size &&
           ZSTD_decompress (
             out, size, held->packed.data (), held->packed.size ()) == size;
  }

  bool HeldBuffers::unpack_codes (
    const void* place,
    std::size_t count,
    const std::function<void (std::span<const std::uint16_t>)>& take) const {
    const Held* held = find (place);
    if (!held) {
      take ({ static_cast<const std::uint16_t*> (place), count });
      return true;
    }
    if (held->size != count * sizeof (std::uint16_t))
      return false;
    std::unique_ptr<ZSTD_DCtx, decltype (&ZSTD_freeDCtx)> context (
      ZSTD_createDCtx (), ZSTD_freeDCtx);
    if (!context)
      return false;
    std::vector<std::uint16_t> codes (1 << 16);
    ZSTD_inBuffer input { held->packed.data (), held->packed.size (), 0 };
    std::size_t left = count;
    while (left > 0) {
      const std::size_t want = std::min (left, codes.size ());
      ZSTD_outBuffer output { codes.data (), want * sizeof (std::uint16_t), 0 };
      while (output.pos < output.size) {
        const auto before = std::pair (input.pos, output.pos);
        if (ZSTD_isError (
              ZSTD_decompressStream (context.get (), &output, &input)) ||
            before == std::pair (input.pos, output.pos))
          return false;
      }
      take ({ codes.data (), want });
      left -= want;
    }
    return true;
  }

  bool HeldBuffers::settle () const {
    return std::ranges::all_of (m_held, [this] (const Held& held) {
      return unpack (held.place, held.place, held.size);
    });
  }

  MappedReadOnlyFile::MappedReadOnlyFile (const std::filesystem::path& path) {
    const int fd = ::open (path.c_str (), O_RDONLY);
    if (fd < 0)
      return;
    struct stat st {};
    if (::fstat (fd, &st) == 0 && st.st_size > 0) {
      const std::size_t size = static_cast<std::size_t> (st.st_size);
      void* ptr = ::mmap (nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
      if (ptr != MAP_FAILED) {
        ::madvise (ptr, size, MADV_SEQUENTIAL);
        m_data = static_cast<const std::uint8_t*> (ptr);
        m_size = size;
      }
    }
    ::close (fd);
  }

  MappedReadOnlyFile::~MappedReadOnlyFile () {
    if (m_data)
      ::munmap (const_cast<std::uint8_t*> (m_data), m_size);
  }

#endif
}
