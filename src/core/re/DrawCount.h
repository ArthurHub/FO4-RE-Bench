#pragma once

#include <cstdint>
#include <string>
#include <vector>

// Game side: how many draws each thread gives the renderer's Direct3D context, counted while a probe asks for it.
namespace re_bench::re
{
    /**
     * What one thread gave the context: draws of any kind, how many of them were instanced (both eyes on VR), and compute dispatches.
     */
    struct DrawCounts
    {
        std::uint32_t thread = 0;
        std::uint32_t draws = 0;
        std::uint32_t instanced = 0;
        std::uint32_t dispatches = 0;

        [[nodiscard]] std::uint32_t all() const
        {
            return draws + dispatches;
        }
    };

    bool startDrawCount();
    void stopDrawCount();
    std::string drawCountFailure();

    /**
     * The calling thread's counts since the session began, for the difference around a call.
     */
    DrawCounts ownDraws();

    /**
     * Every thread's counts since the session began.
     */
    std::vector<DrawCounts> allDraws();
}
