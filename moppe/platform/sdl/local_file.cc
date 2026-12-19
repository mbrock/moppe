#include <moppe/platform/local_file.hh>

#include <exception>
#include <stdexcept>
#include <utility>

#include <SDL3/SDL.h>
#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace moppe::platform {
  namespace fs = std::filesystem;

  LocalFile::~LocalFile () {
#ifdef __EMSCRIPTEN__
    std::error_code ec;
    fs::remove (path, ec);
#endif
  }

  namespace {
    struct Request {
      std::promise<std::unique_ptr<LocalFile>> done;
      std::string title, extensions;
      std::size_t limit;
#ifdef __EMSCRIPTEN__
      std::unique_ptr<LocalFile> copy = std::make_unique<LocalFile> ();
      char name[256] {};
#else
      SDL_DialogFileFilter filter;
#endif
    };

#ifdef __EMSCRIPTEN__
    extern "C" EMSCRIPTEN_KEEPALIVE void moppe_file_chosen (Request* data,
                                                            int result) {
      std::unique_ptr<Request> request (data);
      if (result < 0) {
        request->done.set_exception (
          std::make_exception_ptr (std::runtime_error (
            result == -2 ? "Could not open the file picker. Try again."
                         : "Unable to open this file. Check its size.")));
        return;
      }
      request->copy->name = fs::path (request->name).filename ();
      request->done.set_value (result ? std::move (request->copy) : nullptr);
    }

    EM_JS_DEPS (picker, "$FS,$UTF8ToString,$stringToUTF8");
    // clang-format off
    EM_JS (void, choose_local_file,
           (Request* request, const char* extensions, double limit,
            const char* path, char* name, int capacity), {
      // Completion frees request, path and name. Ignore late events and
      // a read that finishes after the page was hidden or the timer fired.
      let input, timer, reading = false;
      const finish = result => {
        if (!request) return;
        clearTimeout(timer);
        removeEventListener('pagehide', cancel);
        removeEventListener('pointerdown', resumed, true);
        removeEventListener('keydown', resumed, true);
        if (input) input.onchange = input.oncancel = null;
        const owner = request;
        request = 0;
        _moppe_file_chosen(owner, result);
      };
      const cancel = () => finish(0);
      const resumed = () => { if (!reading) cancel(); };
      try {
        input = document.createElement('input');
        input.type = 'file';
        input.accept = UTF8ToString(extensions).split(';')
          .map(ext => '.' + ext).join(',');
        input.oncancel = cancel;
        input.onchange = async () => {
          const file = input.files[0];
          if (!file) return cancel();
          reading = true;
          try {
            if (file.size > limit) throw Error();
            const contents = new Uint8Array(await file.arrayBuffer());
            if (!request) return;
            FS.writeFile(UTF8ToString(path), contents, {canOwn: true});
            stringToUTF8(file.name, name, capacity);
          } catch {
            return finish(-1);
          }
          finish(1);
        };
        // Some browsers silently ignore click or omit the cancel event.
        addEventListener('pointerdown', resumed, true);
        addEventListener('keydown', resumed, true);
        addEventListener('pagehide', cancel);
        timer = setTimeout(cancel, 5 * 60 * 1000);
        if (input.showPicker) input.showPicker();
        else if (navigator.userActivation?.isActive === false) cancel();
        else input.click();
      } catch { finish(-2); }
    });
    // clang-format on
#else
    void SDLCALL chosen (void* data, const char* const* paths, int) {
      std::unique_ptr<Request> request (static_cast<Request*> (data));
      try {
        if (!paths)
          throw std::runtime_error ("Could not open the file picker.");
        std::unique_ptr<LocalFile> file;
        if (paths[0]) {
          file = std::make_unique<LocalFile> ();
          file->path = paths[0];
          file->name = file->path.filename ();
          if (fs::file_size (file->path) > request->limit)
            throw std::runtime_error ("The selected file is too large.");
        }
        request->done.set_value (std::move (file));
      } catch (...) {
        request->done.set_exception (std::current_exception ());
      }
    }
#endif
  }

  FileChoice choose_file (std::string title,
                          std::string extensions,
                          std::size_t max_bytes) {
    auto owner = std::make_unique<Request> ();
    auto& request = *owner;
    request.title = std::move (title);
    request.extensions = std::move (extensions);
    request.limit = max_bytes;
    auto result = request.done.get_future ();
#ifdef __EMSCRIPTEN__
    static unsigned serial;
    request.copy->path = "/tmp/picked-" + std::to_string (++serial);
    choose_local_file (owner.release (),
                       request.extensions.c_str (),
                       max_bytes,
                       request.copy->path.c_str (),
                       request.name,
                       sizeof request.name);
#else
    request.filter = { request.title.c_str (), request.extensions.c_str () };
    SDL_ShowOpenFileDialog (chosen,
                            owner.release (),
                            SDL_GetKeyboardFocus (),
                            &request.filter,
                            1,
                            nullptr,
                            false);
#endif
    return result;
  }

  FileChoice choose_picture () {
#if SDL_VERSION_ATLEAST(3, 4, 0)
    return choose_file ("Pictures", "png;bmp", 64 * 1024 * 1024);
#else
    return choose_file ("Pictures", "bmp", 64 * 1024 * 1024);
#endif
  }
}
