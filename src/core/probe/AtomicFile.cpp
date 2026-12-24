// Plain std: see AtomicFile.h.

#include "core/probe/AtomicFile.h"

#include <format>
#include <fstream>
#include <system_error>

namespace re_bench::probe
{
    /**
     * Writes `text` to `<file>.tmp`, then renames it over `file`. On failure the old file is left as it was and the
     * temp file is removed; the error says which step failed.
     */
    std::expected<void, std::string> writeFileAtomically(const std::filesystem::path& file, const std::string_view text)
    {
        const auto tmp = std::filesystem::path(file).concat(".tmp");
        {
            std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
            if (!out) {
                return std::unexpected(std::format("can't open '{}'", tmp.string()));
            }
            out.write(text.data(), static_cast<std::streamsize>(text.size()));
            out.close();
            if (!out) {
                std::error_code ignored;
                std::filesystem::remove(tmp, ignored);
                return std::unexpected(std::format("can't write '{}'", tmp.string()));
            }
        }
        std::error_code error;
        std::filesystem::rename(tmp, file, error);
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            return std::unexpected(std::format("can't rename '{}' to '{}': {}", tmp.string(), file.string(), error.message()));
        }
        return {};
    }
}
