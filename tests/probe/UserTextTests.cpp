#include <catch2/catch_test_macros.hpp>

#include "core/probe/UserText.h"

using re_bench::probe::withoutUser;

namespace
{
    constexpr auto PROFILE = R"(C:\Users\ann)";
    constexpr auto USER = "ann";
}

TEST_CASE("withoutUser: the profile folder becomes %USERPROFILE%, in any case and with either slash")
{
    CHECK(withoutUser(R"(C:\Users\ann\Documents\save.fos: 5 lines)", PROFILE, USER) == R"(%USERPROFILE%\Documents\save.fos: 5 lines)");
    CHECK(withoutUser("in c:/users/ANN/Documents", PROFILE, USER) == "in %USERPROFILE%/Documents");
    CHECK(withoutUser(R"(C:\Users\ann and C:\Users\ann\a)", R"(C:\Users\ann\)", USER) == R"(%USERPROFILE% and %USERPROFILE%\a)");
}

TEST_CASE("withoutUser: the bare name becomes <user>, only as a whole word")
{
    CHECK(withoutUser("15.68: 'ann - 12/26/2026, EXE Version'", PROFILE, USER) == "15.68: '<user> - 12/26/2026, EXE Version'");
    CHECK(withoutUser(R"(D:\Users\Ann\a)", PROFILE, USER) == R"(D:\Users\<user>\a)");
    CHECK(withoutUser("the channel's planned annex, ann_1", PROFILE, USER) == "the channel's planned annex, ann_1");
}

TEST_CASE("withoutUser: another user's folder isn't the profile, though its name begins the same")
{
    CHECK(withoutUser(R"(C:\Users\anna\a)", PROFILE, USER) == R"(C:\Users\anna\a)");
}

TEST_CASE("withoutUser: nothing to look for replaces nothing")
{
    CHECK(withoutUser("ann", "", "") == "ann");
    CHECK(withoutUser("", PROFILE, USER).empty());
}
