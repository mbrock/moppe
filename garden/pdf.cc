#include "pdf.hh"

#include <moppe/file_output.hh>
#include <moppe/render/text.hh>
#include <moppe/render/truetype.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>

namespace moppe::garden::pdf {
  namespace {
    using std::to_string;

    struct Objects {
      std::vector<std::string> bodies;
      std::string object (std::string body) {
        bodies.push_back (std::move (body));
        return to_string (bodies.size ()) + " 0 R";
      }
      std::string stream (const std::string& data, std::string extra = {}) {
        return object ("<< /Length " + to_string (data.size ()) + " " + extra +
                       " >>\nstream\n" + data + "\nendstream");
      }
      void write (const std::filesystem::path& path,
                  const std::string& root,
                  const std::string& info) {
        files::AtomicOutput output (path, std::ios::binary);
        auto& out = output.stream ();
        out << "%PDF-1.6\n%\xe2\xe3\xcf\xd3\n";
        std::vector<std::streamoff> offsets;
        for (auto& obj : bodies) {
          offsets.push_back (out.tellp ());
          out << offsets.size () << " 0 obj\n" << obj << "\nendobj\n";
        }
        const auto start = out.tellp ();
        out << "xref\n0 " << bodies.size () + 1 << "\n0000000000 65535 f \n";
        for (auto n : offsets)
          out << std::setfill ('0') << std::setw (10) << n << " 00000 n \n";
        out << "trailer\n<< /Size " << bodies.size () + 1 << " /Root " << root
            << " /Info " << info << " >>\nstartxref\n"
            << start << "\n%%EOF\n";
        output.publish ();
      }
    };

    std::string hex (unsigned n, int digits = 4) {
      std::string result (digits, '0');
      while (digits > 0) {
        result[--digits] = "0123456789ABCDEF"[n & 15];
        n >>= 4;
      }
      return result;
    }

    std::string utf16 (char32_t c) {
      if (c <= 0xffff)
        return hex (c);
      return hex (0xd800 + ((c - 0x10000) >> 10)) + hex (0xdc00 + (c & 1023));
    }

    struct Face {
      std::string name, bytes;
      render::TrueTypeFont font;
      std::map<unsigned, char32_t> used;

      static std::string load (const std::filesystem::path& path) {
        std::ifstream in (path, std::ios::binary);
        if (!in)
          throw std::runtime_error ("Cannot read printing font");
        return { std::istreambuf_iterator<char> (in), {} };
      }
      Face (const std::filesystem::path& folder, std::string face)
          : name (std::move (face)), bytes (load (folder / (name + ".ttf"))),
            font (std::vector<std::uint8_t> (bytes.begin (), bytes.end ())) {}

      int size (int n) const {
        return int (std::lround (1000. * n / font.units_per_em ()));
      }
      // A PDF CID is the actual glyph number in the unmodified font.
      // Keep the reverse mapping for text selection and search.
      std::string embed (Objects& doc) const {
        std::ostringstream table;
        table << "/CIDInit /ProcSet findresource begin\n12 dict begin\n"
              << "begincmap\n/CIDSystemInfo << /Registry (Adobe) "
                 "/Ordering (UCS) /Supplement 0 >> def\n"
              << "/CMapName /" << name << "-UCS def\n/CMapType 2 def\n"
              << "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
        std::string widths;
        int n = 0;
        for (const auto& [id, c] : used) {
          widths += to_string (id) + " [" +
                    to_string (size (font.advance_width (id))) + "] ";
          if (n % 100 == 0)
            table << std::min (100, int (used.size ()) - n) << " beginbfchar\n";
          table << "<" << hex (id) << "> <";
          table << utf16 (c) << ">\n";
          if (++n % 100 == 0 || n == int (used.size ()))
            table << "endbfchar\n";
        }
        table << "endcmap\nCMapName currentdict /CMap defineresource pop\n"
              << "end\nend";
        auto raw = doc.stream (bytes, "/Length1 " + to_string (bytes.size ()));
        auto descriptor = doc.object (
          "<< /Type /FontDescriptor /FontName /" + name +
          " /Flags 4 /FontBBox [-900 -500 2000 1600] /ItalicAngle 0 /Ascent " +
          to_string (size (font.ascender ())) + " /Descent " +
          to_string (size (font.descender ())) + " /CapHeight " +
          to_string (size (font.cap_height ())) + " /StemV 90 /FontFile2 " +
          raw + " >>");
        auto cid = doc.object (
          "<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" + name +
          " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) "
          "/Supplement 0 >> /FontDescriptor " +
          descriptor + " /CIDToGIDMap /Identity /W [" + widths + "] >>");
        auto unicode = doc.stream (table.str ());
        return doc.object ("<< /Type /Font /Subtype /Type0 /BaseFont /" + name +
                           " /Encoding /Identity-H /DescendantFonts [" + cid +
                           "] /ToUnicode " + unicode + " >>");
      }
    };

