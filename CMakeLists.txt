cmake_minimum_required(VERSION 4.2)


# >>> The game the build is for, the framework's option: VR (Fallout 4 VR) or FLAT (flat Fallout 4: 1.10.163, 1.10.984 and
# 1.11.240 in one DLL). One source makes a DLL for each, by its own name; the flat presets build FLAT in build-flat/.
set(F4CF_RUNTIME "VR" CACHE STRING "The game the build is for: VR (Fallout 4 VR) or FLAT (flat Fallout 4)")

# >>> Project
if(F4CF_RUNTIME STREQUAL "FLAT")
  set(NAME "REBenchFO4")
  set(FRIENDLY_NAME "RE Bench FO4")
else()
  set(NAME "REBenchFO4VR")
  set(FRIENDLY_NAME "RE Bench FO4 VR")
endif()
set(VERSION 0.1.0)

message(">>> Start build for '${NAME}' v${VERSION}")

# >>> Folders
set(ROOT_DIR  "${CMAKE_CURRENT_SOURCE_DIR}")
set(SOURCE_DIR "${ROOT_DIR}/src")
set(BUILD_DIR "${CMAKE_CURRENT_BINARY_DIR}")

# >>> Include guards
if(PROJECT_SOURCE_DIR STREQUAL PROJECT_BINARY_DIR)
  message(FATAL_ERROR ">> In-source builds not allowed. Please make a new directory (called a build directory) and run CMake from there.")
endif()

# >>> Set variable from environment by same name
macro(set_from_environment VARIABLE)
  if(NOT DEFINED ${VARIABLE} AND DEFINED ENV{${VARIABLE}})
    set(${VARIABLE} $ENV{${VARIABLE}})
  endif()
endmacro()


# >>> Setup vcpkg
message(">>> Setup vcpkg")
set_from_environment(VCPKG_ROOT)
if(DEFINED VCPKG_ROOT)
  set(CMAKE_TOOLCHAIN_FILE "${VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake" CACHE STRING "")
  set(VCPKG_TARGET_TRIPLET "x64-windows-static" CACHE STRING "")
  set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>" CACHE STRING "")
else()
  message(FATAL_ERROR ">> Variable VCPKG_ROOT is not set!")
endif()


# >>> Locate FO4-CommonFramework (submodule or external path)
if(DEFINED F4VR_COMMON_FRAMEWORK_PATH AND NOT F4VR_COMMON_FRAMEWORK_PATH STREQUAL "")
  set(F4VR_COMMON_FRAMEWORK_PATH_SELECTED ${F4VR_COMMON_FRAMEWORK_PATH} CACHE STRING "" FORCE)
  message(">>> Using FO4-CommonFramework from custom variable: '${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}'")
else()
  set(F4VR_COMMON_FRAMEWORK_PATH_SELECTED "${ROOT_DIR}/external/FO4-CommonFramework" CACHE STRING "" FORCE)
  message(">>> Using FO4-CommonFramework in external: '${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}'")
endif()
# Verify path is correct
if(NOT EXISTS "${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}/src/core/ModBase.h")
  message(FATAL_ERROR ">> FO4-CommonFramework path not found in '${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}'!\n >> Did you init submodules? (git submodule update --init --recursive)\n >> or set F4VR_COMMON_FRAMEWORK_PATH?")
endif()

# >>> Create Project
project(${NAME} VERSION ${VERSION} LANGUAGES CXX)
message(">>> Building project '${PROJECT_NAME}' v:${PROJECT_VERSION}")
message(">>> Using found FO4-CommonFramework in: '${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}'")

# >>> Build flags
add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
set(CMAKE_INTERPROCEDURAL_OPTIMIZATION_DEBUG OFF)

# >>> Bring in the framework (it brings CommonLibF4 transitively)
add_subdirectory(${F4VR_COMMON_FRAMEWORK_PATH_SELECTED} "FO4-CommonFramework" EXCLUDE_FROM_ALL)
# >>> IMPORTANT:
# For CommonLibF4 to build successfully you must satisfy its vcpkg dependencies
# AND specify <"builtin-baseline": "5cd4931b18d49c77074703cf293a7837ac7506fa">, the baseline the framework is built and tested against


# >>> Version & resource files
configure_file(${ROOT_DIR}/cmake/version.rc.in  ${BUILD_DIR}/version.rc  @ONLY)
configure_file(${ROOT_DIR}/cmake/Version.h.in   ${BUILD_DIR}/include/Version.h @ONLY)
configure_file(${ROOT_DIR}/cmake/resources.rc.in ${BUILD_DIR}/resources.rc @ONLY)
source_group(TREE ${BUILD_DIR} FILES ${BUILD_DIR}/include/Version.h ${BUILD_DIR}/resources.rc)

