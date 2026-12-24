#pragma once

// Plain std: writes a whole file so that a reader, or a crash mid-write, sees the old file or the new one, never part.

#include <expected>
#include <filesystem>
#include <string>
#include <string_view>

namespace re_bench::probe
{
    std::expected<void, std::string> writeFileAtomically(const std::filesystem::path& file, std::string_view text);
}
