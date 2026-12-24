#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

#include "core/probe/AtomicFile.h"

using namespace re_bench::probe;

namespace
{
    /**
     * A folder of its own under the system's temp folder, removed again when the test ends.
     */
    struct TempFolder
    {
        std::filesystem::path path = std::filesystem::temp_directory_path() / "REBenchAtomicFileTests";

        TempFolder()
        {
            std::filesystem::remove_all(path);
            std::filesystem::create_directories(path);
        }

        ~TempFolder()
        {
            std::error_code ignored;
            std::filesystem::remove_all(path, ignored);
        }
    };

    std::string readAll(const std::filesystem::path& file)
    {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        return text.str();
    }
}

TEST_CASE("writeFileAtomically: writes a new file and replaces an old one, leaving no temp file")
{
    const TempFolder folder;
    const auto file = folder.path / "results.json";

    REQUIRE(writeFileAtomically(file, "first\n").has_value());
    CHECK(readAll(file) == "first\n");

    REQUIRE(writeFileAtomically(file, "second, longer\n").has_value());
    CHECK(readAll(file) == "second, longer\n");
    CHECK_FALSE(std::filesystem::exists(std::filesystem::path(file).concat(".tmp")));
}

TEST_CASE("writeFileAtomically: a folder that isn't there fails and writes nothing")
{
    const TempFolder folder;
    const auto file = folder.path / "missing" / "results.json";

    const auto written = writeFileAtomically(file, "text");
    REQUIRE_FALSE(written.has_value());
    CHECK(written.error().starts_with("can't open"));
    CHECK_FALSE(std::filesystem::exists(folder.path / "missing"));
}

TEST_CASE("writeFileAtomically: a failed rename keeps the old file and removes the temp file")
{
    const TempFolder folder;
    // a folder in the file's place: the rename over it fails
    const auto file = folder.path / "results.json";
    std::filesystem::create_directories(file / "inside");

    const auto written = writeFileAtomically(file, "text");
    REQUIRE_FALSE(written.has_value());
    CHECK(written.error().starts_with("can't rename"));
    CHECK(std::filesystem::is_directory(file / "inside"));
    CHECK_FALSE(std::filesystem::exists(std::filesystem::path(file).concat(".tmp")));
}
