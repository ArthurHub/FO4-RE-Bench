#pragma once

// What the D probes share: RTTI names, installing a set of watches, and judging what a watch recorded.

#include <Windows.h>

#include <array>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "REL/Guarded.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::d_common
{
    /**
     * The module an address lies in: "game" for the exe, else the DLL's file name ("no module" outside any).
     */
    inline std::string moduleOf(const void* a_address)
    {
        HMODULE module = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(a_address), &module) || !module) {
            return "no module";
        }
        if (module == GetModuleHandleW(nullptr)) {
            return "game";
        }
        std::array<wchar_t, MAX_PATH> path{};
        GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
        return std::filesystem::path(path.data()).filename().string();
    }

    /**
     * The class an object's vtable names by RTTI, "no object" for null and "?" where it has no RTTI.
     */
    inline std::string className(const void* a_object)
    {
        if (!a_object) {
            return "no object";
        }
        const auto rtti = re::rttiName(a_object);
        return rtti ? rtti->name : "?";
    }

    /**
     * Whether an object's vtable pointer is null: an object of zeroed memory that another probe made for a call of its own.
     */
    inline bool isBlank(const void* a_object)
    {
        const auto vtable = a_object ? REL::guarded_read<std::uintptr_t>(a_object) : std::nullopt;
        return vtable && *vtable == 0;
    }

    /**
     * What a watch's judge answers for a call on a blank object: neither right nor wrong, since a wrong argument that leads to zeroed
     * memory looks the same.
     */
    inline constexpr std::string_view BLANK = "a blank object";

    /**
     * A watched function's note: its calls, how many were on blank objects, and "not judged" where every judged one was.
     */
    inline std::string callsNote(const std::uint64_t a_calls, const std::uint32_t a_held, const std::uint32_t a_blank)
    {
        if (a_blank == 0) {
            return std::format("{} calls", a_calls);
        }
        return std::format("{}{} calls, {} judged ones on a blank object", a_held == 0 ? "not judged: " : "", a_calls, a_blank);
    }

    /**
     * The movie of an open menu, the HUD's where it has one (VR's HUD has none: its parts are menus of their own); null for none.
     */
    inline RE::Scaleform::GFx::Movie* anyMovie()
    {
        auto* ui = RE::UI::GetSingleton();
        for (const char* name : { "HUDMenu", "WSHMDHUDInfo", "WSPrimaryWandHUD", "ButtonBarMenu", "CursorMenu" }) {
            const auto menu = ui->GetMenuOpen(name) ? ui->GetMenu(name) : nullptr;
            if (menu && menu->uiMovie && menu->uiMovie->asMovieRoot) {
                return menu->uiMovie.get();
            }
        }
        return nullptr;
    }

    /**
     * Turns the game's two subtitle settings on, and puts the user's own back when it ends.
     */
    class SubtitlesOn
    {
    public:
        SubtitlesOn()
        {
            for (std::size_t i = 0; i < _settings.size(); ++i) {
                _settings[i] = RE::GetINISetting(NAMES[i]);
                if (_settings[i]) {
                    _before[i] = _settings[i]->GetBinary();
                    _settings[i]->SetBinary(true);
                }
            }
        }

        SubtitlesOn(const SubtitlesOn&) = delete;
        SubtitlesOn& operator=(const SubtitlesOn&) = delete;

        ~SubtitlesOn()
        {
            for (std::size_t i = 0; i < _settings.size(); ++i) {
                if (_settings[i]) {
                    _settings[i]->SetBinary(_before[i]);
                }
            }
        }

    private:
        static constexpr std::array NAMES{ "bGeneralSubtitles:Interface", "bDialogueSubtitles:Interface" };
        std::array<RE::Setting*, NAMES.size()> _settings{};
        std::array<bool, NAMES.size()> _before{};
    };

    /**
     * Deletes a file the probe wrote, then its folder if that is left empty (under MO2 both land in the overwrite folder).
     */
    inline void removeProbeFile(const std::filesystem::path& a_file)
    {
        std::error_code error;
        std::filesystem::remove(a_file, error);
        std::filesystem::remove(a_file.parent_path(), error);
    }

    /**
     * Deletes a probe's file (and its emptied folder) when the step returns, whichever way it returns. Declare it before
     * the streams that read the file: an open file can't be deleted.
     */
    struct RemoveOnExit
    {
        std::filesystem::path file;

        explicit RemoveOnExit(std::filesystem::path a_file)
            : file(std::move(a_file))
        {}

        RemoveOnExit(const RemoveOnExit&) = delete;
        RemoveOnExit& operator=(const RemoveOnExit&) = delete;

        ~RemoveOnExit()
        {
            removeProbeFile(file);
        }
    };

    /**
     * Every E8 call of a_target in the exe's code, those another watch of the bench is on already with them: a hook there chains. For a
     * function whose first instructions can't take a hook (a test and a short jump), the watch goes on all its calls instead.
     */
    inline std::vector<std::uintptr_t> callsOf(const std::uintptr_t a_target)
    {
        std::vector<std::uintptr_t> found;
        const auto text = REL::Module::get().segment(REL::Segment::text);
        const auto* bytes = reinterpret_cast<const std::uint8_t*>(text.address());
        for (std::size_t i = 0; i + 5 <= text.size(); ++i) {
            if (bytes[i] != 0xE8) {
                continue;
            }
            std::int32_t rel;
            std::memcpy(&rel, bytes + i + 1, 4);
            const auto site = text.address() + i;
            const auto target = site + 5 + static_cast<std::intptr_t>(rel);
            const bool isInCode = target >= text.address() && target < text.address() + text.size();
            if (target == a_target || (!isInCode && re::chainedTarget(site) == a_target)) {
                found.push_back(site);
            }
        }
        return found;
    }

    /**
     * Installs each spec's watch (game thread, or plugin load with a_atLoad) and gives them in the same order; a watch
     * that could not be written is noted with its failure.
     */
    inline std::vector<re::Watch*> installAll(Context& ctx, const std::vector<re::WatchSpec>& a_specs, const bool a_atLoad = false)
    {
        std::vector<re::Watch*> watches;
        for (const auto& spec : a_specs) {
            auto& watch = re::installWatch(spec, a_atLoad);
            if (!watch.written()) {
                ctx.note(std::string(spec.binding), "no hook: " + watch.failure());
            }
            watches.push_back(&watch);
        }
        return watches;
    }

    /**
     * Installs a_specs at plugin load, where no probe context exists: failures are logged.
     */
    inline void installAtLoad(const std::vector<re::WatchSpec>& a_specs)
    {
        for (const auto& spec : a_specs) {
            if (auto& watch = re::installWatch(spec, true); !watch.written()) {
                logger::warn("REBench load watch {}: {}", spec.binding, watch.failure());
            }
        }
    }

    /**
     * Judges one watch: it must have seen a call, and every recent call must satisfy a_holds (which answers why not, or
     * nothing). Notes the count; answers the first failure.
     */
    inline std::optional<std::string> judge(Context& ctx, const re::WatchSpec& a_spec, const re::Watch& a_watch,
        const std::function<std::optional<std::string>(const re::WatchCall&)>& a_holds)
    {
        const auto binding = std::string(a_spec.binding);
        if (!a_watch.written()) {
            return binding + ": no hook (" + a_watch.failure() + ")";
        }
        const auto calls = a_watch.recent();
        ctx.note(binding, std::format("{} calls", a_watch.calls()));
        if (calls.empty()) {
            return binding + ": the engine never called it";
        }
        for (const auto& call : calls) {
            if (const auto why = a_holds(call)) {
                return binding + ": " + *why;
            }
        }
        return std::nullopt;
    }

    /**
     * As judge, for a probe that watches many bindings: one the engine didn't call is noted ("0 calls") and not
     * judged, so the probe passes on what it saw. Only a binding with calls in its note was checked.
     */
    inline std::optional<std::string> judgeSeen(Context& ctx, const re::WatchSpec& a_spec, const re::Watch& a_watch,
        const std::function<std::optional<std::string>(const re::WatchCall&)>& a_holds)
    {
        if (a_watch.written() && a_watch.calls() == 0) {
            ctx.note(std::string(a_spec.binding), "0 calls");
            return std::nullopt;
        }
        return judge(ctx, a_spec, a_watch, a_holds);
    }

    /**
     * A check that a call's argument a_index is a_want (`this` is 0).
     */
    inline std::function<std::optional<std::string>(const re::WatchCall&)> argIs(const std::size_t a_index, const void* a_want, const char* a_what)
    {
        return [=](const re::WatchCall& a_call) -> std::optional<std::string> {
            if (a_call.args[a_index] != reinterpret_cast<std::uint64_t>(a_want)) {
                return std::format("argument {} is {:#x}, not {} ({:p})", a_index, a_call.args[a_index], a_what, a_want);
            }
            return std::nullopt;
        };
    }

    /**
     * A check that a call's argument a_index points at an object of RTTI class a_class.
     */
    inline std::function<std::optional<std::string>(const re::WatchCall&)> argClass(const std::size_t a_index, std::string a_class)
    {
        return [=](const re::WatchCall& a_call) -> std::optional<std::string> {
            const auto name = className(reinterpret_cast<const void*>(a_call.args[a_index]));
            if (name != a_class) {
                return std::format("argument {} is a {}, not a {}", a_index, name, a_class);
            }
            return std::nullopt;
        };
    }

    using CallKey = std::tuple<std::uint32_t, std::uint64_t, std::uint64_t, std::uint64_t>;

    /**
     * What a watch's after-check kept of each call, by the call's thread, frame and first two arguments: the last 4096
     * calls of each watch (a load-time watch may see a million).
     */
    struct KeptTexts
    {
        std::map<CallKey, std::string> texts;
        // the keys in the order kept: the oldest goes when the map is full, so the last calls are always there
        std::deque<CallKey> order;
    };

    inline std::mutex& keptLock()
    {
        static std::mutex lock;
        return lock;
    }

    inline std::map<const void*, KeptTexts>& keptTexts()
    {
        static std::map<const void*, KeptTexts> kept;
        return kept;
    }

    inline CallKey callKey(const re::WatchCall& a_call)
    {
        return { a_call.thread, a_call.frame, a_call.args[0], a_call.args[1] };
    }

    /**
     * Has a_watch keep a_read's text of each call, read while the call runs: a string or object a recorded argument
     * points at is often gone once the call returned (a load's file name, a console's editor ID), so a later step
     * must not read it through the record.
     */
    inline void keepText(re::Watch& a_watch, std::function<std::string(const re::WatchCall&)> a_read)
    {
        const void* owner = &a_watch;
        a_watch.setAfter([owner, read = std::move(a_read)](const re::WatchCall& a_call) {
            auto text = read(a_call);
            const std::scoped_lock lock(keptLock());
            auto& kept = keptTexts()[owner];
            const auto key = callKey(a_call);
            if (kept.texts.insert_or_assign(key, std::move(text)).second) {
                kept.order.push_back(key);
            }
            if (kept.order.size() > 4096) {
                kept.texts.erase(kept.order.front());
                kept.order.pop_front();
            }
        });
    }

    /**
     * Keeps the C string argument a_index of each call (keepText).
     */
    inline void keepStringArg(re::Watch& a_watch, const std::size_t a_index)
    {
        keepText(a_watch, [a_index](const re::WatchCall& a_call) {
            const auto* text = reinterpret_cast<const char*>(a_call.args[a_index]);
            return std::string(text ? text : "null");
        });
    }

    /**
     * The text keepText kept of a_call, or "(not kept)".
     */
    inline std::string keptText(const re::WatchCall& a_call)
    {
        const std::scoped_lock lock(keptLock());
        for (const auto& [owner, kept] : keptTexts()) {
            if (const auto found = kept.texts.find(callKey(a_call)); found != kept.texts.end()) {
                return found->second;
            }
        }
        return "(not kept)";
    }

    /**
     * The text a_watch's keepText kept of a_call, or "(not kept)". For watches whose calls can share a key: a function
     * the engine calls right after another with the same first two arguments, in the same frame.
     */
    inline std::string keptText(const re::Watch& a_watch, const re::WatchCall& a_call)
    {
        const std::scoped_lock lock(keptLock());
        const auto kept = keptTexts().find(&a_watch);
        if (kept == keptTexts().end()) {
            return "(not kept)";
        }
        const auto found = kept->second.texts.find(callKey(a_call));
        return found != kept->second.texts.end() ? found->second : "(not kept)";
    }

    /**
     * A settler (WorkshopNPC, 0x20593), or someone else, of the probe's own, placed 250 units ahead of the player; an empty handle when
     * none was placed. removeSettler deletes it again: a settler left behind fights in later probes' alarms.
     */
    inline RE::ObjectRefHandle placeSettler(Context& ctx, const RE::TESFormID a_base = 0x20593)
    {
        auto* base = RE::TESForm::GetFormByID(a_base);
        auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!object || !player) {
            return {};
        }
        auto position = player->data.location;
        position.x += std::sin(player->data.angle.z) * 250.0F;
        position.y += std::cos(player->data.angle.z) * 250.0F;
        const auto handle = f4cf::game::placeInWorld(*object, position, player->data.angle.z + std::numbers::pi_v<float>);
        if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
            ctx.ownRef(reference->GetFormID());
        }
        return handle;
    }

    inline void removeSettler(Context& ctx, RE::ObjectRefHandle& a_handle)
    {
        if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
        }
        a_handle = {};
    }

    // a raider, who fights a settler; a settler doesn't fight another
    inline constexpr RE::TESFormID RAIDER = 0x1846DB;

    /**
     * Gives an actor so much health that he outlives a probe's fight, and says what he had.
     */
    inline float toughen(RE::Actor& a_actor, const float a_health = 5000.0F)
    {
        auto& health = *RE::ActorValue::GetSingleton()->health;
        const float before = a_actor.GetBaseActorValue(health);
        a_actor.SetBaseActorValue(health, a_health);
        return before;
    }

    /**
     * Every failure of a_checks joined, or nothing when all held.
     */
    inline std::optional<std::string> firstOf(const std::vector<std::optional<std::string>>& a_checks)
    {
        for (const auto& check : a_checks) {
            if (check) {
                return check;
            }
        }
        return std::nullopt;
    }
}
