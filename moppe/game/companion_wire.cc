#include <moppe/game/companion.hh>
#include <moppe/game/companion_codec.hh>
#include <moppe/shared/gardening.hh>
#include <moppe/shared/sand_digger.hh>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <type_traits>
#include <vector>

namespace moppe::game {
  namespace {
    namespace wire_impl {
      using wire::FixedScale;

      // "MOPC", then the version of everything after it.
      constexpr std::uint32_t wire_magic = 0x43504f4dU;
      constexpr std::uint8_t wire_version = 43;
      constexpr std::uint8_t pitch_version = 44;
      constexpr std::uint8_t run_version = 45;
      constexpr std::uint8_t echo_version = 46;
      constexpr std::uint8_t sand_version = 49;
      constexpr std::uint8_t garden_version = 50;
      constexpr std::uint8_t cable_tail = 0x80, country_tail = 0x40;
      // All current base versions are in 32..63. Clear their high bit
      // for invitations, leaving ordinary snapshots byte-for-byte intact.
      constexpr std::uint8_t no_invite = 0x20;
      constexpr auto base_version (std::uint8_t version) {
        return (version & ~(cable_tail | country_tail)) | no_invite;
      }
      constexpr bool supported (std::uint8_t version) {
        const auto base = base_version (version);
        return base == wire_version || base == pitch_version ||
               base == run_version || base == echo_version ||
               base == sand_version || base == garden_version;
      }

      constexpr std::uint32_t has_glider = 1u << 0;
      constexpr std::uint32_t has_walker = 1u << 1;
      constexpr std::uint32_t is_hung = 1u << 2;
      constexpr std::uint32_t has_hearth = 1u << 3;
      constexpr std::uint32_t glider_carries_bike = 1u << 4;
      constexpr std::uint32_t walker_grounded = 1u << 5;
      constexpr std::uint32_t has_pan = 1u << 6;
      constexpr std::uint32_t walker_swimming = 1u << 7;
      constexpr std::uint32_t walker_has_rope = 1u << 8;
      constexpr std::uint32_t walker_has_rod = 1u << 9;
      constexpr std::uint32_t has_helm_rod = 1u << 10;
      constexpr std::uint32_t has_sling = 1u << 11;
      constexpr std::uint32_t sling_is_taut = 1u << 12;
      constexpr std::uint32_t pan_has_fish_flag = 1u << 13;
      constexpr std::uint32_t has_ride_target = 1u << 14;
      constexpr std::uint32_t has_pogo = 1u << 15;
      constexpr std::uint32_t has_parachute = 1u << 16;
      constexpr std::uint32_t parachute_flaring = 1u << 17;
      constexpr std::uint32_t jeep_stowed = 1u << 18;
      constexpr std::uint32_t walker_has_hose = 1u << 19;
      constexpr std::uint32_t walker_has_canteen = 1u << 20;
      constexpr std::uint32_t pogo_has_hose = 1u << 21;
      constexpr std::uint32_t hose_is_spraying = 1u << 22;
      constexpr std::uint32_t has_heli_bucket = 1u << 23;
      constexpr std::uint32_t has_customization = 1u << 24;
      constexpr std::uint32_t has_felled = 1u << 25;
      constexpr std::uint32_t has_wildfires = 1u << 26;
      constexpr std::uint32_t walker_holding_phone = 1u << 27;
      constexpr std::uint32_t has_chat = 1u << 28;
      constexpr std::uint32_t walker_on_runners = 1u << 29;
      constexpr std::uint32_t walker_stop_left = 1u << 30;
      constexpr std::uint32_t has_activity = 1u << 31;

      // The activity byte is absent at rest. Its upper nibble is
      // the slowly varying shoulder and stance tension.
      constexpr std::uint8_t picking = 1u << 0;
      constexpr std::uint8_t eating = 1u << 1;
      constexpr std::uint8_t resting = 1u << 2;
      constexpr std::uint8_t skiing = 1u << 3;

      std::uint8_t activities (const CompanionSnapshot& s) {
        if (!s.walker)
          return 0;
        const auto effort = s.walker->tension.numerical_value_in (one);
        const auto brace =
          std::isfinite (effort)
            ? int (std::lround (15.f * std::clamp (effort, 0.f, 1.f)))
            : 0;
        return (brace << 4) |
               (s.walker->pick_age < WalkerPose::pick_time ? picking : 0) |
               (s.walker->bite > proportion_t {} ? eating : 0) |
               (s.place_rest.kind != PlaceRest::Kind::none ? resting : 0) |
               (s.walker->runners.skiing () ? skiing : 0);
      }

      constexpr FixedScale q_scale (scale_factor_t enc, scale_factor_t dec) {
        return { enc, dec };
      }
      constexpr FixedScale car_drop_q =
        q_scale (10000.0f * scale_factor[one], 1e-4f * scale_factor[one]);
      constexpr FixedScale car_vel_q =
        q_scale (100.0f * scale_factor[one], 1e-2f * scale_factor[one]);
      constexpr FixedScale tree_len_q =
        q_scale (10.0f * scale_factor[one], 0.1f * scale_factor[one]);
      constexpr FixedScale tree_rad_q =
        q_scale (500.0f * scale_factor[one], 0.002f * scale_factor[one]);
      constexpr FixedScale bucket_hang_q =
        q_scale (100.0f * scale_factor[one], 0.01f * scale_factor[one]);
      constexpr FixedScale stump_rad_q =
        q_scale (1000.0f * scale_factor[one], 0.001f * scale_factor[one]);
      constexpr FixedScale wf_height_q =
        q_scale (5.0f * scale_factor[one], 0.2f * scale_factor[one]);
      constexpr scale_factor_t equip_angle_scale = 4000.0f * scale_factor[one];
      constexpr proportion_t unit_lo = 0.0f * proportion[one];
      constexpr proportion_t unit_hi = 1.0f * proportion[one];

      direction_t forward_z () {
        return unit_direction (Vec3 (0, 0, 1));
      }

      direction_t up_y () {
        return unit_direction (Vec3 (0, 1, 0));
      }

      // What the player is doing, one byte on the wire.
      constexpr Doing doing_bytes[] = {
#define MOPPE_MACHINE(name, ...)                                               \
  Doing::driving (Machine::name), Doing::riding_along (Machine::name),
#include <moppe/shared/machines.inc>
#undef MOPPE_MACHINE
        Doing::on_foot (),      Doing::gliding (),       Doing::on_the_bus (),
        Doing::pogoing (),      Doing::parachuting (),   Doing::on_the_train (),
        Doing::on_the_ferry (), Doing::on_market_run (),
      };

      std::uint8_t doing_byte (Doing doing) {
        for (std::size_t i = 0; i < std::size (doing_bytes); ++i)
          if (doing_bytes[i] == doing)
            return static_cast<std::uint8_t> (i);
        return 0;
      }

