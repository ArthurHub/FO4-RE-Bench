// The VR: checked sweep, round 2, area havok: the animation graph's and the ragdoll driver's steps, which run only inside
// the graph's own update and physics step. A function-start hook on each counts the engine's calls while a settler of the
// probe's own lives and then lies dead, and checks the class of the object each call gets (RTTI).

#include <array>
#include <atomic>
#include <mutex>
#include <numbers>

#include "core/common/FunctionStartHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_havok
{
    namespace
    {
        constexpr std::uint32_t SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t SETTLER_FRAMES = 240;
        constexpr std::uint32_t ALIVE_FRAMES = 90;
        constexpr std::uint32_t DEAD_FRAMES = 180;
        constexpr std::uint32_t CHECKED_CALLS = 32;

        std::string classOf(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        /**
         * A watched function: its binding's relocation as FO4-CommonLib has it, a part of the class name the checked
         * argument must have, and its first whole instructions on 1.10.163, 1.10.984, 1.11.240 and VR (none RIP-relative,
         * each after 5 int3 bytes, so hot patched while the game runs).
         */
        struct GraphWatch
        {
            const char* binding;
            const char* expected;
            std::uintptr_t (*address)();
            std::array<const char*, 4> prologues;
        };

        const GraphWatch GRAPH_WATCHES[] = {
            { "BShkbAnimationGraph::BeforeWholePhysicsUpdate",
                "BShkbAnimationGraph",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1348502, 2256836) }.address();
                },
                { "4c8bdc49896b18", "4c8bdc49896b18", "4c8bdc49896b18", "4c8bdc49896b18" } },
            { "BShkbAnimationGraph::AfterWholePhysicsUpdate",
                "BShkbAnimationGraph",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1414229, 2256837) }.address();
                },
                { "4c8bdc49895b20", "4c8bdc49895b20", "4c8bdc49895b20", "4c8bdc49895b20" } },
            { "BShkbAnimationGraph::InterpPose",
                "BShkbAnimationGraph",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1273937, 2256850) }.address();
                },
                { "488bc448895818", "488bc448895820", "488bc448895820", "488bc448895818" } },
            { "BShkbAnimationGraph::UseContextEventQueue",
                "BShkbAnimationGraph",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(777324, 2256852) }.address();
                },
                { "405556574155", "405553564155", "405553564155", "405556574155" } },
            { "BShkbAnimationGraph::UpdateImpl",
                "BShkbAnimationGraph",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(800317, 2256858) }.address();
                },
                { "4c8bdc5357", "4c8bdc564156", "4c8bdc564156", "4c8bdc5357" } },
            { "hkbRagdollDriver::DriveToPose",
                "hkbRagdollDriver",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(993992, 2258034) }.address();
                },
                { "4c894c2420", "4c894c2420", "4c894c2420", "4c894c2420" } },
            { "hkbRagdollDriver::PostPhysics",
                "hkbRagdollDriver",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(560275, 2258035) }.address();
                },
                { "48895c2410", "48895c2410", "48895c2410", "48895c2410" } },
            { "hkbRagdollDriver::MapHighResPoseLocalToLowResPoseLocal",
                "hkbRagdollDriver",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1116532, 2258042) }.address();
                },
                { "48895c2418", "48895c2418", "48895c2418", "48895c2418" } },
            { "hkbRagdollDriver::InitRagdollPoseAndVelocity",
                "hkbRagdollDriver",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(370522, 2258044) }.address();
                },
                { "488bc448895820", "488bc448895820", "488bc448895820", "488bc448895820" } },
            { "hkbRagdollDriver::UpdateRagdollPoseWS",
                "hkbRagdollDriver",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(724141, 2258046) }.address();
                },
                { "488bc448895808", "488bc448895808", "488bc448895808", "488bc448895808" } },
            { "hkbRagdollUtils::DriveControllerToPose",
                "PhysicsInterface",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(660257, 2261030) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "hkbPhysicsUtils::ApplyHardKeyFrame",
                "PhysicsInterface",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(401475, 2261039) }.address();
                },
                { "488bc448895808", "488bc448895808", "488bc448895808", "488bc448895808" } },
            { "hkbLodUtils::MapRagdollPoseUsingPartialLocalPose",
                "hkaSkeletonMapper",
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(4969, 2261019) }.address();
                },
                { "488bc4554156", "4c8bdc554156", "4c8bdc554156", "488bc4554156" } },
        };
        constexpr std::size_t GRAPH_WATCH_COUNT = std::size(GRAPH_WATCHES);

        /**
         * What a watch saw: its calls, the calls whose object was checked, those of another class, and the hook.
         */
        struct GraphSeen
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> checked{ 0 };
            std::atomic<std::uint32_t> wrong{ 0 };
            std::uintptr_t original = 0;
            bool tried = false;
            bool written = false;
            std::string failure;
            std::mutex lock;
            std::string firstWrong;
        };

        std::array<GraphSeen, GRAPH_WATCH_COUNT>& graphSeen()
        {
            static std::array<GraphSeen, GRAPH_WATCH_COUNT> seen;
            return seen;
        }

        /**
         * Counts a call and checks the class of the first objects it gets. Runs on the animation and physics threads.
         */
        void noteGraphCall(const std::size_t a_index, const void* a_object)
        {
            auto& s = graphSeen()[a_index];
            ++s.calls;
            if (s.checked.fetch_add(1) >= CHECKED_CALLS) {
                return;
            }
            auto name = classOf(a_object);
            if (name.find(GRAPH_WATCHES[a_index].expected) == std::string::npos) {
                ++s.wrong;
                const std::scoped_lock guard(s.lock);
                if (s.firstWrong.empty()) {
                    s.firstWrong = std::move(name);
                }
            }
        }

        /**
         * The hook of watch I, with the function's own arguments (pointers and references as void*, floats as float, so
         * every register and stack slot passes on unchanged); K is the argument whose class is checked.
         */
        template <std::size_t I, std::size_t K, class... Args>
        void graphHooked(Args... a_args)
        {
            try {
                noteGraphCall(I, std::get<K>(std::tuple<Args...>(a_args...)));
            } catch (...) {
            }
            reinterpret_cast<void (*)(Args...)>(graphSeen()[I].original)(a_args...);
        }

        std::uintptr_t graphHook(const std::size_t a_index)
        {
            using P = void*;
            using C = const void*;
            switch (a_index) {
            case 0:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<0, 0, P, P>);
            case 1:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<1, 0, P, P, P>);
            case 2:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<2, 0, P, std::uint16_t, P>);
            case 3:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<3, 0, P, P, P>);
            case 4:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<4, 0, P, P>);
            case 5:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<5, 0, P, float, C, P>);
            case 6:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<6, 0, P, C, float, P>);
            case 7:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<7, 0, P, C, std::int32_t, P, std::int32_t>);
            case 8:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<8, 0, P, C, C, float>);
            case 9:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<9, 0, P, C, float>);
            case 10:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<10, 0, P, P, P, P, bool, float*, std::int32_t, float, P, std::int32_t, P, P>);
            case 11:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<11, 0, P, C, C, float, P>);
            case 12:
                return reinterpret_cast<std::uintptr_t>(&graphHooked<12, 2, C, P, C, P>);
            default:
                return 0;
            }
        }

        std::vector<std::uint8_t> fromHex(const std::string_view a_hex)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16)));
            }
            return bytes;
        }

        std::size_t runtimeIndex()
        {
            if (REL::Module::IsVR()) {
                return 3;
            }
            if (REL::Module::IsAE()) {
                return 2;
            }
            return REL::Module::IsNG() ? 1 : 0;
        }

        /**
         * Writes each watch's hook once a session, on the game thread; one not written keeps its failure. The hooks stay
         * and call on to the game's function.
         */
        void installGraphHooks()
        {
            for (std::size_t i = 0; i < GRAPH_WATCH_COUNT; ++i) {
                auto& s = graphSeen()[i];
                if (s.tried) {
                    continue;
                }
                s.tried = true;
                const auto& watch = GRAPH_WATCHES[i];
                const auto bytes = fromHex(watch.prologues[runtimeIndex()]);
                const auto hook = f4cf::common::writeFunctionStartHook(watch.address(), bytes, graphHook(i), s.original, watch.binding, f4cf::common::HookMoment::WhileRunning);
                s.written = hook.written();
                s.failure = hook.failure();
            }
        }

        void resetGraphSeen()
        {
            for (auto& s : graphSeen()) {
                s.calls = 0;
                s.checked = 0;
                s.wrong = 0;
                const std::scoped_lock guard(s.lock);
                s.firstWrong.clear();
            }
        }

        struct GraphRun
        {
            RE::ObjectRefHandle handle;
            RE::Actor* actor = nullptr;
            std::uint32_t waited = 0;
            std::uint32_t readyAt = 0;
            std::uint32_t killedAt = 0;
            std::array<std::uint32_t, GRAPH_WATCH_COUNT> aliveCalls{};
        };

        Step finishGraph(Context& ctx, GraphRun& a_run, Step a_outcome)
        {
            if (const auto reference = a_run.handle ? a_run.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            return a_outcome;
        }

        /**
         * Places the settler and hooks the watches, counts the calls while it lives and after it is killed, and answers
         * with every watch's counts. Fails on a hook not written, a call with an object of another class, or a graph
         * update never seen.
         */
        Step watchGraphSteps(Context& ctx, GraphRun& a_run)
        {
            if (ctx.step() == 0) {
                installGraphHooks();
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                a_run.handle = base ? f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>) : RE::ObjectRefHandle{};
                const auto reference = a_run.handle ? a_run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            if (a_run.readyAt == 0) {
                const auto reference = a_run.handle ? a_run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                a_run.actor = reference ? reference->As<RE::Actor>() : nullptr;
                const auto* process = a_run.actor ? a_run.actor->currentProcess : nullptr;
                if (process && process->high && process->middleHigh && a_run.actor->Get3D()) {
                    a_run.readyAt = ctx.step();
                    resetGraphSeen();
                    return Step::next();
                }
                return ++a_run.waited > SETTLER_FRAMES ? finishGraph(ctx, a_run, Step::fail("the settler's AI never ran")) : Step::next();
            }
            if (a_run.killedAt == 0) {
                if (ctx.step() < a_run.readyAt + ALIVE_FRAMES) {
                    return Step::next();
                }
                for (std::size_t i = 0; i < GRAPH_WATCH_COUNT; ++i) {
                    a_run.aliveCalls[i] = graphSeen()[i].calls.load();
                }
                a_run.actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0f, true, false);
                a_run.killedAt = ctx.step();
                return Step::next();
            }
            if (ctx.step() < a_run.killedAt + DEAD_FRAMES) {
                return Step::next();
            }
            std::string failure;
            for (std::size_t i = 0; i < GRAPH_WATCH_COUNT; ++i) {
                auto& s = graphSeen()[i];
                const auto calls = s.calls.load();
                std::string firstWrong;
                {
                    const std::scoped_lock guard(s.lock);
                    firstWrong = s.firstWrong;
                }
                ctx.note(GRAPH_WATCHES[i].binding,
                    s.written ? std::format("{} calls alive, {} dead; {} of {} checked of another class{}",
                                    a_run.aliveCalls[i],
                                    calls - a_run.aliveCalls[i],
                                    s.wrong.load(),
                                    (std::min)(calls, CHECKED_CALLS),
                                    firstWrong.empty() ? "" : std::format(" (first {})", firstWrong))
                              : std::format("not hooked: {}", s.failure));
                if (failure.empty() && !s.written) {
                    failure = std::format("{} wasn't hooked", GRAPH_WATCHES[i].binding);
                } else if (failure.empty() && s.wrong > 0) {
                    failure = std::format("{} gets a {}, not a {}", GRAPH_WATCHES[i].binding, firstWrong, GRAPH_WATCHES[i].expected);
                }
            }
            if (failure.empty() && graphSeen()[4].calls == 0) {
                failure = "no animation graph update was seen";
            }
            return finishGraph(ctx, a_run, failure.empty() ? Step::pass() : Step::fail(failure));
        }
    }

    // The graph's and the ragdoll driver's steps, seen from inside while a settler lives and dies
    REBENCH_PROBE("Sweep", "havok-graph-steps", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = SETTLER_FRAMES + ALIVE_FRAMES + DEAD_FRAMES + 60,
            .description = "function-start hooks on BShkbAnimationGraph's update steps and hkbRagdollDriver's and its utilities' steps count the engine's calls while a "
                           "settler lives and lies dead; each call's object is of the class the binding names. A binding counts as proven where its notes show calls",
        },
        [](Context& ctx) -> Step {
            return watchGraphSteps(ctx, ctx.state<GraphRun>());
        });
}
