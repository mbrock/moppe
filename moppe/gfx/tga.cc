#include <moppe/gfx/tga.hh>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>

namespace tga_image {
  TGAImg::TGAImg ()
      : iWidth (0), iHeight (0), iBPP (0), lImageSize (0), bEnc (0) {}

  int TGAImg::Load (const char* szFilename) {
    m_image.clear ();
    m_palette.clear ();
    m_data.clear ();
    iWidth = iHeight = iBPP = 0;
    bEnc = 0;
    lImageSize = 0;

    if (!szFilename)
      return IMG_ERR_NO_FILE;

    std::ifstream fIn (szFilename, std::ios::binary | std::ios::ate);
    if (!fIn.is_open ())
      return IMG_ERR_NO_FILE;

    const std::streampos endPos = fIn.tellg ();
    if (endPos < 18)
      return IMG_ERR_BAD_FORMAT;
    const auto ulSize = static_cast<std::size_t> (endPos);
    fIn.seekg (0, std::ios_base::beg);

    m_data.resize (ulSize);
    if (!fIn.read (reinterpret_cast<char*> (m_data.data ()),
                   static_cast<std::streamsize> (ulSize))) {
      m_data.clear ();
      return IMG_ERR_BAD_FORMAT;
    }
    fIn.close ();

    int iRet = ReadHeader ();
    if (iRet != IMG_OK) {
      m_data.clear ();
      return iRet;
    }

    const std::size_t headerOffset =
      std::size_t (18) + static_cast<std::size_t> (m_data[0]);
    const auto cleanup_fail = [this] (int code) {
      m_image.clear ();
      m_palette.clear ();
      m_data.clear ();
      return code;
    };

    switch (bEnc) {
    case 1: // Raw Indexed
      if (m_data[1] != 1 || iBPP != 8)
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if (headerOffset + 768u > ulSize ||
          lImageSize > ulSize - (headerOffset + 768u))
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if ((iRet = LoadRawData ()) != IMG_OK)
        return cleanup_fail (iRet);
      if ((iRet = LoadTgaPalette ()) != IMG_OK)
        return cleanup_fail (iRet);
      break;

    case 2: // Raw RGB
      if (m_data[1] != 0 || (iBPP != 24 && iBPP != 32))
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if (headerOffset > ulSize || lImageSize > ulSize - headerOffset)
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if ((iRet = LoadRawData ()) != IMG_OK)
        return cleanup_fail (iRet);
      BGRtoRGB ();
      break;

    case 9: // RLE Indexed
      if (m_data[1] != 1 || iBPP != 8)
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if (headerOffset + 768u > ulSize)
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if ((iRet = LoadTgaRLEData ()) != IMG_OK)
        return cleanup_fail (iRet);
      if ((iRet = LoadTgaPalette ()) != IMG_OK)
        return cleanup_fail (iRet);
      break;

    case 10: // RLE RGB
      if (m_data[1] != 0 || (iBPP != 24 && iBPP != 32))
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if (headerOffset > ulSize)
        return cleanup_fail (IMG_ERR_BAD_FORMAT);
      if ((iRet = LoadTgaRLEData ()) != IMG_OK)
        return cleanup_fail (iRet);
      BGRtoRGB ();
      break;

    default:
      return cleanup_fail (IMG_ERR_UNSUPPORTED);
    }

    // Check flip bit
    if ((m_data[17] & 0x20u) == 0u)
      FlipImg ();

    m_data.clear ();
    m_data.shrink_to_fit ();
    return IMG_OK;
  }

  int TGAImg::ReadHeader () {
    if (m_data.size () < 18u)
      return IMG_ERR_BAD_FORMAT;

    if (m_data[1] > 1u)
      return IMG_ERR_UNSUPPORTED;

    bEnc = m_data[2];
    if (bEnc > 11u)
      return IMG_ERR_UNSUPPORTED;

    const auto u16_le = [this] (std::size_t off) -> std::uint16_t {
      return static_cast<std::uint16_t> (
        static_cast<std::uint16_t> (m_data[off]) |
        (static_cast<std::uint16_t> (m_data[off + 1]) << 8));
    };

    const std::uint16_t colMapStart = u16_le (3);
    const std::uint16_t colMapLen = u16_le (5);
    if (m_data[1] == 1u) {
      if (colMapStart != 0u || colMapLen != 256u || m_data[7] != 24u)
        return IMG_ERR_UNSUPPORTED;
    }

    const int width = static_cast<int> (u16_le (12));
    const int height = static_cast<int> (u16_le (14));
    if (width < 1 || height < 1)
      return IMG_ERR_BAD_FORMAT;
    iWidth = width;
    iHeight = height;

    iBPP = static_cast<int> (m_data[16]);
    if (iBPP != 8 && iBPP != 24 && iBPP != 32)
      return IMG_ERR_UNSUPPORTED;

    // Bits 6-7 select unsupported interleaving. Bits 0-3 describe alpha
    // depth and bit 5 selects top origin.
    if ((m_data[17] & 0xc0u) != 0u)
      return IMG_ERR_UNSUPPORTED;

    const std::size_t pixelBytes = static_cast<std::size_t> (iBPP / 8);
    const std::size_t pixels =
      static_cast<std::size_t> (iWidth) * static_cast<std::size_t> (iHeight);
    if (pixels > std::numeric_limits<std::size_t>::max () / pixelBytes)
      return IMG_ERR_BAD_FORMAT;
    lImageSize = pixels * pixelBytes;
    return IMG_OK;
  }

