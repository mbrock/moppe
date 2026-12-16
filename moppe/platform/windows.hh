#ifndef MOPPE_PLATFORM_WINDOWS_HH
#define MOPPE_PLATFORM_WINDOWS_HH

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// windef.h's old calling-convention and pointer words collide with ordinary
// names (mp-units' si::pascal, terrain's near and far).
#undef near
#undef far
#undef pascal
// winuser.h would rewrite render::DrawState to DrawStateA or DrawStateW.
#undef DrawState
// Keep uppercase pointer qualifiers usable in SDK headers and macros
// included later, in particular Winsock's FD_SET.
#undef NEAR
#define NEAR
#undef FAR
#define FAR

#endif