      std::optional<Doing> doing_of (std::uint8_t byte) {
        if (byte >= std::size (doing_bytes))
          return std::nullopt;
        return doing_bytes[byte];
      }

      std::uint32_t pack_flags (const CompanionSnapshot& s) {
        const auto bit = [] (bool on, std::uint32_t flag) {
          return on ? flag : 0u;
        };
        const bool spraying =
          (s.walker && s.walker->hose && s.walker->hose->spraying) ||
          (s.pogo && s.pogo->hose && s.pogo->hose->spraying);
        return bit (s.glider.has_value (), has_glider) |
               bit (activities (s) != 0, has_activity) |
               bit (s.glider && s.glider->bike_attached, glider_carries_bike) |
               bit (s.pogo.has_value (), has_pogo) |
               bit (s.parachute.has_value (), has_parachute) |
               bit (s.parachute && s.parachute->flare, parachute_flaring) |
               bit (s.walker.has_value (), has_walker) |
               bit (s.walker && s.walker->grounded, walker_grounded) |
               bit (s.walker && s.walker->swimming, walker_swimming) |
               bit (s.walker && s.walker->runners.equipped (),
                    walker_on_runners) |
               bit (s.walker &&
                      (s.walker->runners.equipped ()
                         ? s.walker->runners.stop_left
                         : s.walker->waving[0] || s.walker->waving[1] ||
                             s.walker->sitting > unit_lo ||
                             s.walker->flashlight),
                    walker_stop_left) |
               bit (s.walker && s.walker->rope_end, walker_has_rope) |
               bit (s.walker && s.walker->rod, walker_has_rod) |
               bit (s.helm_rod.has_value (), has_helm_rod) |
               bit (s.hung, is_hung) | bit (s.hearth_laid, has_hearth) |
               bit (s.pan_on, has_pan) |
               bit (s.pan_on && s.pan_has_fish, pan_has_fish_flag) |
               bit (s.sling_hooked, has_sling) |
               bit (s.sling_hooked && s.sling_taut, sling_is_taut) |
               bit (s.ride_target != 0, has_ride_target) |
               bit (s.jeep_in_pickup, jeep_stowed) |
               bit (s.walker && s.walker->hose, walker_has_hose) |
               bit (s.walker && s.walker->canteen, walker_has_canteen) |
               bit (s.pogo && s.pogo->hose, pogo_has_hose) |
               bit (spraying, hose_is_spraying) |
               bit (s.heli_bucket.has_value (), has_heli_bucket) |
               bit (s.customization.has_value (), has_customization) |
               bit (s.felled_count > 0 || !s.felled.empty (), has_felled) |
               bit (!s.wildfires.empty (), has_wildfires) |
               bit (s.walker && s.walker->holding_phone, walker_holding_phone) |
               bit (s.chat_seq != 0 && !s.chat_text.empty (), has_chat);
      }

      // ---- Symmetric declarative wire schemas ----

      constexpr auto visit_world_info = [] (auto& io, auto& info) {
        io.fields (info.seed,
                   info.resolution,
                   info.extent_hm,
                   info.land_version,
                   info.cache_version,
                   info.profile,
                   info.backend);
      };

      constexpr auto visit_fish = [] (auto& io, auto& fish) {
        io.enum_byte (fish.kind, fish_kind_count);
        io.clamped (fish.length, 0.05f * u::m, 2.0f * u::m);
        io.field (fish.seed);
      };

      constexpr auto visit_rod = [] (auto& io, auto& rod) {
        io.field (rod.raise);
        io.clamped (rod.bend, unit_lo, unit_hi);
        io.field (rod.water);
        io.clamped (rod.out, unit_lo, unit_hi);
        io.clamped (rod.arc, -2.0f * u::m, 8.0f * u::m);
        io.clamped (rod.tight, unit_lo, unit_hi);
        io.field (rod.fish_on);
        if (rod.fish_on) {
          visit_fish (io, rod.fish);
          io.field (rod.wriggle);
        }
      };

      constexpr auto visit_carried_tree = [] (auto& io, auto& tree) {
        io.template fixed<std::uint8_t> (tree.length, tree_len_q);
        io.template fixed<std::uint8_t> (tree.radius, tree_rad_q);
        io.field (tree.species);
      };

      constexpr auto visit_canteen = [] (auto& io, auto& c) {
        std::uint8_t bits = 0;
        if constexpr (io.is_writer)
          bits = static_cast<std::uint8_t> (
            (static_cast<std::uint8_t> (c.mode) & 0x0Fu) |
            (c.filtered ? 0x10u : 0u));
        io.field (bits);
        if constexpr (io.is_reader) {
          const std::uint8_t mode_raw = bits & 0x0Fu;
          if (mode_raw >
              static_cast<std::uint8_t> (CanteenPose::Mode::drinking)) {
            io.spoil ();
            return;
          }
          c.mode = static_cast<CanteenPose::Mode> (mode_raw);
          c.filtered = (bits & 0x10u) != 0;
        }
        io.unit_u8 (c.progress);
      };

      constexpr auto visit_heli_bucket = [] (auto& io, auto& hb) {
        io.bit_flags (hb.dumping, hb.scooping);
        io.unit_u8 (hb.fill);
        io.field (hb.bucket_position);
        io.template fixed<std::uint16_t> (hb.hang, bucket_hang_q);
      };

      constexpr auto visit_felled_tree = [] (auto& io, auto& ft) {
        io.fields (ft.tree_index, ft.stump.root);
        io.template fixed<std::uint16_t> (ft.stump.radius, stump_rad_q);
        io.field (ft.stump.species);
      };

      constexpr auto visit_wildfire_tree = [] (auto& io, auto& wf) {
        io.field (wf.root);
        io.template fixed<std::uint8_t> (wf.height, wf_height_q);
        io.unit_u8 (wf.intensity);
        io.unit_u8 (wf.fuel);
        io.unit_u8 (wf.wetness);
        io.unit_u8 (wf.char_mark);
        io.bit_flags (wf.extinguished);
      };

      constexpr auto visit_vehicle_paint =
        [] (auto& io, auto& vp, std::size_t max_paint) {
          io.clamped_byte (vp.paint, max_paint);
          std::uint8_t fr = 0;
          if constexpr (io.is_writer)
            fr = static_cast<std::uint8_t> (
              (static_cast<std::uint8_t> (vp.finish) << 4) |
              (static_cast<std::uint8_t> (vp.rims) & 0x0Fu));
          io.field (fr);
          if constexpr (io.is_reader) {
            const std::uint8_t fin = (fr >> 4) & 0x0Fu;
            const std::uint8_t rim = fr & 0x0Fu;
            if (fin >= paint_finish_count || rim >= rim_style_count) {
              io.spoil ();
              return;
            }
            vp.finish = static_cast<PaintFinish> (fin);
            vp.rims = static_cast<RimStyle> (rim);
            vp.revision = 1;
          }
        };

