#include <moppe/platform/picture.hh>

#include <algorithm>
#include <exception>
#include <fstream>
#include <memory>
#include <stdexcept>

#include <SDL3/SDL.h>

namespace moppe::platform {
  namespace {
    using Request = std::promise<std::filesystem::path>;

    void SDLCALL chosen (void* data, const char* const* paths, int) {
      std::unique_ptr<Request> request (static_cast<Request*> (data));
      try {
        if (!paths)
          throw std::runtime_error ("Unable to open the image picker.");
        request->set_value (paths[0] ? paths[0] : "");
      } catch (...) {
        request->set_exception (std::current_exception ());
      }
    }

    void check_size (std::uint32_t w, std::uint32_t h) {
      if (!w || !h || w > 8192 || h > 8192 || w * h > 16 * 1024 * 1024)
        throw std::runtime_error (
          "Use up to 16 megapixels and 8192 pixels per side.");
    }

    // Reject oversized dimensions before the decoder allocates its
    // surface. Limit BMP to uncompressed, modern Windows headers.
    bool is_bitmap (const std::vector<std::uint8_t>& bytes) {
      auto word = [&] (int i, int step = 1) {
        std::uint32_t n = 0;
        for (int j = 0; j < 4; ++j)
          n = (n << 8) | bytes[i + step * j];
        return n;
      };
      if (bytes.size () >= 54 && bytes[0] == 'B' && bytes[1] == 'M' &&
          word (17, -1) >= 40 && word (33, -1) == 0) {
        auto h = word (25, -1);
        check_size (word (21, -1), std::min (h, 0u - h));
        return true;
      }
#if SDL_VERSION_ATLEAST(3, 4, 0)
      if (bytes.size () >= 33 && word (0) == 0x89504e47 &&
          word (4) == 0x0d0a1a0a && word (8) == 13 && word (12) == 0x49484452) {
        check_size (word (16), word (20));
        return false;
      }
      throw std::runtime_error ("Choose a PNG or uncompressed BMP.");
#else
      throw std::runtime_error (
        "This SDL version opens uncompressed BMP only.");
#endif
    }
  }

  std::future<std::filesystem::path> choose_picture () {
    auto request = std::make_unique<Request> ();
    auto result = request->get_future ();
    static const SDL_DialogFileFilter filter {
#if SDL_VERSION_ATLEAST(3, 4, 0)
      "Pictures", "png;bmp"
#else
      "Pictures", "bmp"
#endif
    };
    SDL_ShowOpenFileDialog (chosen,
                            request.release (),
                            SDL_GetKeyboardFocus (),
                            &filter,
                            1,
                            nullptr,
                            false);
    return result;
  }

  Picture read_picture (const std::filesystem::path& path) {
    std::ifstream file (path, std::ios::binary | std::ios::ate);
    const auto size = file.tellg ();
    if (!file || size <= 0 || size > 64 * 1024 * 1024)
      throw std::runtime_error ("Choose an image up to 64 MB.");
    std::vector<std::uint8_t> bytes (static_cast<size_t> (size));
    if (!file.seekg (0).read (reinterpret_cast<char*> (bytes.data ()), size))
      throw std::runtime_error ("Unable to read the picture.");
    const bool bmp = is_bitmap (bytes);
    auto* io = SDL_IOFromConstMem (bytes.data (), bytes.size ());
    if (!io)
      throw std::runtime_error ("Unable to open the picture.");
    using Surface =
      std::unique_ptr<SDL_Surface, decltype (&SDL_DestroySurface)>;
    SDL_Surface* decoded = nullptr;
    if (bmp)
      decoded = SDL_LoadBMP_IO (io, true);
#if SDL_VERSION_ATLEAST(3, 4, 0)
    else
      decoded = SDL_LoadPNG_IO (io, true);
#endif
    Surface source (decoded, SDL_DestroySurface);
    if (!source)
      throw std::runtime_error ("Unable to decode the picture.");
    check_size (source->w, source->h);
    Picture image { source->w, source->h };
    image.rgb.resize (3ull * image.width * image.height, 255);
    // Composite transparent line drawings on white paper.
    Surface paper (SDL_CreateSurfaceFrom (image.width,
                                          image.height,
                                          SDL_PIXELFORMAT_RGB24,
                                          image.rgb.data (),
                                          3 * image.width),
                   SDL_DestroySurface);
    if (!paper ||
        !SDL_BlitSurface (source.get (), nullptr, paper.get (), nullptr))
      throw std::runtime_error ("Unable to convert the picture to RGB.");
    return image;
  }
}
