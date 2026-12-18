#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace moppe::garden::pdf {
  // Document coordinates are logical millimetres, relative to the upper left
  // of a portrait A3 page. A4 uses exactly 2/3 size to preserve ruler scales.
  struct Point {
    float x, y;
  };
  using Ink = unsigned;
  constexpr Ink none = 0xff000000;
  enum class Align { left, centre, right };

  // The garden uses the game's own TrueType fonts for selectable labels.
  // A small indexed mask carries the orthographic projection of the meshes.
  // Boundaries, symbols, dimensions, the grid and the text stay vector.
  class Book {
  public:
    explicit Book (const std::filesystem::path& fonts);
    ~Book ();
    void page ();
    void clip (float x, float y, float w, float h);
    void unclip ();
    void path (std::span<const Point> points,
               Ink stroke,
               float width,
               Ink fill = none,
               bool closed = false,
               float dash = 0);
    void line (Point a, Point b, Ink stroke, float width, float dash = 0);
    void box (float x,
              float y,
              float w,
              float h,
              Ink fill,
              Ink stroke = none,
              float width = 0);
    void circle (
      Point p, float radius, Ink fill, Ink stroke = none, float width = 0);
    float measure (std::string_view text, float size, bool bold) const;
    void text (float x,
               float y,
               std::string_view value,
               float size,
               Ink colour,
               bool bold = false,
               Align align = Align::left,
               float max_width = 0);
    // Index zero is transparent. The same image may be used on each page.
    void mask (int width,
               int height,
               std::span<const Ink> colours,
               std::span<const std::uint8_t> pixels);
    void draw_mask (float x, float y, float w, float h);
    void save (const std::filesystem::path&, bool a4);

  private:
    struct Data;
    std::unique_ptr<Data> m;
  };
}
