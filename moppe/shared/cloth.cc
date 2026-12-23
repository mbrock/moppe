#include <moppe/shared/cloth.hh>

#include <moppe/render/draw.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/figure_detail.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace moppe::game {
  namespace cloth_sim {
    constexpr int width = Cloth::columns;
    constexpr int height = Cloth::rows;
    constexpr int count = width * height;
    // Two trunk, six pack, eight limb and eight machine capsules.
    constexpr int max_contacts = 24;
    constexpr meters_t lock_length = .35f * u::m;
    const direction_t down = unit_direction (Vec3 (0, -1, 0));

    displacement_t between (const position_t& a, const position_t& b) {
      return quantity_cast<isq::displacement> (a - b);
    }

    displacement_t bounded (displacement_t d, meters_t radius) {
      const auto length = d.magnitude ();
      return length > radius ? d * scalar_value (radius / length) : d;
    }

    template <Quantity Q>
    direction_t unit (const Q& d, direction_t fallback) {
      const auto v = d.numerical_value_in (Q::unit);
      return length2 (v) > 1e-10f ? unit_direction (normalized (v)) : fallback;
    }

    velocity_t along_speed (direction_t n, speed_t speed) {
      return quantity_cast<isq::velocity> (n * speed);
    }

    speed_t component (velocity_t v, direction_t n) {
      return dot (v, n).numerical_value_in (u::m / u::s) * u::m / u::s;
    }

    // Both the spring anchor and the cut of the felt follow the gaze,
    // including when the rider looks across a turn.
    struct Yule {
      displacement_t brim, drop;
      meters_t radius;

      explicit Yule (const AvatarSkeleton& k) {
        const bool shell = k.full_face_helmet;
        const auto right = unit (cross (k.head_up, k.head_forward), k.right);
        brim = along (k.head_up, (shell ? .256f : .216f) * u::m) +
               along (k.head_forward, (shell ? .016f : .024f) * u::m);
        radius = (shell ? .122f : .098f) * u::m;
        drop = along (right, .153f * u::m) -
               along (k.head_forward, .17f * u::m) +
               along (k.head_up, .092f * u::m);
      }
    };

    // The pinned yoke follows the shoulder line. The gathers
    // at the neck open towards a wider, softly scalloped hem. Cut extra
    // cloth over the rucksack so that it can clear the top and bedroll.
    displacement_t pattern (int row, int column, bool pack) {
      const magnitude_t u = (2.f * column / (width - 1) - 1.f) * one;
      const magnitude_t v = (1.f * row / (height - 1)) * one;
      const auto square = scalar_value (u * u);
      const auto sweep = std::min (1.f, row * .25f);
      const auto skirt = std::clamp ((row - 7) / 9.f, 0.f, 1.f);
      const radians_t fold =
        (3.3f * scalar_value (u) + .36f * scalar_value (v)) * PI * u::rad;
      const auto pleat =
        (.013f + .023f * scalar_value (v)) * u::m * libm::cos (fold) * sweep;
      const auto x = (.265f + .034f * std::min (1.f, row * .5f) -
                      .034f * std::min (1.f, row / 7.f) + .145f * skirt) *
                     u::m;
      auto y = (.101f - 1.13f * scalar_value (v)) * u::m;
      auto back = (.101f + .126f * sweep + .048f * skirt) * u::m;
      if (pack) {
        const auto arc = sweep * 1.32f * u::rad;
        y = (.101f - .086f * sweep - .079f * sweep * sweep -
             .078f * std::max (0, row - 4)) *
            u::m;
        // Extra cloth over the carry loop. The cut needs enough
        // rise to keep the middle above it during a strap hoist.
        const auto middle = std::max (0.f, 1.f - 2.25f * square);
        y += .034f * u::m * middle * (4.f * sweep * (1.f - sweep));
        back = (.101f + .253f * libm::sin (arc)) * u::m;
      }
      // Wrap forward around the sleeve caps, gathering the outer
      // panels beside the bag before flaring them below the belt.
      y += square *
           (-.021f - .085f * sweep + .151f * skirt - .023f * square * square) *
           u::m;
      back += pleat -
              square *
                (.157f - (pack ? .004f : .053f) * sweep - .067f * skirt) * u::m;
      return displacement (x * scalar_value (u), y, -back);
    }

    struct Capsule {
      displacement_t a {}, b {};
      meters_t radius {};
    };

    // All persistent positions are relative to the hips, in world axes.
    // Velocities remain inertial. Rebasing does not inject a gust.
    struct Frame {
      position_t root {}, origin {};
      displacement_t shoulders {};
      direction_t right, up, forward;
      std::array<displacement_t, 5> ties {};
      bool yule = false;
      std::array<Capsule, max_contacts> contacts {};
      int used = 0;

      displacement_t fit (const displacement_t& pattern) const {
        return shoulders + along (right, x_of (pattern)) +
               along (up, y_of (pattern)) + along (forward, z_of (pattern));
      }

      Frame (const AvatarSkeleton& k, const ClothInput& input)
          : root (k.pelvis), origin (input.origin) {
        const auto local = [&] (const position_t& p) {
          return between (p, root);
        };
        const auto add =
          [&] (displacement_t a, displacement_t b, meters_t radius) {
            if (used < int (contacts.size ()) && radius > meters_t {})
              contacts[used++] = { a, b, radius };
          };
        forward = k.chest_forward;
        up = k.chest_up;
        right = unit (cross (up, forward), k.right);
        shoulders = (local (k.shoulder[0]) + local (k.shoulder[1])) * .5f;
        const bool shell = k.full_face_helmet;
        ties[0] = local (k.neck) -
                  along (k.head_forward, (shell ? .077f : .084f) * u::m) +
                  along (k.head_up, (shell ? .045f : .209f) * u::m);
        ties[1] = local (k.waist);
        yule = input.yule;
        if (yule) {
          const Yule hat (k);
          ties[4] = local (k.neck) + hat.brim + hat.drop;
        }
        for (int i = 0; i < 2; ++i)
          ties[i + 2] =
            local (k.shoulder[i]) + between (k.elbow[i], k.shoulder[i]) * .63f;
        if (!input.cloak)
          return;
        add ({}, local (k.chest), .188f * u::m);
        add (local (k.shoulder[0]), local (k.shoulder[1]), .109f * u::m);
        if (input.backpack) {
          // Same chest frame and rolling pack pivot as figure.cc.
          // Fit the padded lid, pocket flaps, map case and bedroll,
          // including enough clearance for the edges between particles.
          const auto spine = unit (between (k.neck, k.chest), up);
          const auto rib = unit (cross (spine, forward), right);
          const auto face = unit (cross (rib, spine), forward);
          const auto c = libm::cos (k.pack_roll);
          const auto s = libm::sin (k.pack_roll);
          const auto across = rib * c + spine * s;
          const auto rise = spine * c - rib * s;
          const auto pivot = local (k.chest) + along (spine, .15f * u::m) +
                             along (up, k.pack_lift);
          const auto lid =
            pivot - along (rise, .059f * u::m) - along (face, .210f * u::m);
          const auto top = lid - along (rise, .065f * u::m);
          const auto low =
            pivot - along (rise, .435f * u::m) - along (face, .232f * u::m);
          add (lid - along (across, .117f * u::m),
               lid + along (across, .117f * u::m),
               .118f * u::m);
          // The carry loop stands above the middle of the lid.
          // A narrow loop can pass between adjacent particles.
          // Support the full span of cloth bridging those samples.
          const auto crown =
            pivot - along (rise, .008f * u::m) - along (face, .214f * u::m);
          add (crown - along (across, .064f * u::m),
               crown + along (across, .064f * u::m),
               .094f * u::m);
          for (int side : { -1, 1 }) {
            const auto pocket = along (across, side * .108f * u::m);
            add (top + pocket, low + pocket, .129f * u::m);
          }
          add (top - along (face, .015f * u::m), low, .130f * u::m);
          add (low - along (across, .153f * u::m),
               low + along (across, .153f * u::m),
               .09f * u::m);
        }
        for (int i = 0; i < 2; ++i) {
          add (local (k.shoulder[i]), local (k.elbow[i]), .083f * u::m);
          add (local (k.elbow[i]), local (k.wrist[i]), .061f * u::m);
          add (local (k.hip[i]), local (k.knee[i]), .112f * u::m);
          add (local (k.knee[i]), local (k.ankle[i]), .078f * u::m);
        }
        if ((input.seated || input.riding) && input.obstacles.empty ()) {
          auto seat = -along (k.up, .172f * u::m);
          add (seat - along (k.forward, .32f * u::m),
               seat + along (k.forward, .14f * u::m),
               .157f * u::m);
        }
        for (const auto& c : input.obstacles)
          add (local (c.a), local (c.b), c.radius);
      }
    };

    // The small pieces follow a damped mass at the tie. Solve the
    // spring implicitly, so a sudden swing of a sleeve stays bounded.
    struct Trim {
      displacement_t offset {};
      velocity_t speed {};

      void follow (seconds_t dt,
                   velocity_t anchor,
                   velocity_t wind,
                   per_second_t frequency,
                   meters_t limit,
                   magnitude_t damping = 1.45f * one) {
        const auto k = frequency * dt;
        const auto air = (wind - anchor) * scalar_value (2.f / u::s * dt);
        const auto restore =
          quantity_cast<isq::velocity> (offset * frequency * frequency * dt);
        const auto relative = (speed - anchor + air - restore) /
                              (1.f + scalar_value (k * (damping + k)));
        speed = relative + anchor;
        offset = bounded (
          offset + quantity_cast<isq::displacement> (relative * dt), limit);
      }

      void trail (seconds_t dt,
                  velocity_t anchor,
                  velocity_t air,
                  blend_weight_t wet,
                  bool underwater) {
        // A pendulum has no radial velocity. Project both position
        // and speed after integration to prevent length creep.
        const auto damp = (underwater ? 14.f : 3.8f) / u::s;
        const auto drag =
          (underwater ? 7.f : 1.17f - .5f * wet.numerical_value_in (one)) /
          u::s;
        velocity_t v =
          (speed - anchor) * std::exp (-scalar_value (damp * dt)) +
          (air - speed) * scalar_value (drag * dt) +
          along_speed (down, standard_gravity * dt * (underwater ? -.1f : 1.f));
        auto radial = unit (along (down, lock_length) + offset +
                              quantity_cast<isq::displacement> (v * dt),
                            down);
        // The tie resists folding up against the back of the head.
        // Keep the tip inside a sixty-degree cone around vertical.
        if (dot (radial, down).numerical_value_in (one) < .5f) {
          const auto horizontal =
            unit (radial - down * dot (radial, down).numerical_value_in (one),
                  unit_direction (Vec3 (0, 0, -1)));
          radial = down * .5f + horizontal * std::sqrt (.75f);
          const auto out = horizontal * .5f - down * std::sqrt (.75f);
          v -= along_speed (out, std::max (component (v, out), speed_t {}));
        }
        offset = along (radial, lock_length) - along (down, lock_length);
        speed = anchor + v - along_speed (radial, component (v, radial));
      }
    };

    struct Particle {
      displacement_t x {};
      velocity_t v {};
    };

    struct Link {
      int a, b;
      meters_t rest;
      // Equal mass XPBD, the square is compliance times particle mass.
      seconds_t softness;
      meters_t lambda {};
    };

    // The hem has three extra rows for its bands. Each coloured face
    // and binding reuses points on this double-sided surface. Only the
    // shading differs across seams, so the sun needs 600 points rather
    // than a second draw of all 3552 corners.
    constexpr int face_points = count + 3 * width;
    constexpr auto stripes = std::array { .62f, .74f, .84f };

    constexpr meters_t thickness (int i) {
      const auto edge =
        i >= count - width || !(i % width) || (i + 1) % width == 0;
      return (edge ? .009f : .004f) * u::m;
    }

    // Cut by the distance along each warp and weft in the rest pattern,
    // before wet weight or air pressure stretches the cloth. The yarn
    // should travel with the folds instead of swimming over the surface.
    struct Chart {
      struct Thread {
        meters_t u {}, v {};
      };
      std::array<Thread, face_points> yarn {};

      explicit Chart (bool pack) {
        for (int r = 0; r < height; ++r) {
          const int start = r * width;
          for (int c = 0; c < width; ++c) {
            const auto p = pattern (r, c, pack);
            const int i = start + c;
            if (c)
              yarn[i].u =
                yarn[i - 1].u + (p - pattern (r, c - 1, pack)).magnitude ();
            if (r)
              yarn[i].v =
                yarn[i - width].v + (p - pattern (r - 1, c, pack)).magnitude ();
          }
          const auto centre = yarn[start + width / 2].u;
          for (int c = 0; c < width; ++c)
            yarn[start + c].u -= centre;
        }
        for (int j = count; j < face_points; ++j) {
          const int i = count - 2 * width + j % width;
          const auto t = stripes[(j - count) / width];
          const auto& a = yarn[i];
          const auto& b = yarn[i + width];
          yarn[j] = { a.u + (b.u - a.u) * t, a.v + (b.v - a.v) * t };
        }
      }
    };

    struct Cut {
      enum Dye : std::uint8_t { outer, lining, trim, binding };
      static constexpr int quads =
        2 * (width - 1) * (height + 2) + 2 * (width + height - 2);
      std::array<std::uint16_t, 6 * quads> corners {};
      std::array<Dye, quads> dyes {};

      constexpr Cut () {
        int n = 0;
        const auto quad = [&] (int a, int b, int c, int d, Dye dye) {
          dyes[n] = dye;
          auto* p = corners.data () + 6 * n++;
          p[0] = a;
          p[1] = b;
          p[2] = c;
          p[3] = dye == binding ? a : c;
          p[4] = dye == binding ? c : b;
          p[5] = d;
        };
        const auto bind = [&] (int a, int b) {
          quad (a, a + face_points, b + face_points, b, binding);
        };
        for (int r = 0; r < height - 1; ++r) {
          for (int c = 0; c < width - 1; ++c) {
            const int a = r * width + c, b = a + width;
            const auto band = [&] (int u, int v, Dye dye) {
              quad (u, u + 1, v, v + 1, dye);
            };
            const auto back = [&] (int u, int v) {
              u += face_points;
              v += face_points;
              quad (u, v, u + 1, v + 1, lining);
            };
            if (r == height - 2) {
              const int j = count + c;
              band (a, j, outer);
              band (j, j + width, lining);
              band (j + width, j + 2 * width, trim);
              band (j + 2 * width, b, lining);
              back (a, j);
              back (j, j + width);
              back (j + width, j + 2 * width);
              back (j + 2 * width, b);
            } else {
              band (a, b, outer);
              back (a, b);
            }
            if (!r)
              bind (a, a + 1);
            if (!c)
              bind (b, a);
            if (r == height - 2)
              bind (b + 1, b);
            if (c == width - 2)
              bind (a + 1, b + 1);
          }
        }
      }
    };
    constexpr Cut cut;

    direction_t cloth_normal (int i, direction_t fallback, auto point) {
      const int col = i % width;
      const auto right =
        point (col < width - 1 ? i + 1 : i) - point (col ? i - 1 : i);
      const auto down = point (std::min (i + width, count - width + col)) -
                        point (std::max (i - width, col));
      return unit (cross (right, down), fallback);
    }

    struct Panel;

    struct Shell {
      std::array<displacement_t, face_points * 2> point;
      std::array<direction_t, face_points> normal;

      Shell (const Panel& panel, direction_t back);
    };

    struct Panel {
      std::optional<Shell> shell;
      static constexpr int yoke_size = 4 * width;
      std::array<Particle, count> points {};
      std::array<displacement_t, yoke_size> yoke {};
      std::array<meters_t, count> reach {};
      std::vector<Link> links;

      Panel (const Frame& pose, bool pack) {
        for (int i = 0; i < count; ++i) {
          const auto cut = pattern (i / width, i % width, pack);
          points[i].x = pose.fit (cut);
          if (i < yoke_size)
            yoke[i] = cut;
        }
        links.reserve (count * 6);
        for (int i = 0; i < count; ++i) {
          const auto link = [&] (int j, seconds_t softness) {
            if (i >= width || j >= width)
              links.push_back (
                { i, j, (points[i].x - points[j].x).magnitude (), softness });
          };
          // Warp, weft, both shear diagonals and softer bending
          // springs across each pair of neighbouring triangles.
          if (i >= width) {
            link (i - width, .00045f * u::s);
            reach[i] = reach[i - width] + 1.046f * links.back ().rest;
          }
          if (i % width)
            link (i - 1, .00065f * u::s);
          if (i % width && i >= width) {
            link (i - width - 1, .003f * u::s);
            links.push_back (
              { i - 1,
                i - width,
                (points[i - 1].x - points[i - width].x).magnitude (),
                .003f * u::s });
          }
          if (i >= 2 * width)
            link (i - 2 * width, .012f * u::s);
          if (i % width >= 2)
            link (i - 2, .009f * u::s);
        }
      }

      direction_t normal (int i, direction_t fallback) const {
        return cloth_normal (i, fallback, [&] (int j) { return points[j].x; });
      }

      void constrain (Link& link, seconds_t dt) {
        auto& a = points[link.a].x;
        auto& b = points[link.b].x;
        const auto arm = b - a;
        const meters_t length = arm.magnitude ();
        if (length < .00001f * u::m)
          return;
        const auto alpha = (link.softness / dt) * (link.softness / dt);
        const int free = int (link.a >= width) + int (link.b >= width);
        const meters_t dl =
          (link.rest - length - link.lambda * scalar_value (alpha)) /
          (free + scalar_value (alpha));
        link.lambda += dl;
        const auto correction = arm * scalar_value (dl / length);
        if (link.a >= width)
          a -= correction;
        if (link.b >= width)
          b += correction;
      }
    };

    Shell::Shell (const Panel& panel, direction_t back) {
      for (int i = 0; i < count; ++i)
        point[i] = panel.points[i].x;

      // Cut rounded corners over the heads of the sleeves. Follow a
      // quadratic across the two outer tips without moving a single
      // simulation pin. The sun sees the very same binding and normals.
      for (int i : { 0, width - 1 }) {
        const auto across = i == 0 ? 1 : -1;
        const auto a = point[i + across], b = point[i], c = point[i + width];
        const auto curve = [&] (auto t) {
          return b + (a - b) * ((1.f - t) * (1.f - t)) + (c - b) * (t * t);
        };
        point[i + across] = curve (.12f);
        point[i] = curve (.5f);
        point[i + width] = curve (.88f);
      }
      for (int i = 0; i < count; ++i)
        normal[i] = cloth_normal (i, back, [&] (int j) { return point[j]; });
      for (int i = 0; i < count; ++i) {
        const auto d = along (normal[i], .5f * thickness (i));
        point[i + face_points] = point[i] - d;
        point[i] += d;
      }
      // Weave a narrow ochre stripe into the doubled hem. Subdivide
      // the panel itself so the stripe cannot flicker.
      for (int j = count; j < face_points; ++j) {
        const auto i = count - 2 * width + j % width;
        const auto t = stripes[(j - count) / width];
        normal[j] =
          unit (normal[i] + (normal[i + width] - normal[i]) * t, normal[i]);
        for (int face : { 0, face_points }) {
          const auto& a = point[face + i];
          const auto& b = point[face + i + width];
          point[face + j] = a + (b - a) * t;
        }
      }
    }

    // The near end of a capsule may be the far end of another. Reapply
    // contact between constraint sweeps so a seam never pulls through.
    struct Contact {
      displacement_t a;
      direction_t axis;
      meters_t radius, length;

      void project (displacement_t& p, direction_t back) const {
        const auto d = p - a;
        const meters_t t = dot (d, axis).numerical_value_in (u::m) * u::m;
        const auto delta =
          d - along (axis, std::clamp (t, meters_t {}, length));
        if (dot (delta, delta).numerical_value_in (u::m * u::m) <
            meters_value (radius) * meters_value (radius))
          p += along (unit (delta, back), radius) - delta;
      }
    };

    // Air is sheltered behind the shoulders. Eddies leaving the two
    // shoulders alternately lift and twist the panel. Convect their
    // pressure downstream at half the free stream speed. The solver
    // sees only the air velocity, never a prescribed ripple in the hem.
    struct Wake {
      velocity_t lift {}, twist {};

      Wake (const Frame& pose,
            speed_t headwind,
            seconds_t time,
            meters_t distance) {
        if (headwind <= speed_t {})
          return;
        const auto speed = std::min (headwind, 16.f * u::m / u::s);
        const auto gust =
          speed * .188f *
          std::min (1.f, scalar_value (speed / (7.f * u::m / u::s)));
        const auto lag = distance / std::max (speed * .5f, 2.f * u::m / u::s);
        const auto t = time - lag;
        const auto wave = [&] (radians_per_second_t frequency) {
          return libm::sin (t * frequency);
        };
        const auto broad = wave (8.3f * u::rad / u::s);
        const auto ripple = wave (14.1f * u::rad / u::s);
        const auto alternating = wave (11.4f * u::rad / u::s);
        lift = along_speed (pose.up, gust * (.74f * broad + .37f * ripple)) +
               along_speed (pose.right, gust * .39f * alternating);
        twist = along_speed (pose.up, gust * .63f * alternating);
      }
    };

    void advance (Panel& panel,
                  const Frame& prev,
                  const Frame& next,
                  const ClothInput& input,
                  const displacement_t& travel,
                  seconds_t dt,
                  seconds_t time,
                  proportion_t t) {
      auto& points = panel.points;
      const auto fraction = t.numerical_value_in (one);
      const auto wet = input.wetness.numerical_value_in (one);
      const auto water = input.submerged;
      const auto drag = (water ? 4.5f : .91f - .51f * wet) / u::m;
      const auto gravity = standard_gravity * (water ? -.16f : 1.f);
      const velocity_t root_velocity =
        quantity_cast<isq::velocity> (travel / dt);
      const speed_t stream = (input.wind - root_velocity).magnitude ();
      const auto damping =
        (water ? 9.f : 3.7f + 2.8f * wet) / u::s + stream * (.19f / u::m);
      const auto inertia = std::exp (-scalar_value (damping * dt));
      const auto headwind =
        water ? speed_t {}
              : component (root_velocity - input.wind, next.forward);
      std::array<displacement_t, count> old;
      for (int i = 0; i < count; ++i)
        old[i] = points[i].x;

      // Pressure is normal to the cloth. A streaming cloak spills the
      // wind whereas a crosswind can fill it like a sail. Saturate the
      // impulse against relative air speed even at motorcycle speeds.
      for (int row = 1; row < height; ++row) {
        const auto station = row * width;
        const Wake wake (
          next, headwind, time, panel.reach[station + width / 2]);
        for (int col = 0; col < width; ++col) {
          const auto i = station + col;
          const direction_t n = panel.normal (i, -next.forward);
          auto& v = points[i].v;
          const auto air = input.wind + wake.lift +
                           wake.twist * (2.f * col / (width - 1) - 1.f);
          const auto normal_speed = component (air - v, n);
          const auto flow = scalar_value (normal_speed / (14.f * u::m / u::s));
          const speed_t incident = normal_speed / std::sqrt (1.f + flow * flow);
          const auto pressure = drag * abs (incident) * dt;
          v += along_speed (
            n, incident * (1.f - std::exp (-scalar_value (pressure))));
          v += along_speed (down, gravity * dt);
          v = root_velocity + (v - root_velocity) * inertia;
        }
      }
      for (int i = width; i < count; ++i)
        points[i].x +=
          quantity_cast<isq::displacement> (points[i].v * dt) - travel;
      // Move pins and collision volumes through all the intermediate
      // poses. Jumping straight to the last pose gives a spurious kick.
      const auto lerp = [&] (displacement_t a, displacement_t b) {
        return a + (b - a) * fraction;
      };
      std::array<displacement_t, Panel::yoke_size> yoke;
      for (int i = 0; i < Panel::yoke_size; ++i)
        yoke[i] = lerp (prev.fit (panel.yoke[i]), next.fit (panel.yoke[i]));
      for (int i = 0; i < width; ++i)
        points[i].x = yoke[i];
      std::array<Contact, max_contacts> contacts;
      for (int i = 0; i < next.used; ++i) {
        const auto& b = next.contacts[i];
        // A vehicle can swap its own contacts for the generic seat
        // during boarding. Never sweep between unrelated obstacles.
        const auto& a = prev.used == next.used ? prev.contacts[i] : b;
        const auto anchor = lerp (a.a, b.a);
        const auto axis = lerp (a.b, b.b) - anchor;
        contacts[i] = {
          anchor, unit (axis, down), b.radius, axis.magnitude ()
        };
      }

      for (auto& link : panel.links)
        link.lambda = {};
      for (int pass = 0; pass < 5; ++pass) {
        // Alternate the sweep to keep the weave from biasing one side.
        if (pass % 2 == 0) {
          for (auto& link : panel.links)
            panel.constrain (link, dt);
        } else {
          for (auto it = panel.links.rbegin (); it != panel.links.rend (); ++it)
            panel.constrain (*it, dt);
        }
        if (pass % 2 == 0)
          for (int i = width; i < count; ++i) {
            // A fast rider can exhaust a short solver budget before
            // tension reaches the hem. A strip cannot extend further
            // than the sum of its warp lengths.
            const auto pin = points[i % width].x;
            points[i].x = pin + bounded (points[i].x - pin, panel.reach[i]);
            // A lined yoke fastened to the pack straps has less give
            // near the collar. Ease out the tether over the bag lid.
            if (i < Panel::yoke_size && input.backpack) {
              const int row = i / width;
              points[i].x =
                yoke[i] + bounded (points[i].x - yoke[i],
                                   (.006f + .005f * row * row) * u::m);
            }
            for (int j = 0; j < next.used; ++j)
              contacts[j].project (points[i].x, -next.forward);
          }
      }
      // Recover velocity from the constrained motion, including contact.
      const speed_t limit = 18.f * u::m / u::s;
      for (int i = width; i < count; ++i) {
        const auto relative = bounded (points[i].x - old[i], limit * dt);
        points[i].v =
          root_velocity + quantity_cast<isq::velocity> (relative / dt);
      }
    }
  }

  struct Cloth::Simulation {
    cloth_sim::Frame pose;
    seconds_t time;
    velocity_t speed {};
    blend_weight_t wet;
    bool backpack;
    std::array<cloth_sim::Trim, 5> ties {};
    std::unique_ptr<cloth_sim::Panel> panel;

    Simulation (const cloth_sim::Frame& frame, const ClothInput& input)
        : pose (frame), time (input.time), wet (input.wetness),
          backpack (input.backpack) {
      if (input.cloak) {
        panel = std::make_unique<cloth_sim::Panel> (frame, backpack);
        // Seat the cloth against the body before drawing its first frame.
        for (int i = 0; i < 4; ++i)
          cloth_sim::advance (*panel,
                              pose,
                              pose,
                              input,
                              {},
                              (1.f / 120.f) * u::s,
                              input.time,
                              1.f * proportion[one]);
      }
    }
  };

  Cloth::Cloth () = default;
  Cloth::~Cloth () = default;
  Cloth::Cloth (Cloth&&) noexcept = default;
  Cloth& Cloth::operator= (Cloth&&) noexcept = default;

  void Cloth::reset () {
    m_sim.reset ();
  }

  void Cloth::step (const AvatarSkeleton& pose, const ClothInput& input) {
    using namespace cloth_sim;
    const Frame current (pose, input);
    const auto elapsed = m_sim ? input.time - m_sim->time : seconds_t {};
    displacement_t travel {};
    if (m_sim)
      travel = between (current.origin, m_sim->pose.origin) +
               between (current.root, m_sim->pose.root);
    if (!m_sim || elapsed < seconds_t {} || elapsed > .20f * u::s ||
        bool (m_sim->panel) != input.cloak ||
        (input.cloak && m_sim->backpack != input.backpack) ||
        travel.magnitude () > .6f * u::m + elapsed * (72.f * u::m / u::s)) {
      m_sim = std::make_unique<Simulation> (current, input);
      return;
    }
    if (elapsed < .00001f * u::s)
      return;
    if (m_sim->panel)
      m_sim->panel->shell.reset ();
    auto& old = m_sim->pose;
    // A cut to a moving vehicle can introduce an entire cruising speed
    // in one frame. Carry the cloth with that discontinuity. Ordinary
    // acceleration still reaches the fabric through its actual pins.
    const auto speed = quantity_cast<isq::velocity> (travel / elapsed);
    const auto impulse = speed - m_sim->speed;
    m_sim->speed = speed;
    constexpr speed_t limit = 4.f * u::m / u::s;
    if (impulse.magnitude () > limit) {
      const auto shift =
        impulse * (1.f - scalar_value (limit / impulse.magnitude ()));
      for (auto& tie : m_sim->ties)
        tie.speed += shift;
      if (m_sim->panel)
        for (auto& p : m_sim->panel->points)
          p.v += shift;
    }
    const int steps = std::clamp (
      int (std::ceil (seconds_value (elapsed) * 120.f - .0001f)), 1, 24);
    const auto dt = elapsed / steps;
    for (int s = 1; s <= steps; ++s) {
      const auto time = input.time - dt * (steps - s);
      const auto headwind = input.submerged
                              ? speed_t {}
                              : component (speed - input.wind, current.forward);
      const Wake wake (current, headwind, time, .24f * u::m);
      for (int i = 0; i < (current.yule ? 5 : 4); ++i) {
        auto& tie = m_sim->ties[i];
        const auto anchor = quantity_cast<isq::velocity> (
          (travel + current.ties[i] - old.ties[i]) / elapsed);
        if (i == 0) {
          tie.trail (
            dt, anchor, input.wind + wake.lift, input.wetness, input.submerged);
        } else if (i == 4) {
          // The heavy bobble rings longer than the cuffs. Start it at
          // the wearer's speed when they put the hat on in motion.
          if (!old.yule) {
            tie = { {}, speed };
            continue;
          }
          // As the tip streams out it presents less area. Leave room
          // for lift and bumps instead of pinning it at full stretch.
          constexpr auto stream = 7.5f * u::m / u::s;
          const auto flow = input.wind - speed;
          const auto gust =
            flow * scalar_value (stream / std::max (stream, flow.magnitude ()));
          tie.follow (dt,
                      anchor,
                      speed + gust + wake.lift,
                      13.f / u::s,
                      .125f * u::m,
                      .52f * one);
        } else
          tie.follow (dt,
                      anchor,
                      input.wind,
                      (i == 1 ? 32.f : 43.f) / u::s,
                      (i == 1 ? .05f : .03f) * u::m);
      }
      if (m_sim->panel)
        advance (*m_sim->panel,
                 old,
                 current,
                 input,
                 travel / steps,
                 dt,
                 time,
                 (float (s) / steps) * proportion[one]);
    }
    m_sim->time = input.time;
    m_sim->wet = input.wetness;
    old = current;
  }

  displacement_t Cloth::hair () const {
    return m_sim ? m_sim->ties[0].offset : displacement_t {};
  }

  displacement_t Cloth::pompom () const {
    return m_sim && m_sim->pose.yule ? m_sim->ties[4].offset
                                     : displacement_t {};
  }

  void draw_yule_hat (render::DrawList& dl,
                      const AvatarSkeleton& k,
                      bool elf,
                      DisplayColor skin) {
    using namespace cloth_sim;
    const Yule hat (k);
    const auto up = k.head_up;
    const auto tip =
      elf ? hat.drop * .47f + along (up, .24f * u::m) + k.pompom_sway * .55f
          : hat.drop + k.pompom_sway;
    const auto across = unit (cross (up, tip), k.right);
    const DisplayColor fleece { 1.f, .968f, .89f };
    dl.push ();
    dl.translate (k.neck);
    dl.translate (hat.brim);
    dl.lit (true);
    dl.set_texture (nullptr);
    dl.material ({}, .92f * proportion[one], {}, .34f * proportion[one]);

    // Sweep a taper along a quadratic bend. The cuff stays put, the
    // crown follows a fraction of the bobble's travel, and the last
    // ring disappears inside it. Stretch the opening over the brow.
    const auto peak = along (up, .318f * u::m);
    constexpr int slices = 24;
    struct Sample {
      displacement_t p;
      direction_t n;
    };
    std::array<Sample, slices + 1> previous {};
    const auto ring = [&] (displacement_t centre,
                           direction_t axis,
                           meters_t radius,
                           meters_t extra,
                           radians_t slope,
                           bool first) {
      const auto other = unit (cross (across, axis), k.head_forward);
      if (!first)
        dl.begin (render::Prim::QuadStrip);
      for (int j = 0; j <= slices; ++j) {
        const auto a = (2.f * PI * j / slices) * u::rad;
        const auto out = across * libm::cos (a) + other * libm::sin (a);
        const auto depth = dot (out, k.head_forward).numerical_value_in (one);
        const Sample next {
          centre + along (out, radius) + along (k.head_forward, extra * depth),
          out * libm::cos (slope) + axis * libm::sin (slope)
        };
        if (!first) {
          const auto& last = previous[j];
          dl.normal (last.n);
          dl.vertex (last.p);
          dl.normal (next.n);
          dl.vertex (next.p);
        }
        previous[j] = next;
      }
      if (!first)
        dl.end ();
    };
    const DisplayColor red (.88f, .045f, .084f);
    const DisplayColor green (.045f, .54f, .28f);
    dl.color (elf ? green : red);
    for (int i = 0; i <= 12; ++i) {
      const auto t = i / 12.f;
      const auto axis = unit (peak * (1.f - 2.f * t) + tip * t, up);
      ring (peak * (2.f * t * (1.f - t)) + tip * (t * t),
            axis,
            hat.radius * (1.f - t) + .012f * u::m * t,
            .019f * u::m * std::max (0.f, 1.f - 3.f * t),
            .23f * u::rad,
            i == 0);
    }
    dl.color (elf ? red : fleece);
    for (int i = -4; i <= 4; ++i) {
      const auto a = (i * PI / 6.f) * u::rad;
      ring (along (up, .033f * u::m * libm::sin (a)),
            up,
            hat.radius + .019f * u::m * libm::cos (a),
            .019f * u::m,
            a,
            i == -4);
    }
    if (elf) {
      // The pointed ears follow the head and tuck away under a helmet.
      if (!k.full_face_helmet) {
        const auto right = unit (cross (up, k.head_forward), k.right);
        dl.color (skin);
        for (int side : { -1, 1 }) {
          const auto ear = right * static_cast<float> (side);
          for (int i = 0; i <= 6; ++i) {
            dl.push ();
            dl.translate (along (ear, (.083f + .011f * i) * u::m) +
                          along (up, (-.081f + .011f * i) * u::m) -
                          along (k.head_forward, .025f * u::m));
            dl.sphere ((.031f - .0044f * i) * u::m, 10, 7);
            dl.pop ();
          }
        }
      }
      dl.color (1.f, .69f, .12f);
    }
    dl.translate (tip);
    dl.sphere ((elf ? .034f : .055f) * u::m, 14, 10);
    dl.plain ();
    dl.pop ();
  }

  displacement_t Cloth::hem () const {
    return m_sim ? m_sim->ties[1].offset : displacement_t {};
  }

  displacement_t Cloth::cuff (int side) const {
    return m_sim ? m_sim->ties.at (side + 2).offset : displacement_t {};
  }

  position_t Cloth::point (int row, int column) const {
    if (!m_sim || !m_sim->panel)
      return {};
    return m_sim->pose.root +
           quantity_cast<isq::position_vector> (
             m_sim->panel->points.at (row * columns + column).x);
  }

  Cloth::Surface Cloth::surface () const {
    if (!m_sim || !m_sim->panel)
      return {};
    auto& p = *m_sim->panel;
    if (!p.shell)
      p.shell.emplace (p, -m_sim->pose.forward);
    return { m_sim->pose.root, p.shell->point, cloth_sim::cut.corners };
  }

  void Cloth::draw (render::DrawList& dl,
                    DisplayColor color,
                    const render::Texture* atlas,
                    const AvatarSkeleton* wearer) const {
    using namespace cloth_sim;
    const auto skin = surface ();
    if (skin.corners.empty ())
      return;
    const auto& panel = *m_sim->panel;
    const auto& normals = panel.shell->normal;
    const auto wet = m_sim->wet.numerical_value_in (one);
    const auto lining =
      mix_display (color, { .10f, .13f, .16f }, .54f * blend_weight[one]);
    const auto trim =
      mix_display (color, { .97f, .72f, .34f }, .60f * blend_weight[one]);
    const DisplayColor dye[] = { color, lining, trim, trim };

    using D = render::SurfaceDetail;
    static const Chart charts[] { Chart (false), Chart (true) };
    const auto& chart = charts[m_sim->backpack].yarn;
    const auto canvas = render::surface_period (D::Canvas);
    const auto twill = render::surface_period (D::Twill);
    std::optional<figure::SurfaceWater> film;
    if (atlas && wearer)
      film.emplace (*wearer);

    dl.lit (true);
    dl.worn (-1.f);
    dl.occlusion (1.f * proportion[one]);
    dl.set_texture (atlas);
    dl.begin (render::Prim::Triangles);
    for (int q = 0; q < Cut::quads; ++q) {
      const auto* indices = cut.corners.data () + q * 6;
      const auto paint = cut.dyes[q];
      const bool seam = paint == Cut::binding;
      const bool outside = paint == Cut::outer;
      const auto grain = outside ? D::Canvas : D::Twill;
      const auto period = outside ? canvas : twill;
      const auto rough = outside ? .78f : .71f;
      const auto sheen = outside ? .24f : .17f;
      dl.material ({},
                   rough * (1.f - .39f * wet) * proportion[one],
                   (.018f + .13f * wet) * proportion[one],
                   sheen * (1.f - .60f * wet) * proportion[one],
                   .21f * proportion[one]);
      if (atlas)
        dl.surface_detail (grain);

      direction_t edge {};
      if (seam) {
        const auto a = indices[0], b = indices[5];
        edge = unit (
          cross (skin.offsets[b] - skin.offsets[a], normals[a] + normals[b]),
          normals[a]);
      }
      for (int j = 0; j < 6; ++j) {
        const auto i = indices[j];
        const auto vertex = i % face_points;
        auto map = chart[vertex];
        // Unwrap the binding itself, across the thickness of the hem.
        if (seam && i >= face_points) {
          if (indices[0] / width == indices[5] / width)
            map.v += thickness (vertex);
          else
            map.u += thickness (vertex);
        }
        const auto drop = std::min (1.f, scalar_value (map.v / (1.14f * u::m)));
        const auto depth = (.87f + .11f * drop) * (1.f - .27f * wet);
        const auto n = seam              ? edge
                       : i < face_points ? normals[vertex]
                                         : -normals[vertex];
        dl.color (scale_display (dye[paint], depth * scale_factor[one]));
        dl.normal (n);
        if (atlas) {
          dl.uv (scalar_value (map.u / period), scalar_value (map.v / period));
          // The lit byte stores the water film on a mapped material.
          if (film)
            dl.worn (film->on (grain, n).numerical_value_in (one));
        }
        dl.vertex (skin.root +
                   quantity_cast<isq::position_vector> (skin.offsets[i]));
      }
    }
    dl.end ();
    dl.set_texture (nullptr);
    dl.worn (-1.f);
    dl.uv (0, 0);
    dl.plain ();
  }
}
