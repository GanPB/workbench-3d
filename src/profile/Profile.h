#pragma once

// Thin wrapper around the Tracy client. The macros expand to nothing in
// ordinary builds, so code can keep its profiling zones without carrying a
// profiler dependency.
#if defined(WB_TRACY)
#include <tracy/Tracy.hpp>

#define WB_PROFILE_SCOPE(name) ZoneScopedN(name)
#define WB_PROFILE_FRAME() FrameMark
#define WB_PROFILE_THREAD(name) tracy::SetThreadName(name)
#define WB_PROFILE_MESSAGE(text) TracyMessageL(text)
#else
#define WB_PROFILE_SCOPE(name) ((void)0)
#define WB_PROFILE_FRAME() ((void)0)
#define WB_PROFILE_THREAD(name) ((void)0)
#define WB_PROFILE_MESSAGE(text) ((void)0)
#endif
