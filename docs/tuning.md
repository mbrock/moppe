# Tuning the game

Name a number when changing it would change a design choice. Keep it
where someone working on that behaviour will look. For example, to let
the bike slide longer after releasing the brake, lower `bike_rig::skid_off`
in `mov/rigid_bike.cc`. Leave `skid_on` alone. Both are rates: a larger
value closes the gap to the target faster.

## A literal count is a map, not a backlog

At `203e9f36`, 209 hand-written `.cc` files under `moppe/` contained
27,489 decimal `f` literals other than zero and one. This counts occurrences
like `.3f` and `2.f` after `tools/units-report` strips comments, strings
and generated files. It includes named constants and omits headers.

| Area | Occurrences | What to look for |
| --- | ---: | --- |
| `game` | 22,235 | Placement, colour palettes, HUD spacing, gait |
| `render` and `renderer` | 2,227 | Tree shapes and pass defaults |
| `terrain` and `map` | 1,991 | Thresholds that affect generated land |
| `mov` | 827 | Response rates, contact limits and assists |
| Other | 209 | Site, platform and hardware code |

`game/trailhead_base_render.cc` alone accounts for 2,516. Naming every
coordinate would obscure the shapes. Look first for a threshold buried in
a branch, a curve split across functions, or callers that must agree.

## Give each choice one owner

- Keep one calculation's settings together as local `constexpr` values
  (the tether in `Walker::update`). For a curve, keep the samples together
  (`wading_speed`). Leave identities, axis signs, formula coefficients
  and local numerical guards in the maths.
- Group related settings in a private namespace in the owning `.cc`
  (`stride`, `swim`, `pivot` in `shared/walker.cc`). Name the effect and
  explain the relationship: `swim::leave_depth` sits below `enter_depth`
  so a wave cannot switch the gait back and forth.
- Use [typed quantities](typed-quantities.md), including `proportion_t`
  for a share, `control_signal_t` for a stick threshold and `per_second_t`
  for a response rate. Keep units through the calculation. Convert at
  boundaries such as Box3D's steering motor.
- Put values that vary by model in the existing preset (`BikeRig`). Keep
  shared rider assists in `bike_rig`, jets in `vehicle_rig`, and capsule
  movement in `mov/character.cc`. Expose a constant in a header only when
  callers need it, as the pose solver needs `Character::jump_speed`.
  Equal values can be independent: carving and reversing both use 1.5 m/s.

## Separate extraction from retuning

Keep float precision, operation order and comparisons intact. Even replacing
the bike's `1.5707963f` with `PI / 2` changes a bit. Replay identical inputs
and compare movement state each tick. Run the tests and `tools/units-report
--check`; update the units baseline when the typed share rises. For land,
compare [world fingerprints](determinism.md) too. They don't test movement.

Start with compiled defaults. If rebuilding interrupts tuning, try a
developer-only editor for one typed preset. Validate related values together,
apply the preset on reset, and record it with the replay. A mutable global
slider would let identical inputs produce different runs.
