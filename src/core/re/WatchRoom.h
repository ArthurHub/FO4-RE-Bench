#pragma once

#include <cstddef>

// Plain std: how much room the session's watches have. Watch.cpp makes a hook of each shape for each slot, REBench.h asks for the
// trampoline. Apart from Watch.h, which every watching probe includes, so that a change here compiles two files and not them all.
namespace re_bench::re
{
    // the hooks a session can have; a watch past them is refused. A full run wrote 1,984 on VR
    constexpr std::size_t WATCH_SLOTS = 4096;

    // the most a watch takes of the trampoline: a start hook's thunk with a prologue of up to 20 bytes, and the two jumps. A call's
    // hook takes 14, and a full run's 29 on average, which leaves the room for the bench's other hooks
    constexpr std::size_t WATCH_TRAMPOLINE_BYTES = 48;

    constexpr std::size_t TRAMPOLINE_BYTES = WATCH_SLOTS * WATCH_TRAMPOLINE_BYTES;
}