      constexpr auto visit_customization = [] (auto& io, auto& custom) {
        // Two swatches per byte. The fourth holds four style choices
        // in two bits each, leaving room even on a full fleet chunk.
        auto& a = custom.avatar;
        const auto swatches =
          [&] (auto& low, auto& high, auto l, auto h, bool character = false) {
            std::uint8_t pair = 0;
            if constexpr (io.is_writer) {
              pair = (low % l.size ()) | ((high % h.size ()) << 4);
              if (character) {
                const auto kind = static_cast<unsigned> (a.kind);
                pair |= ((kind & 1) << 7) | ((kind & 2) << 2);
              }
            }
            io.field (pair);
            if constexpr (io.is_reader) {
              if (character) {
                a.kind =
                  static_cast<AvatarKind> ((pair >> 7) | ((pair & 8) >> 2));
                pair &= 0x77;
              }
              low = pair & 15;
              high = pair >> 4;
              if (low >= l.size () || high >= h.size ())
                io.spoil ();
            }
          };
        namespace colours = customization_palettes;
        // The small skin and hair palettes leave two bits for the scarf.
        static_assert (static_cast<unsigned> (Neckerchief::Count) <= 4);
        std::uint8_t face = 0;
        if constexpr (io.is_writer)
          face = (a.skin % colours::skins ().size ()) |
                 ((a.hair % colours::hairs ().size ()) << 3) |
                 (static_cast<unsigned> (a.neckerchief) << 6);
        io.field (face);
        if constexpr (io.is_reader) {
          a.skin = face & 7;
          a.hair = (face >> 3) & 7;
          a.neckerchief = static_cast<Neckerchief> (face >> 6);
          if (a.skin >= colours::skins ().size () ||
              a.hair >= colours::hairs ().size () ||
              a.neckerchief >= Neckerchief::Count)
            io.spoil ();
        }
        swatches (a.cap, a.jacket, colours::caps (), colours::jackets ());
        // Trousers and pack each leave one bit for the character.
        // Keep the original gardener flag in bit seven.
        static_assert (static_cast<unsigned> (AvatarKind::Count) <= 4);
        swatches (
          a.trousers, a.pack, colours::trousers (), colours::packs (), true);
        static_assert (static_cast<unsigned> (Physique::Count) <= 4 &&
                       static_cast<unsigned> (HairStyle::Count) <= 8 &&
                       static_cast<unsigned> (Cloak::Count) <= 4 &&
                       static_cast<unsigned> (FacialHair::Count) <= 4 &&
                       static_cast<unsigned> (Eyewear::Count) <= 4);
        std::uint8_t shape = 0;
        if constexpr (io.is_writer)
          shape = static_cast<unsigned> (a.physique) |
                  ((static_cast<unsigned> (a.hairstyle) & 3) << 2) |
                  (static_cast<unsigned> (a.facial_hair) << 4) |
                  (static_cast<unsigned> (a.eyewear) << 6);
        io.field (shape);
        if constexpr (io.is_reader) {
          a.physique = static_cast<Physique> (shape & 3);
          a.hairstyle = static_cast<HairStyle> ((shape >> 2) & 3);
          a.facial_hair = static_cast<FacialHair> ((shape >> 4) & 3);
          a.eyewear = static_cast<Eyewear> (shape >> 6);
          if (a.physique >= Physique::Count ||
              a.hairstyle >= HairStyle::Count ||
              a.facial_hair >= FacialHair::Count ||
              a.eyewear >= Eyewear::Count) {
            io.spoil ();
            return;
          }
        }
        const std::size_t max_paint =
          customization_palettes::vehicle_paints ().size ();
        // A fleet has fewer than 32 machines. The remaining three bits
        // carry the long hairstyle and cloak. Ordinary packets stay
        // byte-for-byte identical and a full fleet still fits.
        // Reserve count 31 for a size extension. Normal players still
        // send the original five bytes, even with a full paint list.
        static_assert (machine_count < 31);
        static_assert (static_cast<unsigned> (AvatarSize::Count) <= 8);
        if constexpr (io.is_writer) {
          std::uint8_t count = 0;
          for (int i = 0; i < machine_count; ++i)
            if (custom.vehicle.paints[i].has_visual_override ())
              ++count;
          count |= (static_cast<unsigned> (a.hairstyle) >> 2) << 5;
          count |= static_cast<unsigned> (a.cloak) << 6;
          if (a.size != AvatarSize::Normal) {
            io.field (static_cast<std::uint8_t> (count | 31));
            count = (count & 31) | (static_cast<unsigned> (a.size) << 5);
          }
          io.field (count);
          for (int i = 0; i < machine_count; ++i) {
            const VehiclePaint& vp = custom.vehicle.paints[i];
            if (!vp.has_visual_override ())
              continue;
            io.field (static_cast<std::uint8_t> (i));
            visit_vehicle_paint (io, vp, max_paint);
          }
        } else {
          std::uint8_t count = 0;
          io.field (count);
          a.cloak = static_cast<Cloak> (count >> 6);
          a.hairstyle = static_cast<HairStyle> (
            static_cast<unsigned> (a.hairstyle) | ((count >> 5 & 1) << 2));
          count &= 31;
          if (count == 31) {
            io.field (count);
            a.size = static_cast<AvatarSize> (count >> 5);
            count &= 31;
          }
          if (!io.good () || count > machine_count ||
              a.size >= AvatarSize::Count || a.hairstyle >= HairStyle::Count ||
              a.cloak >= Cloak::Count) {
            io.spoil ();
            return;
          }
          for (std::uint8_t i = 0; i < count; ++i) {
            std::uint8_t m = 0;
            io.field (m);
            if (!io.good () || m >= machine_count) {
              io.spoil ();
              return;
            }
            visit_vehicle_paint (io, custom.vehicle.paints[m], max_paint);
            if (!io.good ())
              return;
          }
        }
      };

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, VehiclePose>
      void visit_pose (Io& io, Machine machine, Pose& bike) {
        io.field (bike.position);
        io.direction (bike.render_orientation, forward_z ());
        io.direction (bike.render_normal, up_y ());
        if (machine_kind (machine).pedalled) {
          io.clamped (bike.rear_wheel_drop, -0.2f * u::m, 0.2f * u::m);
          io.clamped (bike.front_wheel_drop, -0.2f * u::m, 0.2f * u::m);
          io.fields (bike.wheel_spin, bike.fork, bike.crank);
          return;
        }
        io.fields (bike.rear_wheel_drop,
                   bike.front_wheel_drop,
                   bike.wheel_spin,
                   bike.fork,
                   bike.lean,
                   bike.thrust,
                   bike.boost_level,
                   bike.boost_drive,
                   bike.rider_lean);
      }

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, CarPose>
      void visit_pose (Io& io, Machine, Pose& car) {
        io.field (car.position);
        io.dir_i16 (car.forward, forward_z ());
        io.dir_i16 (car.up, up_y ());
        io.fixed_array (car.wheel_drop, [] (auto& sub, auto& drop) {
          sub.template fixed<std::int16_t> (
            drop, car_drop_q, -0.5f * u::m, 0.5f * u::m);
        });
        io.template fixed<std::int16_t> (car.steer, car_drop_q);
        io.wrapped_angle_i16 (car.wheel_spin);
        io.vel_i16 (car.velocity, car_vel_q);
      }

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, HelicopterPose>
      void visit_pose (Io& io, Machine, Pose& heli) {
        io.field (heli.position);
        io.direction (heli.forward, forward_z ());
        io.direction (heli.up, up_y ());
        io.fields (heli.rotor, heli.tail);
      }

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, TractorPose>
      void visit_pose (Io& io, Machine, Pose& tr) {
        const auto drop_fn = [] (auto& sub, auto& d) {
          sub.clamped (d, -0.5f * u::m, 0.5f * u::m);
        };
        io.field (tr.position);
        io.direction (tr.forward, forward_z ());
        io.direction (tr.up, up_y ());
        io.fixed_array (tr.wheel_drop, drop_fn);
        io.fields (tr.steer, tr.front_spin, tr.rear_spin, tr.trailer_position);
        io.direction (tr.trailer_forward, forward_z ());
        io.direction (tr.trailer_up, up_y ());
        io.fixed_array (tr.trailer_wheel_drop, drop_fn);
        io.field (tr.trailer_spin);
      }

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, BoatPose>
      void visit_pose (Io& io, Machine, Pose& boat) {
        io.field (boat.position);
        io.direction (boat.forward, forward_z ());
        io.direction (boat.up, up_y ());
        io.fields (
          boat.swing, boat.tilt, boat.propeller, boat.rpm, boat.velocity);
      }