    std::string pack (std::span<const std::uint8_t> data) {
      // PDF RunLengthDecode. Long runs of empty space surround each object.
      std::string bytes;
      std::size_t i = 0;
      while (i < data.size ()) {
        auto start = i++;
        while (i < data.size () && i - start < 128 && data[i] == data[start])
          ++i;
        if (i - start > 1) {
          bytes += char (257 - (i - start));
          bytes += char (data[start]);
        } else {
          while (i < data.size () && i - start < 128 &&
                 (i + 1 == data.size () || data[i] != data[i + 1]))
            ++i;
          bytes += char (i - start - 1);
          bytes.append (reinterpret_cast<const char*> (data.data () + start),
                        i - start);
        }
      }
      bytes += char (128);
      return bytes;
    }
  }

  struct Book::Data {
    Face regular, bold;
    std::vector<std::ostringstream> pages;
    std::string mask, description;
    explicit Data (const std::filesystem::path& path)
        : regular (path, "Geomini-Regular"), bold (path, "Geomini-SemiBold") {}
    auto& out () {
      return pages.back ();
    }
    void colour (Ink c, bool fill) {
      for (int i : { 16, 8, 0 })
        out () << ((c >> i) & 255) / 255.f << ' ';
      out () << (fill ? "rg " : "RG ");
    }
    void paint (Ink stroke, float width, Ink fill, float dash = 0) {
      if (fill != none)
        colour (fill, true);
      if (stroke != none) {
        colour (stroke, false);
        if (dash)
          out () << '[' << dash << "] 0 d ";
        out () << width << " w " << (fill == none ? "S" : "B");
        if (dash)
          out () << " [] 0 d";
      } else
        out () << (fill == none ? "n" : "f");
      out () << '\n';
    }
  };

  Book::Book (const std::filesystem::path& fonts) : m (new Data (fonts)) {}
  Book::~Book () = default;

  void Book::page () {
    m->pages.emplace_back ();
    m->out ().imbue (std::locale::classic ());
    m->out () << std::fixed << std::setprecision (3) << "1 J 1 j\n";
  }

  void Book::clip (float x, float y, float w, float h) {
    m->out () << "q " << x << ' ' << y << ' ' << w << ' ' << h << " re W n\n";
  }
  void Book::unclip () {
    m->out () << "Q\n";
  }

  void Book::path (std::span<const Point> points,
                   Ink stroke,
                   float width,
                   Ink fill,
                   bool closed,
                   float dash) {
    if (points.size () < 2)
      return;
    bool first = true;
    for (auto v : points) {
      m->out () << v.x << ' ' << v.y << (first ? " m " : " l ");
      first = false;
    }
    if (closed)
      m->out () << "h ";
    m->paint (stroke, width, fill, dash);
  }
  void Book::line (Point a, Point b, Ink stroke, float width, float dash) {
    path (std::array { a, b }, stroke, width, none, false, dash);
  }
  void Book::box (
    float x, float y, float w, float h, Ink fill, Ink stroke, float width) {
    m->out () << x << ' ' << y << ' ' << w << ' ' << h << " re ";
    m->paint (stroke, width, fill);
  }
  void Book::circle (Point p, float r, Ink fill, Ink stroke, float width) {
    const auto [x, y] = p;
    const auto k = .55228475f * r;
    auto& out = m->out ();
    out << x + r << ' ' << y << " m ";
    auto arc = [&] (Point a, Point b, Point c) {
      out << a.x << ' ' << a.y << ' ' << b.x << ' ' << b.y << ' ' << c.x << ' '
          << c.y << " c ";
    };
    arc ({ x + r, y + k }, { x + k, y + r }, { x, y + r });
    arc ({ x - k, y + r }, { x - r, y + k }, { x - r, y });
    arc ({ x - r, y - k }, { x - k, y - r }, { x, y - r });
    arc ({ x + k, y - r }, { x + r, y - k }, { x + r, y });
    m->paint (stroke, width, fill);
  }
  float Book::measure (std::string_view word, float size, bool bold) const {
    auto& face = bold ? m->bold : m->regular;
    int total = 0;
    std::uint16_t last = 0;
    for (auto c : render::decode_utf8 (word)) {
      auto id = face.font.glyph_index (c);
      total += face.size (face.font.advance_width (id));
      if (last)
        total += face.size (face.font.kerning (last, id));
      last = id;
    }
    return total * size / 1000;
  }
  void Book::text (float x,
                   float y,
                   std::string_view word,
                   float size,
                   Ink colour,
                   bool bold,
                   Align align,
                   float max_width) {
    auto& face = bold ? m->bold : m->regular;
    auto w = measure (word, size, bold);
    if (max_width > 0 && w > max_width) {
      size *= max_width / w;
      w = max_width;
    }
    x -= align == Align::centre ? w * .5f : align == Align::right ? w : 0;
    m->colour (colour, true);
    auto& out = m->out ();
    out << "BT /" << (bold ? "B" : "R") << ' ' << size << " Tf 1 0 0 -1 " << x
        << ' ' << y << " Tm [<";
    std::uint16_t last = 0;
    for (auto c : render::decode_utf8 (word)) {
      auto id = face.font.glyph_index (c);
      if (!id) {
        c = U'?';
        id = face.font.glyph_index (c);
      }
      auto adjust = last ? face.size (face.font.kerning (last, id)) : 0;
      if (adjust)
        out << "> " << -adjust << " <";
      face.used[id] = c;
      out << hex (id);
      last = id;
    }
    out << ">] TJ ET\n";
  }

