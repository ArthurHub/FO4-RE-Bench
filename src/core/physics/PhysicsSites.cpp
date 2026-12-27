#include "core/physics/PhysicsSites.h"

#include <Windows.h>

#include <array>
#include <cstring>
#include <optional>
#include <span>

#include "core/common/CallSiteHook.h"

namespace
{
    /**
     * bhkWorld::SetDeltaTime as a runtime's unpatched exe has it: its length, and the FNV-1a hash of the bytes after the
     * first instructions.
     */
    struct Body
    {
        std::array<std::uint16_t, 3> version;
        std::size_t length;
        std::uint64_t hash;
    };

    constexpr std::array<Body, 4> BODIES{ {
        { { 1, 2, 72 }, 0x1F8, 0x7544583686EDBEFA },
        { { 1, 10, 163 }, 0x1F8, 0x5F78C4E09532C9E2 },
        { { 1, 10, 984 }, 0x1D8, 0xF3376BE892F5C0AA },
        { { 1, 11, 240 }, 0x1D8, 0x2C566CFD5C7E3650 },
    } };

    // mov [rsp+10], rbx; push rdi; sub rsp, 40: the same on every runtime
    constexpr std::array<std::uint8_t, 10> FIRST_BYTES{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x40 };

    std::uint64_t hashOf(const std::span<const std::uint8_t> bytes)
    {
        std::uint64_t hash = 0xCBF29CE484222325;
        for (const auto byte : bytes) {
            hash = (hash ^ byte) * 0x100000001B3;
        }
        return hash;
    }

    /**
     * The module whose code is at an address, or nothing for memory that isn't code, or is the game's.
     */
    std::optional<std::string> foreignOwner(const std::uintptr_t target)
    {
        MEMORY_BASIC_INFORMATION memory{};
        constexpr DWORD CODE = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
        if (!VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) || memory.State != MEM_COMMIT || (memory.Protect & CODE) == 0) {
            return std::nullopt;
        }
        if (memory.AllocationBase == GetModuleHandleW(nullptr)) {
            return std::nullopt;
        }
        return f4cf::common::describeHookOwner(target);
    }

    /**
     * The mods known to set the physics' step that are loaded, for a patch that doesn't tell whose it is.
     */
    std::string knownModLoaded()
    {
        struct Known
        {
            const wchar_t* file;
            const char* name;
        };

        constexpr std::array<Known, 3> KNOWN{ {
            { L"HighFPSPhysicsFix.dll", "High FPS Physics Fix" },
            { L"HighFPSPhysicsFixVR.dll", "High FPS Physics Fix" },
            { L"ROCK.dll", "ROCK" },
        } };
        std::string names;
        for (const auto& known : KNOWN) {
            if (GetModuleHandleW(known.file)) {
                names += (names.empty() ? "" : " or ") + std::string(known.name);
            }
        }
        return names.empty() ? "a mod that isn't known" : names + " (it is loaded)";
    }

    /**
     * Whose code a changed function jumps to: the first jump or call in it that leaves the game. A mod that wrote numbers
     * or instructions in place has none, and is named by what is loaded.
     */
    std::string ownerOfPatch(const std::span<const std::uint8_t> code)
    {
        for (std::size_t i = 0; i + 14 <= code.size(); ++i) {
            const auto* at = code.data() + i;
            std::uintptr_t target = 0;
            if (at[0] == 0xE8 || at[0] == 0xE9) {
                std::int32_t distance = 0;
                std::memcpy(&distance, at + 1, sizeof(distance));
                target = reinterpret_cast<std::uintptr_t>(at) + 5 + static_cast<std::intptr_t>(distance);
            } else if (at[0] == 0xFF && at[1] == 0x25 && at[2] == 0 && at[3] == 0 && at[4] == 0 && at[5] == 0) {
                std::memcpy(&target, at + 6, sizeof(target));
            } else {
                continue;
            }
            if (const auto owner = foreignOwner(target)) {
                return owner->starts_with("memory") ? knownModLoaded() : *owner;
            }
        }
        return knownModLoaded();
    }

    /**
     * Who redirected a call, or an empty text when it is the game's own or this mod's.
     */
    std::string redirectedBy(const RE::HookSites::CallSite& site)
    {
        if (site.Verify()) {
            return {};
        }
        const auto state = f4cf::common::inspectCallSite(site.address(), site.callee(), "Physics prototype");
        if (state.state != f4cf::common::CallSiteState::AlreadyHooked) {
            return knownModLoaded();
        }
        HMODULE own = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&redirectedBy), &own);
        std::array<char, MAX_PATH> path{};
        const std::string_view file(path.data(), GetModuleFileNameA(own, path.data(), static_cast<DWORD>(path.size())));
        const auto owner = f4cf::common::describeHookOwner(state.target);
        if (file.ends_with(owner)) {
            return {};
        }
        return owner.starts_with("memory") ? knownModLoaded() : owner;
    }
}

namespace re_bench::physics
{
    /**
     * Who else changes the time and number of the physics' steps, by name, or an empty text: the call of
     * bhkWorld::SetDeltaTime in the main loop, then the function's first bytes and all of its body. On a flat version whose
     * body isn't known, the two places in it that mods are known to patch stand for the rest. A mod's hook of the call
     * counts as well, even one that calls on: which of the two would have the last word depends on the load order.
     */
    std::string stepTimeChangedBy()
    {
        if (auto owner = redirectedBy(RE::HookSites::UpdateTimerSetDeltaTime); !owner.empty()) {
            return owner;
        }
        const auto* start = reinterpret_cast<const std::uint8_t*>(RE::HookSites::UpdateTimerSetDeltaTime.callee());
        const auto version = REL::Module::get().version();
        for (const auto& body : BODIES) {
            if (version[0] != body.version[0] || version[1] != body.version[1] || version[2] != body.version[2]) {
                continue;
            }
            const std::span code{ start, body.length };
            const bool isGames = std::memcmp(start, FIRST_BYTES.data(), FIRST_BYTES.size()) == 0 && hashOf(code.subspan(FIRST_BYTES.size())) == body.hash;
            return isGames ? std::string() : ownerOfPatch(code);
        }
        constexpr std::size_t SHORTEST = 0x1D8;
        const bool isGames =
            std::memcmp(start, FIRST_BYTES.data(), FIRST_BYTES.size()) == 0 && RE::HookSites::HavokTimeStepClamp.Verify() && RE::HookSites::HavokSubstepCount.Verify();
        return isGames ? std::string() : ownerOfPatch({ start, SHORTEST });
    }

    /**
     * Who else changes where moving bodies are shown, by name, or an empty text.
     */
    std::string shownPlaceChangedBy()
    {
        auto owner = redirectedBy(SHOWN_PLACE_OF_NODE);
        return owner.empty() ? redirectedBy(SHOWN_PLACE_OF_OTHER) : owner;
    }
}