      template <class Io, class Pose>
        requires std::same_as<std::remove_cvref_t<Pose>, JetSkiPose>
      void visit_pose (Io& io, Machine, Pose& ski) {
        io.field (ski.position);
        io.direction (ski.forward, forward_z ());
        io.direction (ski.up, up_y ());
        io.fields (ski.steer, ski.lean, ski.rpm, ski.velocity);
      }

      void visit_fleet_equip (auto& io, auto& equip, std::uint32_t mask) {
        if (mask & (1u << static_cast<unsigned> (Machine::fire_truck))) {
          auto& ft = equip.fire_truck;
          io.fixed_i16_div (ft.cannon_yaw, equip_angle_scale);
          io.fixed_i16_div (ft.cannon_pitch, equip_angle_scale);
          io.bit_flags (ft.spraying, ft.lights_on);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::harvester))) {
          auto& hv = equip.harvester;
          io.fixed_i16_div (hv.crane_yaw, equip_angle_scale);
          io.fixed_i16_div (hv.boom_pitch, equip_angle_scale);
          io.fixed_i16_div (hv.stick_pitch, equip_angle_scale);
          io.fixed_i16_div (hv.head_spin, equip_angle_scale);
          std::uint8_t bits = 0;
          std::size_t bunk_n = 0;
          if constexpr (io.is_writer) {
            bunk_n =
              std::min (hv.bunk_logs.size (), HarvesterEquip::max_bunk_logs);
            bits = static_cast<std::uint8_t> (
              (hv.cutting ? 1u : 0u) | (hv.lights_on ? 2u : 0u) |
              (hv.held_tree ? 4u : 0u) | ((bunk_n & 0x0Fu) << 4));
          }
          io.field (bits);
          if constexpr (io.is_reader) {
            hv.cutting = (bits & 1u) != 0;
            hv.lights_on = (bits & 2u) != 0;
            bunk_n = (bits >> 4) & 0x0Fu;
            io.check (bunk_n <= HarvesterEquip::max_bunk_logs);
            if (!io.good ())
              return;
          }
          io.optional_if ((bits & 4u) != 0, hv.held_tree, visit_carried_tree);
          io.bounded_items (hv.bunk_logs,
                            bunk_n,
                            HarvesterEquip::max_bunk_logs,
                            visit_carried_tree);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::rally_car))) {
          auto& rc = equip.rally_car;
          io.bit_flags (rc.lights_on, rc.turbo);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::garbage_truck))) {
          auto& gt = equip.garbage_truck;
          io.bit_flags (gt.lights_on, gt.compacting);
          io.clamped (gt.compactor_phase, unit_lo, unit_hi);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::timber_truck))) {
          auto& tt = equip.timber_truck;
          io.bit_flags (tt.lights_on, tt.crane_active);
          io.fixed_i16_div (tt.crane_yaw, equip_angle_scale);
          io.fixed_i16_div (tt.boom_pitch, equip_angle_scale);
          std::uint8_t logs = 0;
          if constexpr (io.is_writer)
            logs = static_cast<std::uint8_t> (
              std::min (tt.log_count, TimberTruckEquip::max_logs));
          io.field (logs);
          if constexpr (io.is_reader) {
            io.check (logs <= TimberTruckEquip::max_logs);
            if (!io.good ())
              return;
            tt.log_count = logs;
          }
        }
        if (mask & (1u << static_cast<unsigned> (Machine::plane))) {
          auto& pl = equip.plane;
          io.bit_flags (pl.lights_on, pl.smoke_on);
          io.field (pl.prop_angle);
          io.clamped (pl.prop_blur, unit_lo, unit_hi);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::monster_truck))) {
          auto& mt = equip.monster_truck;
          io.bit_flags (mt.lights_on, mt.nitro);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::ice_cream_truck))) {
          auto& ic = equip.ice_cream_truck;
          io.bit_flags (ic.lights_on, ic.party_on);
          io.field (ic.cone_spin);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::nasa_shuttle))) {
          auto& ns = equip.nasa_shuttle;
          io.bit_flags (ns.bay_doors_open, ns.main_burn, ns.lights_on);
          io.clamped (ns.bay_doors, unit_lo, unit_hi);
          io.clamped (ns.gear_down, unit_lo, unit_hi);
          io.clamped (ns.throttle, unit_lo, unit_hi);
          io.clamped (ns.speedbrake, unit_lo, unit_hi);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::police_car))) {
          auto& pc = equip.police_car;
          io.bit_flags (pc.lights_on, pc.beacons);
        }
        if (mask & (1u << static_cast<unsigned> (Machine::school_bus)))
          io.bit_flags (equip.school_bus_lights,
                        equip.water_cargo.boat,
                        equip.water_cargo.ski);
        if (mask & (1u << static_cast<unsigned> (Machine::crane_truck))) {
          auto& crane = equip.crane_truck;
          bool loaded = crane.load.has_value ();
          io.bit_flags (crane.lights_on, crane.rigged, loaded);
          io.clamped (crane.raised, unit_lo, unit_hi);
          io.clamped (crane.reach, unit_lo, unit_hi);
          io.wrapped_angle_i16 (crane.slew);
          io.clamped (
            crane.line, CraneTruckEquip::stowed_line, CraneTruckEquip::rope);
          io.optional_if (loaded, crane.load, [] (auto& sub, auto& load) {
            sub.enum_byte (load, machine_count);
          });
        }
      }

      void visit_glider (auto& io, auto& g, bool bike_attached) {
        io.field (g.position);
        io.direction (g.heading, forward_z ());
        io.field (g.bank);
        if constexpr (io.is_reader)
          g.bike_attached = bike_attached;
      }

      void visit_pogo (auto& io, auto& p, bool has_hose, bool spraying) {
        io.field (p.position);
        io.direction (p.heading, forward_z ());
        io.clamped (p.compression, unit_lo, unit_hi);
        io.clamped (p.charge, unit_lo, unit_hi);
        io.fields (p.pitch, p.roll, p.look_pitch);
        io.optional_if (has_hose, p.hose, [&] (auto& sub, auto& hose) {
          sub.dir_i16 (hose.aim, p.heading);
          if constexpr (sub.is_reader)
            hose.spraying = spraying;
        });
      }

      void visit_parachute (auto& io, auto& c, bool flaring) {
        io.field (c.position);
        io.direction (c.heading, forward_z ());
        io.clamped (c.opening, unit_lo, unit_hi);
        io.fields (c.sway_roll, c.sway_pitch);
        io.clamped (
          c.turn, -1.0f * control_signal[one], 1.0f * control_signal[one]);
        if constexpr (io.is_reader)
          c.flare = flaring;
      }

      void visit_walker (auto& io, auto& w, std::uint32_t flags) {
        io.field (w.position);
        io.direction (w.heading, forward_z ());
        io.field (w.velocity);
        io.direction (w.ground_normal, up_y ());
        io.fields (w.stride_phase,
                   w.stride_speed,
                   w.airborne,
                   w.vertical_speed,
                   w.landing_dip,
                   w.look_pitch,
                   w.look_aside,
                   w.turn_speed);
        // A 5 mrad step moves the longest loose end by half a millimetre.
        constexpr auto angle_q =
          q_scale (200.f * scale_factor[one], .005f * scale_factor[one]);
        io.template fixed<std::int8_t> (w.cloth_pitch, angle_q);
        io.template fixed<std::int8_t> (w.cloth_sway, angle_q);
        // The idle pack tug never runs on skis or skates. Share its
        // byte with two 4-bit animation weights on runners.
        if (flags & walker_on_runners) {
          std::uint8_t action = 0;
          if constexpr (io.is_writer) {
            const auto nibble = [] (proportion_t p) {
              const auto value = p.numerical_value_in (one);
              if (!std::isfinite (value))
                return 0;
              return int (std::lround (15.f * std::clamp (value, 0.f, 1.f)));
            };
            action = static_cast<std::uint8_t> (
              nibble (w.runners.push) | (nibble (w.runners.brake) << 4));
          }
          io.field (action);
          if constexpr (io.is_reader) {
            w.runners = { Walker::Runners::skates,
                          ((action & 15) / 15.f) * proportion[one],
                          ((action >> 4) / 15.f) * proportion[one],
                          (flags & walker_stop_left) != 0 };
            w.adjusting_pack = {};
          }
        } else if (flags & walker_stop_left) {
          // Off runners the stop side is unused. Signal a gesture in
          // place of the idle strap tug without changing packet length.
          std::uint8_t gesture = 0;
          if constexpr (io.is_writer) {
            const auto sit = std::clamp (w.sitting, unit_lo, unit_hi);
            gesture =
              (w.waving[0] ? 1 : 0) | (w.waving[1] ? 2 : 0) |
              (w.flashlight ? 4 : 0) |
              (int (std::lround (31 * sit.numerical_value_in (one))) << 3);
          }
          io.field (gesture);
          if constexpr (io.is_reader) {
            w.waving = { bool (gesture & 1), bool (gesture & 2) };
            w.flashlight = gesture & 4;
            w.sitting = ((gesture >> 3) / 31.f) * proportion[one];
          }
        } else
          io.unit_u8 (w.adjusting_pack);
        if constexpr (io.is_reader) {
          w.grounded = (flags & walker_grounded) != 0;
          w.swimming = (flags & walker_swimming) != 0;
          w.holding_phone = (flags & walker_holding_phone) != 0;
        }
        std::uint8_t point_mask = 0;
        if constexpr (io.is_writer) {
          if (w.carry.load != Load::none)
            point_mask |= 16;
          else if (w.carry.carried_by)
            point_mask |= 32;
          for (int i = 0; i < 2; ++i) {
            if (w.point_hand[i] > unit_lo) {
              point_mask |= static_cast<std::uint8_t> (1u << i);
              if (w.point_dir[i])
                point_mask |= static_cast<std::uint8_t> (4u << i);
            }
          }
        }
        io.field (point_mask);
        if constexpr (io.is_reader)
          io.check (point_mask < 48);
        if (point_mask & 16) {
          io.enum_byte (w.carry.load, int (Load::companion) + 1);
          if (w.carry.load == Load::companion)
            io.field (w.carry.peer);
          auto x = x_of (w.carry.centre), y = y_of (w.carry.centre),
               z = z_of (w.carry.centre);
          for (auto* lane : { &x, &y, &z })
            io.fixed_i16_div (*lane, 1000.f * scale_factor[one]);
          if constexpr (io.is_reader) {
            w.carry.centre = displacement (x, y, z);
            // A giant's grip is over 12 m from the feet. Size travels
            // only on wardrobe updates, not on every motion packet.
            io.check (w.carry.centre.magnitude () <= 40.f * u::m);
          }
        } else if (point_mask & 32)
          io.field (w.carry.carried_by);
        for (int i = 0; i < 2; ++i) {
          if (point_mask & (1u << i)) {
            io.unit_u8 (w.point_hand[i]);
            io.optional_if (
              (point_mask & (4u << i)) != 0,
              w.point_dir[i],
              [&] (auto& sub, auto& dir) { sub.dir_i16 (dir, w.heading); });
          } else if constexpr (io.is_reader) {
            w.point_hand[i] = unit_lo;
            w.point_dir[i].reset ();
          }
        }
        io.optional_if ((flags & walker_has_rope) != 0, w.rope_end);
        io.optional_if ((flags & walker_has_rod) != 0, w.rod, visit_rod);
        io.optional_if (
          (flags & walker_has_hose) != 0, w.hose, [&] (auto& sub, auto& hose) {
            sub.dir_i16 (hose.aim, w.heading);
            if constexpr (sub.is_reader)
              hose.spraying = (flags & hose_is_spraying) != 0;
          });
        io.optional_if (
          (flags & walker_has_canteen) != 0, w.canteen, visit_canteen);
      }

      void visit_hammock (auto& io, auto& s) {
        for (int end = 0; end < 2; ++end)
          io.fields (s.hammock.strap[end], s.hammock.girth[end]);
        io.clamped (s.hammock_load, unit_lo, unit_hi);
        io.fields (s.swing, s.gaze_yaw, s.gaze_pitch);
        if constexpr (io.is_reader)
          io.check (length2 (position_value (s.hammock.strap[1]) -
                             position_value (s.hammock.strap[0])) >= 0.25f);
      }

      void visit_activity (auto& io, auto& s) {
        std::uint8_t flags = 0;
        if constexpr (io.is_writer)
          flags = activities (s);
        io.field (flags);
        if (!s.walker) {
          io.spoil ();
          return;
        }
        if constexpr (io.is_reader)
          s.walker->tension = ((flags >> 4) / 15.f) * proportion[one];
        if (flags & skiing) {
          if constexpr (io.is_reader) {
            io.check (s.walker->runners.equipped ());
            s.walker->runners.kind = Walker::Runners::skis;
          }
          io.unit_u8 (s.walker->runners.tuck);
        }
        if (flags & picking)
          io.template fixed<std::uint8_t> (
            s.walker->pick_age,
            q_scale (250.f * scale_factor[one], .004f * scale_factor[one]),
            seconds_t {},
            WalkerPose::pick_time);
        if (flags & eating)
          io.unit_u8 (s.walker->bite);
        if (flags & resting) {
          io.enum_byte (s.place_rest.kind, 3);
          io.field (s.place_rest.seat);
          io.dir_i16 (s.place_rest.forward, forward_z ());
          io.unit_u8 (s.place_rest_load);
          if (!s.hung)
            io.fields (s.gaze_yaw, s.gaze_pitch);
          if constexpr (io.is_reader)
            io.check (s.place_rest.kind != PlaceRest::Kind::none);
        }
      }

      void visit_pan (auto& io, auto& s, bool has_fish) {
        io.fields (s.pan_place, s.pan_yaw);
        io.clamped (s.pan_cooked, unit_lo, 2.0f * proportion[one]);
        // Repeat the chosen time with the pan, so a dropped datagram
        // or a late arrival cannot turn the food twice.
        io.template fixed<std::uint8_t> (
          s.pan_turn,
          q_scale (40.f * scale_factor[one], .025f * scale_factor[one]),
          2.8f * u::s,
          Pan::auto_turn);
        io.fields (s.pan_count, s.pan_eggs);
        if constexpr (io.is_reader)
          io.check (s.pan_count <= Pan::room && s.pan_eggs <= Pan::room);
        io.fixed_array (s.pan_mushrooms);
        io.optional_if (has_fish, s.pan_fish, visit_fish);
      }

      constexpr auto visit_run = [] (auto& io, auto& r) {
        io.field (r.host);
        io.enum_byte (r.view, 7);
        io.fields (r.throttle, r.serial);
        io.enum_byte (r.request, RunState::sit + 1);
        io.check (abs (r.throttle) <= 1.f * control_signal[one]);
        if (!r.host)
          return;
        const auto works = [] (auto& codec, auto& w) {
          codec.fields (w.bank, w.ramp, w.raft);
          codec.bit_flags (w.lift, w.kiosk, w.queue);
          codec.check (w.bank >= 0 && w.bank <= 2 && w.ramp >= 0 &&
                       w.ramp <= 2 && w.raft >= 0 && w.raft <= 3);
        };
        works (io, r.works);
        bool undo = r.undo.has_value ();
        io.bit_flags (undo, r.open, r.manual, r.buying);
        if (undo) {
          if constexpr (io.is_reader)
            r.undo = RunState::Works {};
          works (io, *r.undo);
        }
        io.enum_byte (r.phase, 8);
        io.fields (r.seat,
                   r.rider,
                   r.z,
                   r.height,
                   r.offset,
                   r.splash,
                   r.speed,
                   r.vertical,
                   r.age,
                   r.clock,
                   r.batch,
                   r.bus,
                   r.boat,
                   r.stop,
                   r.arriving);
        io.check (
          r.rider >= 0 && r.rider <= 12 && r.z >= RunState::start &&
          r.z <= 64.f * u::m && abs (r.height) <= 64.f * u::m &&
          abs (r.offset) <= 16.f * u::m && abs (r.splash) <= 64.f * u::m &&
          abs (r.speed) <= 14.f * u::m / u::s &&
          abs (r.vertical) <= 64.f * u::m / u::s && r.age >= seconds_t {} &&
          r.age <= 1e7f * u::s && r.clock >= seconds_t {} &&
          r.clock <= 1e7f * u::s && r.batch >= 0 && r.batch < 10000000 &&
          abs (r.bus) <= 36.f * u::m && abs (r.boat) <= 30.f * u::m &&
          r.stop >= seconds_t {} && r.stop <= 13.f * u::s && r.arriving >= 0 &&
          r.arriving <= 4);
        io.bounded_vector (r.visitors, 8, [] (auto& sub, auto& g) {
          sub.fields (g.id, g.ice);
          sub.check (g.id >= 7 && g.id <= 12);
        });
        io.bounded_vector (r.receipts, max_companions, [] (auto& sub, auto& a) {
          sub.fields (a.player, a.serial);
        });
      };

      constexpr auto visit_snapshot = [] (auto& io, auto& s) {
        std::uint32_t magic = wire_magic;
        std::uint8_t version = (s.sand            ? sand_version
                                : s.run           ? run_version
                                : s.echo          ? echo_version
                                : s.pitch.partner ? pitch_version
                                : s.garden        ? garden_version
                                                  : wire_version) |
                               (s.cable.outing ? cable_tail : 0) |
                               (s.country.active ? country_tail : 0);
        if (s.invite.outing != OutingId::none)
          version ^= no_invite;
        io.fields (magic, version);
        if constexpr (io.is_reader) {
          if (!io.good () || magic != wire_magic || !supported (version)) {
            io.spoil ();
            return;
          }
        }
        io.fields (s.player, s.sequence, s.sent, s.play_time, s.world);
        if constexpr (io.is_reader)
          s.world_info.tag = s.world;
        visit_world_info (io, s.world_info);
        io.fields (s.day_hours, s.bus_clock);

        std::uint8_t mode_raw = 0;
        if constexpr (io.is_writer)
          mode_raw = doing_byte (s.mode);
        io.field (mode_raw);
        if constexpr (io.is_reader) {
          const std::optional<Doing> mode = doing_of (mode_raw);
          if (!mode) {
            io.spoil ();
            return;
          }
          s.mode = *mode;
        }
        io.fields (s.bus, s.bus_seat);
        if constexpr (io.is_reader)
          io.check (s.bus_seat < bus_passenger_seats);

        std::uint32_t flags = 0;
        std::uint32_t mask = 0;
        if constexpr (io.is_writer) {
          flags = pack_flags (s);
          mask = s.fleet_mask & all_machines_mask;
        }
        io.fields (flags, mask, s.parking_marks);
        auto& camera = s.camera;
        io.field (camera.eye);
        io.dir_i16 (camera.forward, unit_direction (Vec3 (0, 0, 1)));
        io.dir_i16 (camera.up, unit_direction (Vec3 (0, 1, 0)));
        io.template fixed<std::uint16_t> (
          camera.lens, { 100.f * scale_factor[one], .01f * scale_factor[one] });
        io.field (camera.helmet);
        if constexpr (io.is_reader)
          io.check (
            camera.lens == degrees_t {} ||
            (camera.lens >= 1.f * u::deg && camera.lens <= 175.f * u::deg));
        // The high nibble of v38's signal byte used to be zero. Older
        // readers consume only its four low bits. Reserve zero for normal
        // time and quantize the bench's 1..24x range into the other steps.
        bool q1 {}, q2 {}, q4 {}, q8 {};
        if constexpr (io.is_writer) {
          const auto pace = s.sauna_pace.numerical_value_in (one);
          const auto q =
            std::isfinite (pace)
              ? std::lround (std::clamp (pace - 1.f, 0.f, 23.f) * (15.f / 23.f))
              : 0L;
          q1 = q & 1;
          q2 = q & 2;
          q4 = q & 4;
          q8 = q & 8;
        }
        auto& v = s.signals;
        io.bit_flags (v.brake, v.reverse, v.left, v.right, q1, q2, q4, q8);
        if constexpr (io.is_reader) {
          const int q = q1 + 2 * q2 + 4 * q4 + 8 * q8;
          s.sauna_pace = (1.f + q * (23.f / 15.f)) * scale_factor[one];
          s.fleet_mask = mask;
          io.check (((mask | s.parking_marks) & ~all_machines_mask) == 0);
          if (!io.good ())
            return;
          s.jeep_in_pickup = (flags & jeep_stowed) != 0;
          s.sling_hooked = (flags & has_sling) != 0;
          s.sling_taut = s.sling_hooked && (flags & sling_is_taut) != 0;
          s.hung = (flags & is_hung) != 0;
          s.hearth_laid = (flags & has_hearth) != 0;
          s.pan_on = (flags & has_pan) != 0;
          s.pan_has_fish = s.pan_on && (flags & pan_has_fish_flag) != 0;
        }

        io.optional_if ((flags & has_ride_target) != 0, s.ride_target);
        if (flags & has_sling)
          io.enum_byte (s.sling_load, machine_count);
        for_each_machine (s.fleet, [&] (Machine m, auto& pose) {
          if (mask & (1u << static_cast<unsigned> (m)))
            visit_pose (io, m, pose);
        });
        if constexpr (io.is_reader)
          if (s.jeep_in_pickup)
            s.fleet.jeep.scale = pickup_bed_jeep_scale;
        visit_fleet_equip (io, s.equip, mask);
        if (!io.good ())
          return;

        io.optional_if (
          (flags & has_heli_bucket) != 0, s.heli_bucket, visit_heli_bucket);
        io.optional_if ((flags & has_helm_rod) != 0, s.helm_rod, visit_rod);
        io.optional_if (
          (flags & has_glider) != 0, s.glider, [flags] (auto& sub, auto& g) {
            visit_glider (sub, g, (flags & glider_carries_bike) != 0);
          });
        io.optional_if (
          (flags & has_pogo) != 0, s.pogo, [flags] (auto& sub, auto& p) {
            visit_pogo (sub,
                        p,
                        (flags & pogo_has_hose) != 0,
                        (flags & hose_is_spraying) != 0);
          });
        io.optional_if ((flags & has_parachute) != 0,
                        s.parachute,
                        [flags] (auto& sub, auto& c) {
                          visit_parachute (
                            sub, c, (flags & parachute_flaring) != 0);
                        });
        io.optional_if (
          (flags & has_walker) != 0, s.walker, [flags] (auto& sub, auto& w) {
            visit_walker (sub, w, flags);
          });
        if (flags & is_hung)
          visit_hammock (io, s);
        if (flags & has_activity)
          visit_activity (io, s);
        if (flags & has_hearth) {
          io.field (s.hearth);
          io.clamped (s.fire_burn, unit_lo, unit_hi);
        }
        io.field (s.beacons);
        if (flags & has_pan)
          visit_pan (io, s, (flags & pan_has_fish_flag) != 0);

        io.fields (s.pick_used, s.pick_count, s.picks_from);
        io.bounded_vector (s.picks, companion_pick_window);
        if (flags & has_felled) {
          io.fields (s.felled_count, s.felled_from);
          io.bounded_vector (
            s.felled, companion_felled_window, visit_felled_tree);
        }
        io.optional_if ((flags & has_customization) != 0,
                        s.customization,
                        visit_customization);
        if (flags & has_wildfires)
          io.bounded_vector (
            s.wildfires, companion_wildfire_window, visit_wildfire_tree);
        if (flags & has_chat) {
          io.field (s.chat_seq);
          if constexpr (io.is_writer) {
            const std::size_t n =
              std::min (s.chat_text.size (), companion_chat_limit);
            const auto len = static_cast<std::uint8_t> (n);
            io.field (len);
            for (std::size_t i = 0; i < n; ++i) {
              const auto byte = static_cast<std::uint8_t> (s.chat_text[i]);
              io.field (byte);
            }
          } else {
            std::uint8_t len = 0;
            io.field (len);
            if (!io.good () || len == 0 || len > companion_chat_limit) {
              io.spoil ();
              return;
            }
            s.chat_text.resize (len);
            for (std::uint8_t i = 0; i < len; ++i) {
              std::uint8_t byte = 0;
              io.field (byte);
              s.chat_text[i] = static_cast<char> (byte);
            }
          }
        }
        // Keep ordinary packets byte-identical. Only outing participants
        // use the extended version, so a truncated suffix fails decoding.
        const auto base = base_version (version);
        if (base == pitch_version) {
          auto& f = s.pitch;
          io.fields (f.partner, f.kicks, f.goals, f.x, f.z, f.goal, f.leaves);
          io.check (f.partner && f.goals <= 0x7fffffff &&
                    abs (f.x) <= 5.5f * u::m && abs (f.z) <= 3.55f * u::m &&
                    f.goal >= seconds_t {} && f.goal <= 1.4f * u::s &&
                    f.leaves >= seconds_t {} && f.leaves <= 5.f * u::s);
        }
        if (version & cable_tail) {
          auto& c = s.cable;
          io.fields (c.outing,
                     c.latched,
                     c.catches,
                     c.pulls,
                     c.trims,
                     c.cradle,
                     c.boarded,
                     c.travel,
                     c.crossing,
                     c.start,
                     c.generator,
                     c.bottom,
                     c.rise,
                     c.hut);
          io.check (
            c.hut >= meters_t {} && c.hut <= 160.f * u::m && c.outing &&
            c.latched <= 15 && c.catches <= 3 && c.pulls <= 3 && c.trims <= 3 &&
            c.rise >= meters_t {} && c.rise < 5000.f * u::m &&
            c.travel >= seconds_t {} && c.travel <= CableSignal::approach &&
            c.crossing >= seconds_t {} && c.crossing <= CableSignal::duration);
        }
        // Only the digger sends the sand profile. Riders send their pose.
        auto& p = s.country;
        if constexpr (io.is_reader)
          p.active = version & country_tail;
        if (p.active) {
          auto& c = p.course;
          io.bit_flags (p.driving, p.yielding);
          io.fields (c.round, c.crossing);
          io.check (c.crossing <= country::garden);
          if (p.driving) {
            for (auto& h : c.bed)
              io.field (h);
            io.fields (c.planks, c.bucket, c.stroke, c.celebration, c.water);
            io.bit_flags (c.loaded, c.hose, c.lifting);
            io.check (c.planks <= country::bank - country::dock - 1 &&
                      c.bucket >= country::pitch &&
                      c.bucket <= country::finish && c.stroke >= seconds_t {} &&
                      c.stroke <= 1.f * u::s && c.celebration >= seconds_t {} &&
                      c.celebration <= 4.f * u::s &&
                      c.water >= country::floor && c.water <= country::road);
          } else {
            auto& b = p.bike;
            io.fields (b.x, b.y, b.tilt);
            io.bit_flags (b.waiting, b.aboard, b.done);
            io.check (b.x >= country::pitch && b.x <= country::finish &&
                      b.y >= country::floor && b.y <= .6f * u::m &&
                      abs (b.tilt) <= 1.6f * u::rad);
          }
        }
        io.optional_if (base == run_version, s.run, visit_run);
        io.optional_if (
          base == echo_version, s.echo, [] (auto& sub, auto& lap) {
            auto& [a, b, finish] = lap.marks;
            sub.fields (lap.course, a, b, finish);
            sub.check (lap.valid ());
          });
        if (!(version & no_invite)) {
          io.enum_byte (s.invite.outing, int (OutingId::echoes) + 1);
          io.field (s.invite.serial);
          io.check (s.invite.outing != OutingId::none && s.invite.serial != 0);
          if (s.invite.outing == OutingId::sun)
            for (auto& note : s.invite.notes) {
              io.field (note);
              io.check (note <= 5);
            }
        }
        io.optional_if (
          base == garden_version, s.garden, [] (auto& sub, auto& beds) {
            for (auto& bed : beds) {
              sub.fields (bed.harvests, bed.ripe, bed.moisture);
              sub.check (bed.ripe >= proportion_t {} &&
                         bed.ripe <= 1.f * proportion[one] &&
                         bed.moisture >= cubic_meters_t {} &&
                         bed.moisture <= garden::CropBed::dose);
            }
          });
        io.optional_if (
          base == sand_version, s.sand, [] (auto& sub, auto& box) {
            using namespace sand::detail;
            sub.bit_flags (box.driving, box.passing);
            sub.fields (box.aim, box.deliveries);
            sub.check (box.aim >= left && box.aim <= right);
            if (!box.driving)
              return;
            auto& d = box.arm;
            auto& b = box.pail;
            auto& c = box.castle;
            sub.fields (
              d.yaw, d.bearing, d.boom, d.curl, d.cut, d.lift, d.load);
            sub.enum_byte (d.stroke, int (DigStroke::recover) + 1);
            sub.field (d.dump);
            const auto point = [&] (auto& at) {
              auto x = x_of (at), z = z_of (at);
              sub.fields (x, z);
              sub.check (abs (x) <= half_x && abs (z) <= half_z);
              if constexpr (sub.is_reader)
                at = plan_position (x, z);
            };
            point (b.at);
            sub.fields (b.height, b.tip, b.load, c.towers, c.trip);
            if (c.towers == 3) {
              sub.field (c.cheer);
              sub.check (c.cheer >= seconds_t {} && c.cheer <= 3.f * u::s);
            }
            if (c.trip > seconds_t {})
              point (c.dock);
            sub.check (
              d.yaw >= left && d.yaw <= right && d.bearing >= left &&
              d.bearing <= right && d.cut >= left && d.cut <= right &&
              abs (d.boom) <= 1.f * u::rad && abs (d.lift) <= 1.f * u::rad &&
              abs (d.curl) <= 1.5f * u::rad && d.load >= cubic_meters_t {} &&
              d.load <= sand::shovel && b.load >= cubic_meters_t {} &&
              b.load <= capacity && abs (b.tip) <= PI * u::rad &&
              abs (b.height) <= 2.f * m && c.towers <= 3 &&
              c.trip >= seconds_t {} && c.trip <= journey &&
              (c.trip <= journey / 2 ||
               (c.towers < 3 && b.load >= SandCastle::mould)) &&
              (c.trip == seconds_t {} || c.trip > journey / 2 || c.towers > 0));
            sub.field (box.strip);
            sub.check (box.strip < rows / 2);
            for (auto& cell : box.bed)
              sub.field (cell);
          });
      };
    }
  }

  std::vector<std::uint8_t> encode (const CompanionSnapshot& snapshot) {
    return wire::encode_with (snapshot, wire_impl::visit_snapshot, 512);
  }

  std::optional<CompanionSnapshot>
  decode (std::span<const std::uint8_t> bytes) {
    return wire::decode_with<CompanionSnapshot> (bytes,
                                                 wire_impl::visit_snapshot);
  }

  std::uint8_t companion_wire_version () noexcept {
    return wire_impl::wire_version;
  }

  std::optional<std::uint8_t>
  foreign_wire_version (std::span<const std::uint8_t> bytes) noexcept {
    wire::WireReader in (bytes);
    std::uint32_t magic = 0;
    std::uint8_t peer_version = 0;
    in.fields (magic, peer_version);
    if (!in.good () || magic != wire_impl::wire_magic ||
        wire_impl::supported (peer_version))
      return std::nullopt;
    return peer_version;
  }
}
