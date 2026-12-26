// Round 16a (r16a), types: a tour that widens R15/types-alloc-trace. That probe reads each kept block's vtable once,
// after the run, so an object freed before then (a task, a pathing search, a combat behaviour node) is lost; this one
// classifies every allocation one frame after it was made, while it drives the engine through combat, menus and an
// exterior cell. Generated from the exes (the target table is AllocTargets.h).

#include <algorithm>
#include <atomic>
#include <cmath>
#include <format>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <unordered_map>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/AllocTargets.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r16a_types
{
    namespace
    {
        using namespace d_common;

        using namespace alloc_targets;

        struct Entry
        {
            std::uintptr_t block;
            std::uint64_t size;
            std::uint64_t frame;
            // the allocation's number + 1, stored last: the drain stops at an entry another thread hasn't finished writing
            std::atomic<std::uint64_t> sequence;
        };

        // a ring of 4M allocations (96 MiB, not the game's heap) drained each frame; what the drain can't keep up with is counted
        constexpr std::size_t ENTRIES = std::size_t{ 1 } << 22;
        constexpr std::uint64_t MAX_SIZE = 0x2000;
        std::unique_ptr<Entry[]> g_ring;
        std::atomic<std::uint64_t> g_written{ 0 };
        std::atomic<std::uint64_t> g_read{ 0 };
        std::atomic<std::uint64_t> g_dropped{ 0 };
        std::atomic<bool> g_on{ false };

        re::WatchSpec allocateSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(652767, 2267872) };
            return { .binding = "MemoryManager::Allocate", .function = at.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        /**
         * Queues one allocation with the frame it came in. Any thread, after Allocate returns: no lock, no game allocation.
         */
        void enqueue(const re::WatchCall& call)
        {
            const auto size = call.args[1];
            if (!g_on.load(std::memory_order_relaxed) || !call.result || size < 8 || size > MAX_SIZE) {
                return;
            }
            const auto n = g_written.fetch_add(1, std::memory_order_relaxed);
            if (n - g_read.load(std::memory_order_relaxed) >= ENTRIES) {
                g_dropped.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            auto& entry = g_ring[n % ENTRIES];
            entry.block = call.result;
            entry.size = size;
            entry.frame = call.frame;
            entry.sequence.store(n + 1, std::memory_order_release);
        }

        std::string innerName(const std::uintptr_t block)
        {
            const auto name = re::rttiName(reinterpret_cast<const void*>(block));
            if (!name || name->decorated.size() < 6) {
                return {};
            }
            return name->decorated.substr(4, name->decorated.size() - 6);
        }

        enum class Phase : std::uint8_t
        {
            Start,
            Spawn,
            Fight,
            Clear,
            Menus,
            Exterior,
            Report,
        };

        struct State
        {
            Phase phase = Phase::Start;
            std::uint32_t since = 0;
            std::unordered_map<std::uintptr_t, std::string> byVtable;
            std::map<std::string, std::map<std::uint64_t, int>, std::less<>> seen;
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle hostile;
            std::size_t menu = 0;
            bool menuShown = false;
            bool cocSent = false;
        };

        /**
         * Classifies the queued allocations at least one frame old: the block's vtable (in the game's image) by RTTI,
         * counted per class and size. A block whose object is gone or not yet built is skipped.
         */
        void drain(State& a_state)
        {
            const auto now = re::frameCount();
            const auto base = REL::Module::get().base();
            auto read = g_read.load();
            const auto written = (std::min)(g_written.load(), read + ENTRIES);
            std::size_t done = 0;
            for (; read < written && done < 400000; ++read, ++done) {
                const auto& entry = g_ring[read % ENTRIES];
                if (entry.sequence.load(std::memory_order_acquire) != read + 1 || entry.frame + 1 > now) {
                    break;
                }
                const auto vtable = REL::guarded_read<std::uintptr_t>(entry.block);
                if (!vtable || *vtable < base || *vtable >= base + 0x8000000) {
                    continue;
                }
                auto it = a_state.byVtable.find(*vtable);
                if (it == a_state.byVtable.end()) {
                    it = a_state.byVtable.emplace(*vtable, innerName(entry.block)).first;
                }
                if (!it->second.empty()) {
                    ++a_state.seen[it->second][entry.size];
                }
            }
            g_read.store(read);
        }

        /**
         * A non-unique, non-essential actor of a_race (by editor ID) from the loaded NPC_ forms, as S20 finds its radroach.
         */
        RE::TESNPC* findNpcOfRace(const std::string_view a_race)
        {
            const auto& bases = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>();
            const auto base = std::ranges::find_if(bases, [a_race](const RE::TESNPC* npc) {
                const auto* race = npc->GetFormRace();
                return race && race->formEditorID == a_race && !npc->IsUnique() && !npc->IsEssential() && !npc->IsProtected();
            });
            return base != bases.end() ? *base : nullptr;
        }

        RE::ObjectRefHandle placeAhead(Context& ctx, RE::TESBoundObject& a_object, const float a_distance)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto position = player->data.location;
            position.x += std::sin(player->data.angle.z) * a_distance;
            position.y += std::cos(player->data.angle.z) * a_distance;
            const auto handle = f4cf::game::placeInWorld(a_object, position, player->data.angle.z + std::numbers::pi_v<float>);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void removeOwn(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        // menus the tour opens and closes, each for 90 frames (the flat Pip-Boy, the VR wrist Pip-Boy, pause, console)
        constexpr std::array MENUS{ "PipboyMenu", "PauseMenu", "Console" };

        Step report(Context& ctx, State& a_state)
        {
            const auto rt = re::runtimeIndex();
            int found = 0;
            for (const auto& target : TARGETS) {
                const auto window = target.windows[rt];
                const auto t = a_state.seen.find(target.inner);
                if (!window.lo || t == a_state.seen.end()) {
                    continue;
                }
                std::string sizes;
                for (const auto& [size, count] : t->second) {
                    sizes += std::format("{}0x{:X} x{}{}", sizes.empty() ? "" : ", ", size, count, size < window.lo || size > window.hi ? " (outside the static window)" : "");
                }
                ctx.note(std::string(target.inner), sizes);
                ++found;
            }
            std::string problem;
            // a block freed and reused for another object before the one-frame read is classified as that object: each class
            // shows a spread of sizes, so a control is judged by its most frequent size
            for (const auto& control : CONTROLS) {
                if (const auto c = a_state.seen.find(control.inner); c != a_state.seen.end()) {
                    const auto top = std::ranges::max_element(c->second, {}, [](const auto& a_pair) {
                        return a_pair.second;
                    });
                    ctx.note(std::format("control {}", control.inner), std::format("most often 0x{:X} x{} (CL 0x{:X})", top->first, top->second, control.size));
                    if (top->first != control.size) {
                        problem += std::format("control {} most often allocated 0x{:X} x{} (CL 0x{:X}); ", control.inner, top->first, top->second, control.size);
                    }
                }
            }
            ctx.note("allocations queued / dropped", std::format("{} / {}", g_written.load(), g_dropped.load()));
            ctx.note("classes seen", std::to_string(a_state.seen.size()));
            if (!problem.empty()) {
                return Step::fail(problem);
            }
            return Step::pass(std::format("{} of {} pending classes seen allocated during the tour", found, std::size(TARGETS)));
        }

        Step tourStep(Context& ctx)
        {
            auto& s = ctx.state<State>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (s.phase != Phase::Start) {
                drain(s);
            }
            const auto elapsed = ctx.frame() - s.since;
            const auto next = [&](const Phase a_phase) {
                s.phase = a_phase;
                s.since = ctx.frame();
                return Step::next();
            };
            switch (s.phase) {
            case Phase::Start: {
                if (!g_ring) {
                    g_ring = std::make_unique<Entry[]>(ENTRIES);
                }
                auto& watch = re::installWatch(allocateSpec());
                if (!watch.written()) {
                    return Step::skip("Allocate's hook isn't written (Buffout 4 / Addictol replace MemoryManager: run with it off): " + watch.failure());
                }
                // R15/types-alloc-trace's load-time keeper (if armed) stops here: run it before the tour in a session
                watch.setAfter(enqueue);
                g_read = g_written.load();
                g_on = true;
                return next(Phase::Spawn);
            }
            case Phase::Spawn: {
                auto* roach = findNpcOfRace("RadRoachRace");
                if (roach) {
                    s.hostile = placeAhead(ctx, *roach, 600.0F);
                }
                s.settler = placeSettler(ctx);
                ctx.note("spawned", std::format("radroach {}, settler {}", static_cast<bool>(s.hostile), static_cast<bool>(s.settler)));
                return next(Phase::Fight);
            }
            case Phase::Fight: {
                // the radroach and the settler fight once both have 3D: combat behaviour trees, pathing searches, hits
                auto hostile = s.hostile ? s.hostile.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto settler = s.settler ? s.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* roach = hostile ? hostile->As<RE::Actor>() : nullptr;
                auto* npc = settler ? settler->As<RE::Actor>() : nullptr;
                if (roach && npc && elapsed % 120 == 30 && roach->Get3D() && npc->Get3D()) {
                    roach->StartCombat(npc);
                    npc->StartCombat(roach);
                }
                return elapsed < 1200 ? Step::next() : next(Phase::Clear);
            }
            case Phase::Clear:
                removeOwn(ctx, s.hostile);
                removeSettler(ctx, s.settler);
                return next(Phase::Menus);
            case Phase::Menus: {
                if (s.menu >= MENUS.size()) {
                    return next(Phase::Exterior);
                }
                const std::string name = MENUS[s.menu];
                if (!s.menuShown) {
                    if (const auto why = re::showMenu(name)) {
                        ctx.note(name, "not opened: " + *why);
                        ++s.menu;
                        return Step::next();
                    }
                    s.menuShown = true;
                    s.since = ctx.frame();
                    return Step::next();
                }
                // closed again, and waited for: flat's Pip-Boy ignores a plain hide, its manager lowers it
                const bool open = RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(name.c_str()));
                if (open && elapsed >= 90 && (elapsed - 90) % 60 == 0) {
#ifndef ENABLE_FALLOUT_VR
                    if (name == RE::PipboyMenu::MENU_NAME) {
                        RE::PipboyManager::GetSingleton()->PlayPipboyCloseAnim(true);
                    } else
#endif
                    {
                        RE::UIMessageQueue::GetSingleton()->AddMessage(name, RE::UI_MESSAGE_TYPE::kHide);
                    }
                }
                if (elapsed < 150 || (open && elapsed < 600)) {
                    return Step::next();
                }
                if (open) {
                    g_on = false;
                    return Step::fail(name + " didn't close");
                }
                s.menuShown = false;
                ++s.menu;
                return Step::next();
            }
            case Phase::Exterior: {
                // an exterior cell's precombined geometry, decals, LOD, grass, lens flares and weather particles
                if (!s.cocSent) {
                    s.cocSent = true;
                    s.since = ctx.frame();
                    RE::Console::ExecuteCommand("coc SanctuaryExt");
                    return Step::next();
                }
                const auto* cell = player ? player->GetParentCell() : nullptr;
                const bool loading = RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
                if ((loading || !cell || cell->IsInterior()) && elapsed < 6000) {
                    return Step::next();
                }
                return elapsed < 2400 ? Step::next() : next(Phase::Report);
            }
            case Phase::Report:
                g_on = false;
                drain(s);
                return report(ctx, s);
            }
            return Step::fail("unknown phase");
        }
    }

    REBENCH_PROBE("R16a", "types-alloc-tour", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "MemoryManager::Allocate watched while the probe fights a radroach against a settler of its own, opens the Pip-Boy, pause "
                           "and console, then goes to SanctuaryExt: each allocation is classified by RTTI one frame after it was made (objects freed "
                           "before R15/types-alloc-trace's end-of-run read are caught), sizes per pending class noted, CL-tested controls judged. Needs "
                           "MemoryManager replacement off (Buffout 4 MemoryManager=false / Addictol bMemoryManager=false); leaves the player in "
                           "SanctuaryExt",
        },
        tourStep);
}
