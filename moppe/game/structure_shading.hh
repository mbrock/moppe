#ifndef MOPPE_GAME_STRUCTURE_SHADING_HH
#define MOPPE_GAME_STRUCTURE_SHADING_HH

#include <moppe/platform/threads.hh>
#include <moppe/render/draw.hh>

#include <atomic>
#include <exception>
#include <functional>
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
    // On the single-threaded page, do one bake each turn. The headless
    // path can wait for the full batch.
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

    std::vector<Job> m_jobs;
    std::size_t m_uploaded = 0;
    bool m_started = false;
    std::atomic<std::size_t> m_ready = 0;
    bool bake (std::size_t index);
#if !MOPPE_THREADLESS
    // Join before releasing jobs or callbacks.
    std::jthread m_worker;
#endif
  };
}

#endif
