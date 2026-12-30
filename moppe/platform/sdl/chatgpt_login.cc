#include <moppe/environment.hh>

#include <iostream>

#include <SDL3/SDL.h>
#include <nxtai/chatgpt.hpp>

int main () {
  try {
    const auto* home = moppe::environment ("HOME");
    if (!home)
      throw std::runtime_error ("Missing HOME");
    nxtai::chatgpt::session account (std::filesystem::path (home) /
                                     ".config/moppe/chatgpt");
    std::cout << "Continue with ChatGPT in your browser to use your plan "
                 "for Freja's solo texts.\n";
    auto open = [] (const std::string& url) {
      if (!SDL_OpenURL (url.c_str ()))
        throw std::runtime_error ("Cannot open browser");
    };
    nxtai::chatgpt::run (nxtai::chatgpt::sign_in (account, "Moppe", open),
                         std::chrono::minutes (5));
    std::cout << "Connected. Start Moppe with MOPPE_FREJA=chatgpt.\n";
  } catch (...) {
    std::cerr << "Sign-in failed. Check your browser, connection and "
                 "ChatGPT plan permission. No API billing enabled.\n";
    return -1;
  }
}
