#include <catch2/catch_test_macros.hpp>

#include "core/re/RttiName.h"

using re_bench::re::demangleTypeName;

TEST_CASE("demangleTypeName: classes and structs, with their scopes")
{
    CHECK(demangleTypeName(".?AVPlayerCharacter@@") == "PlayerCharacter");
    CHECK(demangleTypeName(".?AUBar@Foo@RE@@") == "RE::Foo::Bar");
}

TEST_CASE("demangleTypeName: other shapes come back as they are")
{
    CHECK(demangleTypeName(".?AV?$BSTEventSink@VMenuOpenCloseEvent@@@@") == ".?AV?$BSTEventSink@VMenuOpenCloseEvent@@@@");
    CHECK(demangleTypeName("PlayerCharacter") == "PlayerCharacter");
    CHECK(demangleTypeName(".?AV@@") == ".?AV@@");
    CHECK(demangleTypeName("") == "");
}
