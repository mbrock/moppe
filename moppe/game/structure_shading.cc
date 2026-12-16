#include <moppe/game/structure_shading.hh>

#include <moppe/render/renderer.hh>

#include <stdexcept>
#include <utility>

namespace moppe::game {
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

  bool StructureShading::bake (std::size_t index) {
    auto& job = m_jobs[index];
    try {
      auto source = std::move (job.source);
      source.bake_ambient_occlusion (job.reach, job.slot);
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
#if !MOPPE_THREADLESS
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
    for (auto i = m_uploaded; i < m_jobs.size (); ++i)
      if (!bake (i) || !wait)
        break;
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
