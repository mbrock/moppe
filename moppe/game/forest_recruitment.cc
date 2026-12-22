#include <moppe/game/forest_recruitment.hh>

namespace moppe::game::woodland {
  namespace {
    // Birch is the pioneer: it holds the edges of the spruce, wet ground,
    // and open land inside its groves. A few birches stand anywhere.
    bool is_birch (const Candidate& candidate, map::SurfaceMoisture moisture) {
      const auto odds =
        birch_probability (candidate.cover, candidate.grove, moisture);
      return draw (candidate.identity, 7).numerical_value_in (one) <
             odds.numerical_value_in (one);
    }

    // A stand is no older than the ground under it has had to grow one:
    // on a burn of a decade the trees are all saplings, and by a century
    // every age is there again.
    ForestAge age_from_identity (std::uint32_t identity,
                                 map::StandRecovery recovery) {
      // Young ground draws from the younger end of the ages only.
      const proportion_t age_draw =
        draw (identity, 6) * std::lerp (0.2f,
                                        1.0f,
                                        band (0.03f * map::stand_recovery[one],
                                              0.6f * map::stand_recovery[one],
                                              recovery)
                                          .numerical_value_in (one));
      if (age_draw < 0.18f * proportion[one])
        return ForestAge::Sapling;
      if (age_draw < 0.46f * proportion[one])
        return ForestAge::Young;
      if (age_draw < 0.94f * proportion[one])
        return ForestAge::Mature;
      return ForestAge::Ancient;
    }
  }

  void sprout (ForestForm& form,
               meters_t& height,
               meters_t& crown_radius,
               map::SpruceAbundance spruce,
               map::PineAbundance pine,
               map::BirchAbundance birch,
               proportion_t roadside,
               std::uint32_t identity) {
    const auto share = [] (auto abundance) {
      return proportion_t (abundance.numerical_value_in (one) *
                           proportion[one]);
    };
    const auto of = [] (proportion_t a, proportion_t b) {
      return quantity_cast<proportion> (a * b);
    };
    constexpr proportion_t whole = 1.0f * proportion[one];
    const proportion_t w_spruce = 0.30f * whole + share (spruce);
    const proportion_t w_pine =
      of (share (pine), 0.2f * whole + 0.8f * roadside);
    const proportion_t w_birch =
      of (0.14f * whole + share (birch), 0.25f * whole + 0.75f * roadside);
    const proportion_t pick =
      of (draw (identity, 9), w_spruce + w_pine + w_birch);
    form = pick < w_spruce            ? ForestForm::Conifer
           : pick < w_spruce + w_pine ? ForestForm::Pine
                                      : ForestForm::Broadleaf;
    const bool conifer = form == ForestForm::Conifer;
    // Most are waist to head high. A few got away early.
    const proportion_t along = draw (identity, 4);
    height = lerp ((conifer ? 1.1f : 1.5f) * u::m,
                   (conifer ? 6.2f : 7.0f) * u::m,
                   of (along, along));
    crown_radius = (conifer ? 0.27f : 0.24f) *
                   lerp (0.85f * height, 1.15f * height, draw (identity, 5));
  }

  TreeSizeFactor size_for_age (ForestAge age, std::uint32_t identity) {
    // Each age spans its own range of sizes; the draw says where in it.
    const proportion_t along = draw (identity, 4);
    const auto between = [along] (float least, float range) {
      return least * tree_size_factor[one] +
             range * along.numerical_value_in (one) * tree_size_factor[one];
    };
    switch (age) {
    case ForestAge::Sapling:
      return between (0.18f, 0.27f);
    case ForestAge::Young:
      return between (0.48f, 0.32f);
    case ForestAge::Mature:
      return between (0.78f, 0.42f);
    case ForestAge::Ancient:
      return between (1.25f, 0.45f);
    }
    return 1.0f * tree_size_factor[one];
  }

  void mature (ForestSite& site, const Candidate& candidate, bool recent_cut) {
    // A snag was the old stand before the fire, with its top broken off.
    if (candidate.origin == Origin::snag) {
      site.age = draw (candidate.identity, 12) < 0.25f * proportion[one]
                   ? ForestAge::Ancient
                   : ForestAge::Mature;
      site.size =
        size_for_age (site.age, candidate.identity) *
        (0.45f +
         0.45f * draw (candidate.identity, 13).numerical_value_in (one));
      site.form = ForestForm::Snag;
      return;
    }
    site.age = age_from_identity (candidate.identity, candidate.recovery);
    // After a cut, the first trees to return on the bright
    // strip along the track are mostly young. Let the old
    // canopy from farther back still reach over it.
    if (recent_cut) {
      const proportion_t birth = draw (candidate.identity, 31);
      if (birth < 0.57f * proportion[one])
        site.age = ForestAge::Sapling;
      else if (birth < 0.86f * proportion[one])
        site.age = ForestAge::Young;
    }

    const auto moisture =
      candidate.moisture == 0.0f * map::surface_moisture[one]
        ? site.moisture
        : candidate.moisture;
    // Which tree: drawn by the canopy's shares here, so a stand at an
    // edge mixes its neighbours. Birch's pioneers, and its groves among
    // the spruce, are birch whatever the draw.
    const std::array<proportion_t, 4> shares {
      candidate.spruce, candidate.pine, candidate.birch, candidate.fell
    };
    const proportion_t total = shares[0] + shares[1] + shares[2] + shares[3];
    proportion_t left =
      draw (candidate.identity, 9) * total.numerical_value_in (one);
    std::size_t kind = 0;
    while (kind < 3 && left >= shares[kind])
      left -= shares[kind++];
    // Where no tree has come back yet, the first to is a birch.
    if (total <= 0.0f * proportion[one])
      kind = candidate.recovery < 0.5f * map::stand_recovery[one] ? 2 : 0;
    ForestForm form = kind == 1   ? ForestForm::Pine
                      : kind == 0 ? ForestForm::Conifer
                      : kind == 3 ? ForestForm::FellBirch
                                  : ForestForm::Broadleaf;
    if (form != ForestForm::FellBirch &&
        (candidate.origin == Origin::pioneer ||
         (form == ForestForm::Conifer && is_birch (candidate, moisture))))
      form = ForestForm::Broadleaf;
    // Toward the treeline the trees shrink: the fell birch low and
    // many-crowned, spruce stunted to krummholz among it. A bog's pines
    // are old and no taller than a person or two.
    const proportion_t fell_share =
      (total > 0.0f * proportion[one]
         ? (candidate.fell / total).numerical_value_in (one)
         : 0.0f) *
      proportion[one];
    scale_factor_t shrink = 1.0f * scale_factor[one];
    if (form == ForestForm::FellBirch)
      shrink = fell_shrink;
    else if (form == ForestForm::Conifer)
      shrink =
        (1.0f - 0.6f * fell_share.numerical_value_in (one)) * scale_factor[one];
    else if (form == ForestForm::Pine)
      shrink = std::lerp (1.0f, 0.28f, candidate.bog.numerical_value_in (one)) *
               (1.0f - 0.4f * fell_share.numerical_value_in (one)) *
               scale_factor[one];
    // And young ground grows young trees smaller still.
    shrink *= recovery_scale (candidate.recovery).numerical_value_in (one);
    site.size = size_for_age (site.age, candidate.identity) *
                shrink.numerical_value_in (one);
    site.form = form;
  }
}
