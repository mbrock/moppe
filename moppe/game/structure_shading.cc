#include <moppe/game/structure_shading.hh>

#include <moppe/environment.hh>
#include <moppe/render/mesh_occlusion.hh>
#include <moppe/render/renderer.hh>

#include <algorithm>
#include <cstdlib>
#include <iostream>

#include <stdexcept>
#include <utility>

#if MOPPE_THREADLESS
#include <emscripten.h>
#endif

namespace moppe::game {
#if MOPPE_THREADLESS
  // The Web page can lend a worker a copy of the triangles. Textures,
  // receiver indices, and the installation callback all stay on the page.
  struct StructureShading::Workers {
    using Bake = render::DrawList::Occlusion;

    // Slots never move. Destroying a worker also drops its outstanding
    // callback, before the bake it borrows can go away.
    struct Slot {
      worker_handle handle = -1;
      Bake* waiting = nullptr;
      std::size_t part = 0;
      seconds_f64_t sent {};
      bool failed = false;

      Slot () = default;
      Slot (const Slot&) = delete;
      Slot& operator= (const Slot&) = delete;
      ~Slot () {
        if (handle >= 0)
          emscripten_destroy_worker (handle);
      }
    };

    std::vector<std::unique_ptr<Bake>> bakes;
    std::vector<Slot> slots;
    std::size_t next = 0;
    std::size_t piece = 0;

    Workers (std::size_t jobs, std::size_t count)
        : bakes (jobs), slots (count) {}

    static void receive (char* bytes, int size, void* context) {
      auto& slot = *static_cast<Slot*> (context);
      auto* job = std::exchange (slot.waiting, nullptr);
      if (!job || size <= 0 ||
          !job->accept (slot.part,
                        { reinterpret_cast<const std::uint8_t*> (bytes),
                          static_cast<std::size_t> (size) }))
        slot.failed = true;
    }

    bool dispatch (std::vector<Job>& jobs) {
      const auto now = emscripten_get_now () * si::milli<si::second>;
      for (auto& slot : slots) {
        if (slot.failed || (slot.waiting && now - slot.sent > 8.0 * si::second))
          return false;
        if (slot.waiting)
          continue;
        while (next < jobs.size ()) {
          auto& task = bakes[next];
          if (!task) {
            // Small buildings benefit more from sharing a single BVH.
            // Send a large hangar's probes to several workers.
            auto& job = jobs[next];
            const auto parts =
              std::min (slots.size (), job.source.vertices ().size () / 65000);
            task =
              std::make_unique<Bake> (job.source, job.reach, job.slot, parts);
          }
          if (task->ready ()) {
            ++next;
            continue;
          }
          // A complete cache hit never needs a worker or its Wasm heap.
          if (slot.handle < 0)
            slot.handle = emscripten_create_worker ("moppe-refine-worker.js");
          slot.waiting = task.get ();
          slot.part = piece++;
          slot.sent = now;
          auto data = task->request (slot.part);
          emscripten_call_worker (slot.handle,
                                  "moppe_bake_occlusion",
                                  data.data (),
                                  static_cast<int> (data.size ()),
                                  receive,
                                  &slot);
          if (piece == task->pieces ()) {
            ++next;
            piece = 0;
          }
          break;
        }
      }
      return true;
    }
  };
#endif

  StructureShading::StructureShading (Phase phase) : m_phase (phase) {}
  StructureShading::~StructureShading () = default;

  void StructureShading::record (render::Renderer& renderer,
                                 StructureShading* batch,
                                 render::DrawList&& source,
                                 meters_t reach,
                                 std::string slot,
                                 Install install) {
    if (!batch) {
      source.bake_ambient_occlusion (reach, slot);
      source.batch_static_materials ();
      install (renderer.create_mesh (source));
      return;
    }
    if (batch->m_started)
      throw std::logic_error ("recording into a running shading batch");
    batch->m_jobs.push_back ({ std::move (source),
                               reach,
                               std::move (slot),
                               std::move (install),
                               {},
                               {} });
  }

