#pragma once

#include <optional>
#include <string>

namespace re_bench::re
{
    /**
     * An object's class as its RTTI names it: the decorated name and its C++ name.
     */
    struct RttiName
    {
        std::string decorated;
        std::string name;
    };

    std::optional<RttiName> rttiName(const void* object);
}
