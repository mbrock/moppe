#pragma once

#include "parcel.hh"

#include <moppe/platform/picture.hh>
#include <moppe/spatial/footprint.hh>

#include <array>
#include <memory>
#include <optional>
#include <string_view>

namespace moppe::garden {
  struct Survey;

  // A plan or a vertical photograph lying on the local ground plane.
  // Calibrate in horizontal metres, irrespective of the surface slope.
  struct Reference {
    std::shared_ptr<const platform::Picture> picture;
    plan_position_t centre {};
    meters_t width {};
    degrees_t turn {};
    opacity_t ink = .75f * opacity[one];

    bool operator== (const Reference&) const = default;
    spatial::Footprint area () const;
    void fit (ParcelBounds);
    void rotate (degrees_t);
    bool valid () const;
    static std::filesystem::path file (const Survey&);
    static std::optional<Reference> read (const Survey&);
    void save (const Survey&) const;
  };

  enum class TraceAction {
    edit,
    toggle,
    remove,
    confirm,
    choose,
    align,
    back,
    fit,
    dim,
    brighten,
    turn_left,
    turn_right,
    smaller,
    larger,
    keep,
    cancel
  };

  struct Tracing {
    Reference draft;
    bool removing = false;
    plan_position_t drag_from {};
    // Image A and B, followed by ground A and B. Keep the image still
    // while picking. Rejected points leave the previous transform intact.
    std::array<plan_position_t, 4> marks {};
    int next = -1;
    bool matching () const {
      return next >= 0;
    }
    bool on_image () const {
      return matching () && next < 2;
    }
    void align ();
    void back ();
    std::string_view pin (plan_position_t);
  };
}