  int TGAImg::LoadRawData () {
    std::size_t offset =
      std::size_t (18) + static_cast<std::size_t> (m_data[0]);
    if (m_data[1] == 1u)
      offset += 768u;
    if (offset > m_data.size () || lImageSize > m_data.size () - offset)
      return IMG_ERR_BAD_FORMAT;
    m_image.assign (m_data.begin () + static_cast<std::ptrdiff_t> (offset),
                    m_data.begin () +
                      static_cast<std::ptrdiff_t> (offset + lImageSize));
    return IMG_OK;
  }

  int TGAImg::LoadTgaRLEData () {
    std::size_t pos = std::size_t (18) + static_cast<std::size_t> (m_data[0]);
    if (m_data[1] == 1u)
      pos += 768u;
    const std::size_t pixelSize = static_cast<std::size_t> (iBPP / 8);
    if (pixelSize == 0 || pos > m_data.size ())
      return IMG_ERR_BAD_FORMAT;

    m_image.assign (lImageSize, 0u);
    std::size_t index = 0;
    while (index < lImageSize) {
      if (pos >= m_data.size ())
        return IMG_ERR_BAD_FORMAT;
      const unsigned char header = m_data[pos++];
      if (header & 0x80u) {
        const std::size_t count = static_cast<std::size_t> (header - 127u);
        if (pos + pixelSize > m_data.size () ||
            count * pixelSize > lImageSize - index)
          return IMG_ERR_BAD_FORMAT;
        for (std::size_t i = 0; i < count; ++i, index += pixelSize)
          std::memcpy (&m_image[index], &m_data[pos], pixelSize);
        pos += pixelSize;
      } else {
        const std::size_t count = static_cast<std::size_t> (header + 1u);
        const std::size_t bytes = count * pixelSize;
        if (bytes > m_data.size () - pos || bytes > lImageSize - index)
          return IMG_ERR_BAD_FORMAT;
        std::memcpy (&m_image[index], &m_data[pos], bytes);
        index += bytes;
        pos += bytes;
      }
    }
    return IMG_OK;
  }

  int TGAImg::LoadTgaPalette () {
    const std::size_t offset =
      std::size_t (18) + static_cast<std::size_t> (m_data[0]);
    if (offset + 768u > m_data.size ())
      return IMG_ERR_BAD_FORMAT;
    m_palette.assign (m_data.begin () + static_cast<std::ptrdiff_t> (offset),
                      m_data.begin () +
                        static_cast<std::ptrdiff_t> (offset + 768u));
    for (std::size_t i = 0; i < 256u; ++i)
      std::swap (m_palette[i * 3u], m_palette[i * 3u + 2u]);
    return IMG_OK;
  }

  void TGAImg::BGRtoRGB () {
    const std::size_t pixelSize = static_cast<std::size_t> (iBPP / 8);
    if (pixelSize < 3u)
      return;
    for (std::size_t i = 0; i + 2u < m_image.size (); i += pixelSize)
      std::swap (m_image[i], m_image[i + 2u]);
  }

  void TGAImg::FlipImg () {
    const std::size_t lineLen =
      static_cast<std::size_t> (iWidth) * static_cast<std::size_t> (iBPP / 8);
    if (lineLen == 0 || iHeight <= 1)
      return;
    for (int row = 0; row < iHeight / 2; ++row) {
      const std::size_t top = static_cast<std::size_t> (row) * lineLen;
      const std::size_t bot =
        static_cast<std::size_t> (iHeight - 1 - row) * lineLen;
      std::swap_ranges (m_image.begin () + static_cast<std::ptrdiff_t> (top),
                        m_image.begin () +
                          static_cast<std::ptrdiff_t> (top + lineLen),
                        m_image.begin () + static_cast<std::ptrdiff_t> (bot));
    }
  }

  int TGAImg::GetBPP () {
    return iBPP;
  }

  int TGAImg::GetWidth () {
    return iWidth;
  }

  int TGAImg::GetHeight () {
    return iHeight;
  }

  unsigned char* TGAImg::GetImg () {
    return m_image.empty () ? nullptr : m_image.data ();
  }

  unsigned char* TGAImg::GetPalette () {
    return m_palette.empty () ? nullptr : m_palette.data ();
  }
}