  bool StructureShading::bake (std::size_t index,
                               render::DrawList::Occlusion* completed) {
    auto& job = m_jobs[index];
    try {
      if (completed)
        completed->apply ();
      else
        job.source.bake_ambient_occlusion (
          job.reach, job.slot, m_phase == Phase::arrival);
#if MOPPE_THREADLESS
      // Only a completed bake has written the slot. Neither in-flight
      // pieces nor dynamic refits belong in the static building cache.
      if (m_phase == Phase::arrival && (!completed || completed->pieces ()))
        EM_ASM (
          { Module['moppeShadeFile'](UTF8ToString ($0), $1, true); },
          job.slot.c_str (),
          job.source.vertices ().size ());
#endif
      auto source = std::move (job.source);
      if (environment ("MOPPE_SHADE_REPORT")) {
        std::uint64_t hash = 0xcbf29ce484222325ULL;
        for (const auto& v : source.vertices ())
          hash = (hash ^ v.wind) * 0x100000001b3ULL;
        std::cerr << (m_phase == Phase::arrival ? "moppe: shade "
                                                : "moppe: refit ")
                  << index << " " << source.vertices ().size () << " vertices "
                  << hash << " from " << (completed ? completed->pieces () : 0)
                  << " messages\n";
      }
      if (m_phase == Phase::arrival)
        source.batch_static_materials ();
      job.result = render::index_mesh (source);
    } catch (...) {
      job.error = std::current_exception ();
    }
    const bool success = !job.error;
    m_ready.store (index + 1, std::memory_order_release);
    return success;
  }

  void StructureShading::start () {
    if (std::exchange (m_started, true))
      throw std::logic_error ("shading batch started twice");
#if MOPPE_THREADLESS
    // Seed MEMFS only with files already available. Occlusion checks the
    // mesh and sampling key before it trusts any darkness bytes.
    if (m_phase == Phase::arrival)
      for (const auto& job : m_jobs)
        EM_ASM (
          { Module['moppeShadeFile'](UTF8ToString ($0), $1, false); },
          job.slot.c_str (),
          job.source.vertices ().size ());
    const int cores =
      EM_ASM_INT ({ return (navigator.hardwareConcurrency | 0) || 4; });
    const auto* cap = environment ("MOPPE_SHADE_WORKERS");
    const int count =
      cap ? std::clamp (std::atoi (cap), 0, 4) : std::clamp (cores - 1, 1, 4);
    if (count && !m_jobs.empty ()) {
      m_workers = std::make_unique<Workers> (
        m_jobs.size (), m_phase == Phase::arrival ? count : 1);
      // Let the first probes travel while the page parks the fleet.
      if (m_phase == Phase::arrival && !m_workers->dispatch (m_jobs))
        m_workers.reset ();
    }
#else
    // Each bake already shares ray queries across the available cores.
    // Give them one driver so a village cannot spawn N thread pools.
    if (!m_jobs.empty ())
      m_worker = std::jthread ([this] (std::stop_token stop) {
        for (std::size_t i = 0; i < m_jobs.size (); ++i)
          if (stop.stop_requested () || !bake (i))
            break;
      });
#endif
  }

  bool StructureShading::poll (render::Renderer& renderer, bool wait) {
    if (!m_started)
      throw std::logic_error ("shading batch has not started");
#if MOPPE_THREADLESS
    if (wait)
      m_workers.reset ();
    if (m_workers && !m_workers->dispatch (m_jobs)) {
      // A stalled or unavailable worker must not block arrival. The
      // originals are intact. Recompute just the unpublished buildings.
      std::cerr << "moppe: shading workers unavailable, finishing locally\n";
      m_workers.reset ();
    }
    for (auto i = m_uploaded; i < m_jobs.size (); ++i) {
      auto* ready = m_workers ? m_workers->bakes[i].get () : nullptr;
      if (m_workers && (!ready || !ready->ready ()))
        break;
      const bool ok = bake (i, ready);
      if (m_workers)
        m_workers->bakes[i].reset ();
      if (!ok || !wait)
        break;
    }
#else
    if (wait && m_worker.joinable ())
      m_worker.join ();
#endif
    const auto available = m_ready.load (std::memory_order_acquire);
    while (m_uploaded < available) {
      auto& job = m_jobs[m_uploaded];
      if (job.error)
        std::rethrow_exception (job.error);
      job.install (renderer.create_indexed_mesh (job.result));
      job.result = {};
      ++m_uploaded;
    }
    return m_uploaded == m_jobs.size ();
  }

  proportion_t StructureShading::progress () const {
    const auto n = m_jobs.size ();
    return (n ? float (m_uploaded) / float (n) : 1.f) * proportion[one];
  }
}
