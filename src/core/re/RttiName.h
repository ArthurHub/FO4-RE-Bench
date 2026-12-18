#pragma once

// Plain std: MSVC RTTI type names.

#include <string>
#include <string_view>

namespace re_bench::re
{
    std::string demangleTypeName(std::string_view decorated);
}
