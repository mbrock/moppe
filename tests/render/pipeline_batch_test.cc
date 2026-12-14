#include <moppe/nhal/pipeline_batch.hh>

#include <tests/test.hh>

#include <atomic>
#include <chrono>
#include <future>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <vector>

MOPPE_TEST (the_loading_frame_can_claim_a_pipeline_ahead_of_the_queue) {
  using namespace moppe::nhal;
  const auto gate_owner = std::this_thread::get_id ();
  std::promise<void> release;
  auto gate = release.get_future ();
  std::atomic_int calls = 0;
  PipelineBatch<int> batch;
  // Occupy the only worker until the loading frame has bound its program.
  batch.add ([&] {
    if (gate.wait_for (std::chrono::seconds (5)) != std::future_status::ready)
      throw std::runtime_error ("loading frame queued behind worker");
    return 17;
  });
  const auto loading = batch.add ([&] {
    ++calls;
    return std::this_thread::get_id () == gate_owner ? 1 : 0;
  });
  batch.start (1, PipelineCompilation::background);
  batch.poll ();
  const int result = loading.get ();
  release.set_value ();
  batch.finish ();
  MOPPE_CHECK (result == 1 && calls == 1);
}

MOPPE_TEST (pipeline_jobs_survive_dropped_handles_and_batch_teardown) {
  using namespace moppe::nhal;
  std::atomic_int calls = 0;
  std::vector<PipelineBatch<int>::Pending> handles;
  {
    PipelineBatch<int> batch;
    for (int i = 0; i < 128; ++i)
      handles.push_back (batch.add ([&, i] {
        ++calls;
        return i;
      }));
    batch.start (3, PipelineCompilation::background);
    for (int i = 127; i >= 0; --i) {
      if (i % 2)
        MOPPE_CHECK (handles[i].get () == i);
      handles.pop_back ();
    }
  }
  MOPPE_CHECK (calls == 128);
}

MOPPE_TEST (pipeline_errors_reach_the_caller_even_for_unused_programs) {
  using namespace moppe::nhal;
  for (auto mode :
       { PipelineCompilation::wait, PipelineCompilation::background }) {
    PipelineBatch<int> batch;
    batch.add ([] () -> int { throw std::runtime_error ("bad shader"); });
    bool failed = false;
    try {
      batch.start (2, mode);
      MOPPE_CHECK (mode == PipelineCompilation::background);
      batch.finish ();
    } catch (const std::runtime_error& error) {
      failed = std::string_view (error.what ()) == "bad shader";
    }
    MOPPE_CHECK (failed);
    const auto next = batch.add ([] { return 7; });
    batch.start (0, PipelineCompilation::wait);
    MOPPE_CHECK (next.get () == 7);
  }
}
