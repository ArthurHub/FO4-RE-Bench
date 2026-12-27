#pragma once

#include <string>

// The places of the game the prototype changes, and who else has changed them.
namespace re_bench::physics
{
    std::string stepTimeChangedBy();
    std::string shownPlaceChangedBy();

    // the calls of hknpWorld::PredictBodyTransform that put a moving body's node where the game shows it: of a collision
    // object that moves its own node, and of one that moves another
    inline constexpr RE::HookSites::CallSite SHOWN_PLACE_OF_NODE{
        REL::VariantID(1235979, 2277967, 0x1E09890),
        REL::VariantOffset(0x267, 0x25A, 0x267),
        REL::VariantID(823517, 2255685, 0x15451A0),
    };
    inline constexpr RE::HookSites::CallSite SHOWN_PLACE_OF_OTHER{
        REL::VariantID(566428, 2277976, 0x1E0A430),
        REL::VariantOffset(0xC7, 0x12C, 0xC7),
        REL::VariantID(823517, 2255685, 0x15451A0),
    };
}
