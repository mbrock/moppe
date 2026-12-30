#pragma once

#include <functional>
#include <future>
#include <string>

namespace nxtai::responses {
  struct openai_responses_request;
}

namespace moppe::game {
  using Freja = std::function<std::future<std::string> (
    nxtai::responses::openai_responses_request)>;
  Freja freja_from_environment ();
}
