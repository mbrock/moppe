#ifndef MOPPE_RENDER_CURVES_HH
#define MOPPE_RENDER_CURVES_HH

#include <moppe/color.hh>

#include <vector>

namespace moppe::render {
  // One analytic quadratic Bézier stroke in HUD point coordinates (y down),
  // evaluated exactly per pixel by the `hud-bezier` shader. Six vec4 rows
  // (96 bytes), matching `GlyphQuad`'s storage-buffer stride.
  struct BezierCurve {
    // Row 0: p0.x, p0.y, p1.x, p1.y (start and quadratic control point, pts).
    float p01[4] = {};
    // Row 1: p2.x, p2.y, half_width_start, half_width_end (pts).
    float p2w[4] = {};
    // Row 2: core stroke colour (r, g, b, a) in display sRGB.
    float fill[4] = {};
    // Row 3: optional outer halo/casing colour (r, g, b, a); a == 0 disables.
    float casing[4] = {};
    // Row 4: x = casing_extra_width (pts), y = dash_period (0 solid),
    //        z = dash_on (pts), w = dash_phase (pts).
    // For light, x is the falloff radius. Negative y selects the
    // profile and joins. z and w give the strength at the ends.
    // The closed ellipse (-5) packs its centre and glint direction
    // into p01, its major direction and two radii into p2w. z and w
    // in the style then hold the pen width and highlight strength.
    float style[4] = {};
    // Row 5: clip region in HUD points:
    //   clip[3] >= 0: axis-aligned rect (min_x, min_y, max_x, max_y).
    //   clip[3] <  0: disc (center_x, center_y, radius, -1).
    float clip[4] = { 0.0f, 0.0f, 1e6f, 1e6f };
  };

  static_assert (sizeof (BezierCurve) == 6 * 4 * sizeof (float));

  struct CurveClip {
    float v[4] = { 0.0f, 0.0f, 1e6f, 1e6f };

    static CurveClip rect (float x0, float y0, float x1, float y1) noexcept {
      return { { x0, y0, x1, y1 } };
    }

    static CurveClip circle (float cx, float cy, float radius) noexcept {
      return { { cx, cy, radius, -1.0f } };
    }
  };

  // A list of analytic quadratic Bézier strokes to draw in order on the HUD.
  class CurveList {
  public:
    void clear () noexcept {
      m_curves.clear ();
    }

    bool empty () const noexcept {
      return m_curves.empty ();
    }

    std::size_t size () const noexcept {
      return m_curves.size ();
    }

    void reserve (std::size_t count) {
      m_curves.reserve (count);
    }

    const std::vector<BezierCurve>& curves () const noexcept {
      return m_curves;
    }

    void add_quadratic (float x0,
                        float y0,
                        float x1,
                        float y1,
                        float x2,
                        float y2,
                        float half_w0,
                        float half_w1,
                        DisplayColor fill,
                        float fill_alpha,
                        const CurveClip& clip = {},
                        float dash_period = 0.0f,
                        float dash_on = 0.0f,
                        float dash_phase = 0.0f,
                        DisplayColor casing = {},
                        float casing_alpha = 0.0f,
                        float casing_extra = 0.0f) {
      BezierCurve c;
      c.p01[0] = x0;
      c.p01[1] = y0;
      c.p01[2] = x1;
      c.p01[3] = y1;
      c.p2w[0] = x2;
      c.p2w[1] = y2;
      c.p2w[2] = half_w0;
      c.p2w[3] = half_w1;
      c.fill[0] = fill.red;
      c.fill[1] = fill.green;
      c.fill[2] = fill.blue;
      c.fill[3] = fill_alpha;
      c.casing[0] = casing.red;
      c.casing[1] = casing.green;
      c.casing[2] = casing.blue;
      c.casing[3] = casing_alpha;
      c.style[0] = casing_extra;
      c.style[1] = dash_period;
      c.style[2] = dash_on;
      c.style[3] = dash_phase;
      c.clip[0] = clip.v[0];
      c.clip[1] = clip.v[1];
      c.clip[2] = clip.v[2];
      c.clip[3] = clip.v[3];
      m_curves.push_back (c);
    }

    // A soft penumbra evaluated from the very same closest point as
    // the sharp core. Adjacent spans of a spline share an end plane.
    enum class Join { round, start, end, both };
    void add_glow (float x0,
                   float y0,
                   float x1,
                   float y1,
                   float x2,
                   float y2,
                   float half_w0,
                   float half_w1,
                   DisplayColor fill,
                   float fill_alpha,
                   DisplayColor halo,
                   float halo_alpha,
                   float radius,
                   const CurveClip& clip = {},
                   float alpha0 = 1.f,
                   float alpha1 = 1.f,
                   Join join = Join::round) {
      add_quadratic (x0,
                     y0,
                     x1,
                     y1,
                     x2,
                     y2,
                     half_w0,
                     half_w1,
                     fill,
                     fill_alpha,
                     clip,
                     -1.f - float (join),
                     alpha0,
                     alpha1,
                     halo,
                     halo_alpha,
                     radius);
    }

    // An entire projected ring is one stroke. Unit direction vectors
    // are in the same display frame (y down) as the centre.
    void add_ellipse (float cx,
                      float cy,
                      float ux,
                      float uy,
                      float major,
                      float minor,
                      float half_width,
                      DisplayColor fill,
                      float fill_alpha,
                      DisplayColor halo,
                      float halo_alpha,
                      float radius,
                      float light_x,
                      float light_y,
                      float highlight,
                      const CurveClip& clip = {}) {
      if (!(major > 0.f && minor > 0.f))
        return;
      add_quadratic (cx,
                     cy,
                     light_x,
                     light_y,
                     ux,
                     uy,
                     major,
                     minor,
                     fill,
                     fill_alpha,
                     clip,
                     -5.f,
                     half_width,
                     highlight,
                     halo,
                     halo_alpha,
                     radius);
    }

    void add_line (float x0,
                   float y0,
                   float x1,
                   float y1,
                   float half_w,
                   DisplayColor fill,
                   float fill_alpha,
                   const CurveClip& clip = {},
                   float dash_period = 0.0f,
                   float dash_on = 0.0f,
                   float dash_phase = 0.0f,
                   DisplayColor casing = {},
                   float casing_alpha = 0.0f,
                   float casing_extra = 0.0f) {
      add_quadratic (x0,
                     y0,
                     0.5f * (x0 + x1),
                     0.5f * (y0 + y1),
                     x1,
                     y1,
                     half_w,
                     half_w,
                     fill,
                     fill_alpha,
                     clip,
                     dash_period,
                     dash_on,
                     dash_phase,
                     casing,
                     casing_alpha,
                     casing_extra);
    }

    void translate (float dx, float dy) noexcept {
      if (dx == 0.0f && dy == 0.0f)
        return;
      for (BezierCurve& c : m_curves) {
        c.p01[0] += dx;
        c.p01[1] += dy;
        if (c.style[1] != -5.f) {
          c.p01[2] += dx;
          c.p01[3] += dy;
          c.p2w[0] += dx;
          c.p2w[1] += dy;
        }
        c.clip[0] += dx;
        c.clip[1] += dy;
        if (c.clip[3] >= 0.0f) {
          c.clip[2] += dx;
          c.clip[3] += dy;
        }
      }
    }

    void append (const CurveList& other) {
      m_curves.insert (
        m_curves.end (), other.m_curves.begin (), other.m_curves.end ());
    }

  private:
    std::vector<BezierCurve> m_curves;
  };
}

#endif
