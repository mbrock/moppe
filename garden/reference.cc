#include "reference.hh"
#include "survey.hh"
#include "survey_file.hh"

#include <moppe/file_output.hh>
#include <moppe/spatial/finite.hh>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace moppe::garden {
  namespace {
    using u::m;
    // Eight tag bytes, five floats, then a survey picture. Keep the
    // placement and its pixels in a single atomically replaced file.
    constexpr std::array<char, 8> tag {
      'M', 'O', 'P', 'R', 'E', 'F', '0', '1'
    };
    constexpr auto header_size = tag.size () + 5 * sizeof (float);
  }

  spatial::Footprint Reference::area () const {
    return { spatial::PlanFrame::rotated (centre, turn),
             width,
             width * (float (picture->height) / picture->width) };
  }

  void Reference::fit (ParcelBounds box) {
    centre = box.centre ();
    turn = {};
    width = std::min (
      box.width (), box.depth () * (float (picture->width) / picture->height));
  }

  void Reference::rotate (degrees_t angle) {
    turn = std::remainder ((turn + angle).numerical_value_in (u::deg), 360.f) *
           u::deg;
  }

  bool Reference::valid () const {
    if (!picture || picture->width < 1 || picture->height < 1 ||
        picture->width > 8192 || picture->height > 8192 ||
        picture->width * picture->height > 16 * 1024 * 1024 ||
        picture->rgb.size () != 3ull * picture->width * picture->height ||
        !spatial::finite (centre) || abs (x_of (centre)) > 4000.f * m ||
        abs (z_of (centre)) > 4000.f * m || !(abs (turn) <= 180.f * u::deg) ||
        !(ink >= .05f * opacity[one] && ink <= 1.f * opacity[one]))
      return false;
    auto span = std::max (width, area ().depth);
    return span >= .1f * m && span <= 2000.f * m;
  }

  fs::path Reference::file (const Survey& site) {
    return site.directory / "reference.map";
  }

  std::optional<Reference> Reference::read (const Survey& site) {
    if (!site.local_plot () || !fs::exists (file (site)))
      return {};
    SurveyFile input (file (site));
    if (input.take<std::array<char, 8>> () != tag)
      throw std::runtime_error ("Unknown reference picture format.");
    Reference ref;
    const auto x = input.take<float> () * m;
    const auto z = input.take<float> () * m;
    ref.centre = plan_position (x, z);
    ref.width = input.take<float> () * m;
    ref.turn = input.take<float> () * u::deg;
    ref.ink = input.take<float> () * opacity[one];
    ref.picture = std::make_shared<platform::Picture> (
      input.picture (header_size, 16 * 1024 * 1024));
    if (!ref.valid ())
      throw std::runtime_error ("Invalid reference picture.");
    return ref;
  }

  void Reference::save (const Survey& site) const {
    if (!site.local_plot () || !valid ())
      throw std::runtime_error ("Invalid reference picture.");
    files::AtomicOutput output (file (site), std::ios::binary);
    auto& out = output.stream ();
    auto write = [&] (auto value) {
      out.write (reinterpret_cast<const char*> (&value), sizeof value);
    };
    write (tag);
    write (meters_value (x_of (centre)));
    write (meters_value (z_of (centre)));
    write (meters_value (width));
    write (turn.numerical_value_in (u::deg));
    write (ink.numerical_value_in (one));
    write (picture->width);
    write (picture->height);
    out.write (reinterpret_cast<const char*> (picture->rgb.data ()),
               picture->rgb.size ());
    output.publish ();
  }

  void Tracing::align () {
    if (draft.picture)
      next = 0;
  }

  void Tracing::back () {
    if (matching ())
      --next;
  }

  std::string_view Tracing::pin (plan_position_t p) {
    if (!matching () || !spatial::finite (p))
      return "Choose a point on the plan";
    if (on_image () && !draft.area ().contains (p))
      return "Choose a point on the image";
    if (next % 2 && length (p - marks[next - 1]) < .1f * m)
      return "Choose two points farther apart";
    marks[next] = p;
    if (next < 3) {
      ++next;
      return {};
    }
    // A single orientation-preserving similarity maps both pairs.
    // The survey, its boundary and all plans remain in their own frame.
    auto source = marks[1] - marks[0], target = marks[3] - marks[2];
    auto scale = scalar_value (length (target) / length (source));
    const auto a = plan_value (source), b = plan_value (target);
    const degrees_t angle (
      std::atan2 (a.x () * b.z () - a.z () * b.x (), dot (a, b)) * u::rad);
    auto result = draft;
    const auto frame = spatial::PlanFrame::rotated (marks[2], angle);
    auto offset = (draft.centre - marks[0]) * scale;
    result.centre = frame.world (x_of (offset), z_of (offset));
    result.width *= scale;
    result.rotate (angle);
    if (!result.valid ())
      return "Check the scale or use a wider pair of marks";
    draft = result;
    next = -1;
    return {};
  }
}
