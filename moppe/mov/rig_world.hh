#ifndef MOPPE_MOV_RIG_WORLD_HH
#define MOPPE_MOV_RIG_WORLD_HH

#include <moppe/mov/ground_patch.hh>

#include <memory>
#include <stdexcept>
#include <vector>

namespace moppe::mov {
  // The walker sweeps against wheels and hulls, never its own armful.
  inline constexpr auto loose_bit = std::uint64_t { 1 } << 63;

  class PhysicsWorld {
  public:
    PhysicsWorld () {
      auto def = b3DefaultWorldDef ();
      def.gravity = {
        0, -standard_gravity.numerical_value_in (u::m / pow<2> (u::s)), 0
      };
      def.workerCount = 1;
      m_id = b3CreateWorld (&def);
    }
    PhysicsWorld (const PhysicsWorld&) = delete;
    PhysicsWorld& operator= (const PhysicsWorld&) = delete;
    ~PhysicsWorld () {
      b3DestroyWorld (m_id);
    }
    b3WorldId id () const {
      return m_id;
    }
    void step (seconds_t dt) const {
      b3World_Step (m_id, seconds_value (dt), 4);
    }

  private:
    b3WorldId m_id;
  };

  // A rig owns its bodies, never the other members of the solver. A lone
  // rig (a test drive or the lunar shuttle) supplies its own solver.
  class RigWorld {
  public:
    operator b3WorldId () const {
      return m_id;
    }

    void clear (GroundPatch& patch) {
      for (auto body : m_bodies)
        b3DestroyBody (body);
      m_bodies.clear ();
      patch.destroy ();
    }

    void join (b3WorldId id, int slot, GroundPatch& patch) {
      clear (patch);
      if (B3_IS_NULL (id)) {
        m_single = std::make_unique<PhysicsWorld> ();
        id = m_single->id ();
      } else
        m_single.reset ();
      m_id = id;
      m_slot = slot;
      patch.restrict_to (owner_bit ());
    }

    b3BodyId create (const b3BodyDef& def) {
      const auto body = b3CreateBody (m_id, &def);
      m_bodies.push_back (body);
      if (!m_enabled)
        b3Body_Disable (body);
      return body;
    }

    void set_enabled (bool enabled) {
      if (enabled == m_enabled)
        return;
      m_enabled = enabled;
      for (auto body : m_bodies)
        enabled ? b3Body_Enable (body) : b3Body_Disable (body);
    }

    void filter (b3ShapeDef& shape) const {
      // Bits 0..3 are ground, obstacles, wheels and hulls. The high bit
      // selects this rig's terrain. A negative group excludes self hits,
      // including the articulated trailer against its towing tractor.
      shape.filter.categoryBits |= owner_bit ();
      shape.filter.maskBits |= 4 | 8 | loose_bit;
      shape.filter.groupIndex = -1 - m_slot;
      shape.enableHitEvents = true;
    }

    void step (seconds_t dt) const {
      if (!m_single)
        throw std::logic_error ("A fleet member cannot step the world alone");
      m_single->step (dt);
    }

  private:
    std::uint64_t owner_bit () const {
      return std::uint64_t { 1 } << (4 + m_slot);
    }
    std::unique_ptr<PhysicsWorld> m_single = std::make_unique<PhysicsWorld> ();
    b3WorldId m_id = m_single->id ();
    int m_slot = 0;
    bool m_enabled = true;
    std::vector<b3BodyId> m_bodies;
  };
}

#endif