# >>> Sources
file(GLOB_RECURSE headers CONFIGURE_DEPENDS "${SOURCE_DIR}/*.h")
file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${SOURCE_DIR}/*.cpp")
file(GLOB_RECURSE inls    CONFIGURE_DEPENDS "${SOURCE_DIR}/*.inl")
# the other game's folder is left out: src/vr/ is VR only, src/flat/ flat only, src/core/ both
if(F4CF_RUNTIME STREQUAL "FLAT")
  list(FILTER headers EXCLUDE REGEX "^${SOURCE_DIR}/vr/")
  list(FILTER sources EXCLUDE REGEX "^${SOURCE_DIR}/vr/")
  list(FILTER inls    EXCLUDE REGEX "^${SOURCE_DIR}/vr/")
else()
  list(FILTER headers EXCLUDE REGEX "^${SOURCE_DIR}/flat/")
  list(FILTER sources EXCLUDE REGEX "^${SOURCE_DIR}/flat/")
  list(FILTER inls    EXCLUDE REGEX "^${SOURCE_DIR}/flat/")
endif()
source_group(TREE ${ROOT_DIR} FILES ${headers} ${sources} ${inls})

# >>> Resource files
# both games' builds embed the one config, whose keys of the other game they ignore
list(APPEND resource_files
  "${ROOT_DIR}/data/config/REBenchFO4.toml"
)
# NOTE: Additional resources added here

# >>> Target (DLL)
add_library(${PROJECT_NAME} SHARED
  ${headers}
  ${sources}
  ${inls}
  ${resource_files}
  ${BUILD_DIR}/include/Version.h
  ${BUILD_DIR}/version.rc
  ${BUILD_DIR}/resources.rc
  "${ROOT_DIR}/.clang-format"
  "${ROOT_DIR}/.editorconfig"
)
# a hook function per watch slot and shape: more sections than a plain object file holds
set_source_files_properties("${SOURCE_DIR}/core/re/Watch.cpp" PROPERTIES COMPILE_OPTIONS "/bigobj")

# >>> BenchBuild.h: the FO4-CommonLib commit a probe result records, and the repo's results/ folder the DLL writes them to.
# Written on every build (only when it changes), as the commit moves without a reconfigure; see cmake/bench-build.cmake
add_custom_target(bench_build
  COMMAND ${CMAKE_COMMAND}
          "-DCOMMONLIB_DIR=${F4VR_COMMON_FRAMEWORK_PATH_SELECTED}/external/FO4-CommonLib"
          "-DRESULTS_DIR=${ROOT_DIR}/results"
          "-DOUTPUT=${BUILD_DIR}/include/BenchBuild.h"
          -P "${ROOT_DIR}/cmake/bench-build.cmake"
  BYPRODUCTS "${BUILD_DIR}/include/BenchBuild.h"
  COMMENT "Recording the FO4-CommonLib commit in BenchBuild.h"
  VERBATIM
)
add_dependencies(${PROJECT_NAME} bench_build)

# >>> C++ standard & defs
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_definitions(${PROJECT_NAME} PRIVATE _UNICODE)

# >>> Includes
target_include_directories(${PROJECT_NAME}
  PRIVATE
    ${BUILD_DIR}/include
    ${SOURCE_DIR}
)

# >>> Dependencies
# Link only the framework; it re-exports CommonLibF4 and other usage requirements.
target_link_libraries(${PROJECT_NAME}
  PRIVATE
    F4CF::framework
)

# cpptrace via vcpkg
find_package(cpptrace CONFIG REQUIRED)
target_link_libraries(${PROJECT_NAME} PRIVATE cpptrace::cpptrace)

# >>> PCH
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)

# >>> Compile / Link options
target_compile_options(${PROJECT_NAME}
  PRIVATE
    /sdl # Enable Additional Security Checks
    /utf-8 # Set Source and Executable character sets to UTF-8
    /Zi # Debug Information Format

    /permissive- # Standards conformance

    /Zc:alignedNew # C++17 over-aligned allocation
    /Zc:auto # Deduce Variable Type
    /Zc:char8_t
    /Zc:__cplusplus # Enable updated __cplusplus macro
    /Zc:externC
    /Zc:externConstexpr # Enable extern constexpr variables
    /Zc:forScope # Force Conformance in for Loop Scope
    /Zc:hiddenFriend
    /Zc:implicitNoexcept # Implicit Exception Specifiers
    /Zc:lambda
    /Zc:noexceptTypes # C++17 noexcept rules
    /Zc:preprocessor # Enable preprocessor conformance mode
    /Zc:referenceBinding # Enforce reference binding rules
    /Zc:rvalueCast # Enforce type conversion rules
    /Zc:sizedDealloc # Enable Global Sized Deallocation Functions
    /Zc:strictStrings # Disable string literal type conversion
    /Zc:ternary # Enforce conditional operator rules
    /Zc:threadSafeInit # Thread-safe Local Static Initialization
    /Zc:tlsGuards
    /Zc:trigraphs # Trigraphs Substitution
    /Zc:wchar_t # wchar_t Is Native Type

    /external:anglebrackets
    /external:W0

    /W4 # Warning level
    # Tracy: the framework's profiling configuration, a Release build with the Tracy client
    "$<$<CONFIG:Release,Tracy>:/Zc:inline;/JMC-;/Ob3>"
)

target_link_options(${PROJECT_NAME}
  PRIVATE
    /WX # Treat Linker Warnings as Errors
    "$<$<CONFIG:DEBUG>:/INCREMENTAL;/OPT:NOREF;/OPT:NOICF>"
    "$<$<CONFIG:Release,Tracy>:/INCREMENTAL:NO;/OPT:REF;/OPT:ICF;/DEBUG:FULL>"
)

# >>> fix a warning with /Ob2 being overridden with /Ob3
string(REPLACE "/Ob2" "/Ob3" CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE}")
string(REPLACE "/Ob2" "/Ob3" CMAKE_CXX_FLAGS_TRACY "${CMAKE_CXX_FLAGS_TRACY}")

# >>> Copy the DLL into the game on each build, as CMakeUserPresets.json sets it (POST_BUILD_COPY_PLUGIN,
# COPY_PLUGIN_BASE_PATH, COPY_PLUGIN_CONFIGURATIONS), see external/FO4-CommonFramework/cmake/copy-to-game.cmake.
# The bench is never shipped: it has no game data of its own and no release package.
f4cf_copy_to_game(${PROJECT_NAME})

# >>> Unit tests (tests/), run with `ctest --test-dir build -C Release`. They need catch2 in vcpkg.json.
# See external/FO4-CommonFramework/docs/mod-tests.md
option(MOD_BUILD_TESTS "Build the mod's unit tests" ON)
if(MOD_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
