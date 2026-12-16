#ifndef MOPPE_PLATFORM_THREADS_HH
#define MOPPE_PLATFORM_THREADS_HH

// A browser page built without threads (docs/web.md) has only its own.
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
#define MOPPE_THREADLESS 1
#else
#define MOPPE_THREADLESS 0
#endif

#endif