  void Book::mask (int width,
                   int height,
                   std::span<const Ink> colours,
                   std::span<const std::uint8_t> pixels) {
    if (colours.empty () || colours.size () > 256 ||
        pixels.size () != std::size_t (width) * height)
      throw std::runtime_error ("Invalid garden print mask");
    std::string palette;
    for (auto c : colours)
      palette += hex (c, 6);
    m->mask = pack (pixels);
    m->description =
      "/Type /XObject /Subtype /Image /ColorSpace [/Indexed /DeviceRGB " +
      to_string (colours.size () - 1) + " <" + palette +
      ">] /Mask [0 0] /Filter /RunLengthDecode /BitsPerComponent 8 /Width " +
      to_string (width) + " /Height " + to_string (height);
  }

  void Book::draw_mask (float x, float y, float w, float h) {
    m->out () << "q " << w << " 0 0 " << -h << ' ' << x << ' ' << y + h
              << " cm /Yard Do Q\n";
  }

  void Book::save (const std::filesystem::path& path, bool a4) {
    Objects doc;
    const auto root = doc.object ("");
    const auto tree = doc.object ("");
    const auto regular = m->regular.embed (doc);
    const auto bold = m->bold.embed (doc);
    std::string resources = "<< /Font << /R " + regular + " /B " + bold + " >>";
    if (!m->mask.empty ())
      resources +=
        " /XObject << /Yard " + doc.stream (m->mask, m->description) + " >>";
    resources += " >>";
    constexpr double pt = 72. / 25.4;
    const double scale = a4 ? pt * 2 / 3 : pt;
    const double w = (a4 ? 210 : 297) * pt, h = (a4 ? 297 : 420) * pt;
    const auto matrix = "q " + to_string (scale) + " 0 0 " +
                        to_string (-scale) + " " +
                        to_string ((w - scale * 297) * .5) + " " +
                        to_string ((h + scale * 420) * .5) + " cm\n";
    std::string children;
    for (const auto& content : m->pages) {
      const auto data = doc.stream (matrix + content.str () + "\nQ\n");
      children +=
        doc.object ("<< /Type /Page /Parent " + tree + " /MediaBox [0 0 " +
                    to_string (w) + " " + to_string (h) + "] /Resources " +
                    resources + " /Contents " + data + " >>") +
        " ";
    }
    doc.bodies[0] = "<< /Type /Catalog /Pages " + tree +
                    " /ViewerPreferences << /PrintScaling /None >> >>";
    doc.bodies[1] = "<< /Type /Pages /Count " + to_string (m->pages.size ()) +
                    " /Kids [" + children + "] >>";
    std::string title = "FEFF";
    for (auto c : render::decode_utf8 (path.stem ().string ()))
      title += utf16 (c);
    auto info =
      doc.object ("<< /Title <" + title + "> /Creator (Moppe Garden) >>");
    doc.write (path, root, info);
  }
}
