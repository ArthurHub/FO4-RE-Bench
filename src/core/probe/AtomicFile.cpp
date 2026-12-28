// Plain std: see AtomicFile.h.

#include "core/probe/AtomicFile.h"

#include <chrono>
#include <format>
#include <fstream>
#include <system_error>
#include <thread>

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
        // on Windows a reader that has the file open, such as a tool that watches the results, refuses the rename for a moment
        constexpr int TRIES = 20;
        constexpr std::chrono::milliseconds PAUSE{ 10 };
        std::error_code error;
        for (int i = 0; i < TRIES; ++i) {
            if (i > 0) {
                std::this_thread::sleep_for(PAUSE);
            }
            std::filesystem::rename(tmp, file, error);
            if (!error) {
                break;
            }
        }
        if (error) {
            std::error_code ignored;
            std::filesystem::remove(tmp, ignored);
            return std::unexpected(std::format("can't rename '{}' to '{}': {}", tmp.string(), file.string(), error.message()));
        }
        return {};
    }
}
