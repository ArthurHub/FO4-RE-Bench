#pragma once

// Plain std: takes the Windows user out of text that goes into the repo (results/).

#include <string>
#include <string_view>

namespace re_bench::probe
{
    std::string withoutUser(std::string_view text, std::string_view profile, std::string_view user);
}
