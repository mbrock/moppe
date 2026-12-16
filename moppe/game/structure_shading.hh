#ifndef MOPPE_GAME_STRUCTURE_SHADING_HH
#define MOPPE_GAME_STRUCTURE_SHADING_HH

#include <moppe/platform/threads.hh>
#include <moppe/render/draw.hh>

#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  // One activation's static buildings. A recording owns all its vertices.
  // Texture identities stay opaque until the owner uploads the result.
  // A cancelled arrival drains the current bake and drops unclaimed meshes.
  class StructureShading {
  public:
    // A refit arrives with materials already grouped. Use one worker so
    // tracing its crevices leaves the other cores free for play.
    enum class Phase { arrival, refit };
    explicit StructureShading (Phase phase = Phase::arrival);
    ~StructureShading ();

    using Install = std::function<void (render::MeshPtr)>;

    // Without a batch, bake and install now (standalone landscape tools).
    static void record (render::Renderer& renderer,
                        StructureShading* batch,
                        render::DrawList&& source,
                        meters_t reach,
                        std::string slot,
                        Install install);
    void start ();
    // Install completed meshes in recording order on the owner thread.
    // A browser can collect ray queries by message without blocking the
    // page. The headless path can wait for the full batch.
    bool poll (render::Renderer& renderer, bool wait = false);
    proportion_t progress () const;

  private:
    struct Job {
      render::DrawList source;
      meters_t reach;
      std::string slot;
      Install install;
      render::IndexedMesh result;
      std::exception_ptr error;
    };

    Phase m_phase;
    std::vector<Job> m_jobs;
    std::size_t m_uploaded = 0;
    bool m_started = false;
    std::atomic<std::size_t> m_ready = 0;
    bool bake (std::size_t index,
               render::DrawList::Occlusion* completed = nullptr);
#if MOPPE_THREADLESS
    struct Workers;
    std::unique_ptr<Workers> m_workers;
#else
    // Join before releasing jobs or callbacks.
    std::jthread m_worker;
#endif
  };
}

#endif
