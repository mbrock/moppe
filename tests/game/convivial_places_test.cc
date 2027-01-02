#include <moppe/game/convivial_places.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

using namespace moppe;
using namespace moppe::game;

MOPPE_TEST (convivial_contacts_leave_the_open_spaces_in_the_assemblies) {
  PlaceGround ground;
  ground.ground = [] (plan_position_t) {
    return terrain::surface_elevation_point (10.f * u::m);
  };
  ConvivialPlacesPlan plan;
  plan.period = plan_extent (256.f * u::m, 256.f * u::m);
  plan.props.push_back (
    { .kind = ConvivialPropKind::ViewBench, .at = position ({ 32, 10, 48 }) });
  plan.props.push_back (
    { .kind = ConvivialPropKind::Garden, .at = position ({ 48, 10, 48 }) });
  plan.props.push_back (
    { .kind = ConvivialPropKind::Fountain, .at = position ({ 64, 10, 48 }) });
  test::RecordingRenderer renderer;
  ConvivialPlacesLandscape places;
  places.rebuild (renderer, plan, {}, ground);
  mov::TrunkField field;
  field.set_trunks ({}, plan.period);
  places.publish_colliders (field, 1);
  const auto touches = [&] (position_t p) {
    field.focus (p);
    return field
      .collide (
        p, at_height (moppe::plan (p), y_of (p) + .02f * u::m), .05f * u::m)
      .hit;
  };

  // Below the seat and above it, only the legs and arms stop the probe.
  MOPPE_CHECK (touches (position ({ 32.8f, 10.12f, 48.16f })));
  MOPPE_CHECK (!touches (position ({ 32, 10.12f, 48.16f })));
  MOPPE_CHECK (touches (position ({ 32, 10.51f, 48 })));
  MOPPE_CHECK (!touches (position ({ 32.72f, 10.84f, 48 })));

  // A rail, the air below it and the open gate.
  MOPPE_CHECK (touches (position ({ 49.8f, 10.48f, 44.45f })));
  MOPPE_CHECK (!touches (position ({ 49.8f, 10.23f, 44.4f })));
  MOPPE_CHECK (!touches (position ({ 48, 10.48f, 51.6f })));

  // The coping is solid, but the water and square corners are not.
  MOPPE_CHECK (touches (position ({ 65.62f, 10.6f, 48 })));
  MOPPE_CHECK (!touches (position ({ 64.9f, 10.4f, 48 })));
  MOPPE_CHECK (!touches (position ({ 65.3f, 10.4f, 49.3f })));
  MOPPE_CHECK (!touches (position ({ 65.45f, 10.85f, 48 })));
}
