// Round 23 (r23), hooks: the sites mods redirect or patch in the frame's actor updates and in the actors' and the player's
// functions, and the functions the engine runs once a frame or once an actor, each watched with the thread it runs on.

#include <algorithm>
#include <array>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r23_hooks
{
    namespace
    {
        using namespace d_common;
        using Why = std::optional<std::string>;
        namespace Sites = RE::HookSites;

        struct NamedSite
        {
            const char* name;
            Sites::CallSite site;
            re::WatchShape shape = re::WatchShape::Ints;
        };

        // the calls gameplay mods patch
        const std::array GAMEPLAY_CALLS = std::to_array<NamedSite>({
            { "ActorUpdatesRunActorUpdates", Sites::ActorUpdatesRunActorUpdates, re::WatchShape::ThisFloatInts },
            { "OnIdlePlayerSceneGraph", Sites::OnIdlePlayerSceneGraph },
            { "ActorAnimSceneGraph", Sites::ActorAnimSceneGraph },
            { "SequencePositionNodeUpdate", Sites::SequencePositionNodeUpdate },
            { "PapyrusPlayIdleSetup", Sites::PapyrusPlayIdleSetup },
            { "MissedPackagesClearPackage", Sites::MissedPackagesClearPackage },
            { "ScheduleSetCurrentPackage", Sites::ScheduleSetCurrentPackage },
            { "ResurrectInitializeActor", Sites::ResurrectInitializeActor },
            { "CrimeGoldAmount", Sites::CrimeGoldAmount },
            { "CrimeGoldIsViolent", Sites::CrimeGoldIsViolent },
            { "CrimeGoldSetPCAnEnemy", Sites::CrimeGoldSetPCAnEnemy },
            { "WakeUpUpdateActors", Sites::WakeUpUpdateActors },
            { "WakeUpWaitStopEvent", Sites::WakeUpWaitStopEvent },
            { "LeveledFormPlayerLevel", Sites::LeveledFormPlayerLevel },
            { "HeadPartsHideHair", Sites::HeadPartsHideHair },
            { "HeadPartsHideHairLong", Sites::HeadPartsHideHairLong },
            { "HeadPartsHideBeard", Sites::HeadPartsHideBeard },
            { "HeadPartsHideHairExtras", Sites::HeadPartsHideHairExtras },
            { "HeadPartsHideHairLongExtras", Sites::HeadPartsHideHairLongExtras },
            { "HeadPartsHideBeardExtras", Sites::HeadPartsHideBeardExtras },
            { "ActorUpdateBreathTimer", Sites::ActorUpdateBreathTimer, re::WatchShape::FloatResult },
        });

        // the calls renderers patch
        const std::array RENDER_CALLS = std::to_array<NamedSite>({
            { "PrecipitationOcclusionFrustum", Sites::PrecipitationOcclusionFrustum },
            { "TemporalJitterUpdate", Sites::TemporalJitterUpdate },
            { "EffectRangeBeforeInterface", Sites::EffectRangeBeforeInterface },
            { "EffectRangeAfterInterface", Sites::EffectRangeAfterInterface },
        });

        /**
         * What a call site holds now: the game's call, a call redirected into a mod's module (or a trampoline), or neither.
         */
        std::string describe(const Sites::CallSite& a_site)
        {
            const auto at = a_site.address();
            if (a_site.Verify() || (at && re::chainedTarget(at) == a_site.callee())) {
                return "the game's"; // or the bench's own watch around it
            }
            if (!at) {
                return "none on this runtime";
            }
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(at);
            if (bytes[0] != 0xE8) {
                return std::format("NOT A CALL ({:02X})", bytes[0]);
            }
            std::int32_t rel = 0;
            std::memcpy(&rel, bytes + 1, sizeof(rel));
            return "redirected into " + moduleOf(reinterpret_cast<const void*>(re::chainedTarget(at)));
        }

        std::string describe(const Sites::PatchSite& a_site)
        {
            return a_site.Verify() ? "the game's" : a_site.address() ? "patched" : "none on this runtime";
        }

        Step sites(Context& ctx)
        {
            std::uint32_t own = 0;
            std::string wrong;
            for (const auto& [name, site, shape] : GAMEPLAY_CALLS) {
                const auto now = describe(site);
                ctx.note(name, now);
                own += now == "the game's";
                if (now.starts_with("NOT")) {
                    wrong += std::string(name) + " ";
                }
            }
            for (const auto& [name, site] :
                { std::pair{ "FurnitureAnimationMarker", Sites::FurnitureAnimationMarker }, std::pair{ "ChairBedQuickMarker", Sites::ChairBedQuickMarker } }) {
                const auto now = describe(site);
                ctx.note(name, now);
                own += now == "the game's";
            }
            return wrong.empty() && own ? Step::pass(std::format("{} of 23 sites hold the game's own bytes", own)) : Step::fail("no call at " + wrong);
        }

        std::vector<re::WatchSpec> siteSpecs()
        {
            std::vector<re::WatchSpec> specs;
            const auto add = [&](const NamedSite& a_call) {
                specs.push_back({ .binding = a_call.name, .function = a_call.site.callee(), .site = a_call.site.address(), .shape = a_call.shape });
            };
            std::ranges::for_each(GAMEPLAY_CALLS, add);
            std::ranges::for_each(RENDER_CALLS, add);
            return specs;
        }

        /**
         * The engine's calls through each site since the game started: a site with one is where the running game goes.
         */
        Step live(Context& ctx)
        {
            const auto specs = siteSpecs();
            const auto watches = installAll(ctx, specs);
            std::uint32_t seen = 0;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (watches[i]->written()) {
                    ctx.note(specs[i].binding.data(), std::format("{} calls", watches[i]->calls()));
                    seen += watches[i]->calls() != 0;
                }
            }
            return seen ? Step::pass(std::format("the engine went through {} of {} sites", seen, specs.size())) : Step::fail("the engine went through none of the sites");
        }

        // =========================================================================================================
        // the frame's actor work

        std::vector<re::WatchSpec> frameSpecs()
        {
            static const REL::Relocation<std::uintptr_t> updates{ REL::RelocationID(556439, 2227608) };
            static const REL::Relocation<std::uintptr_t> run{ REL::RelocationID(578132, 2234075) };
            static const REL::Relocation<std::uintptr_t> anim{ REL::RelocationID(1249435, 2234082) };
            static const REL::Relocation<std::uintptr_t> process{ REL::VariantID(941936, 2232097, 0xE9FD90) };
            static const REL::Relocation<std::uintptr_t> detection{ REL::VariantID(45687, 2231992, 0xE9A8B0) };
            static const REL::Relocation<std::uintptr_t> actor{ REL::RelocationID(1176621, 2229750) };
            return {
                { .binding = "JobListManager::ActorAndCellUpdates", .function = updates.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "ProcessLists::RunActorUpdates",
                    .function = run.address(),
                    .prologues = { "405556574154", "48895C2410", "48895C2410", "405556574154" },
                    .shape = re::WatchShape::ThisFloatInts },
                { .binding = "ProcessLists::UpdateActorAnimScenegraph",
                    .function = anim.address(),
                    .prologues = { "40574883EC20", "40574883EC30", "40574883EC30", "40574883EC20" } },
                { .binding = "AIProcess::Update", .function = process.address(), .prologues = { "4055564156", "405541564157", "405541564157", "4055564156" } },
                { .binding = "AIProcess::UpdateDetection",
                    .function = detection.address(),
                    .prologues = { "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310" } },
                { .binding = "Actor::Process",
                    .function = actor.address(),
                    .prologues = { "40574883EC70", "40574881ECB0000000", "40574881ECB0000000", "40574883EC70" },
                    .shape = re::WatchShape::ThisFloatInts },
            };
        }

        /**
         * Says while the call still runs whether its arguments fit: an actor may be gone when the watches are judged.
         */
        void keepWho(const std::vector<re::Watch*>& a_watches)
        {
            const auto ownsProcess = [](const re::WatchCall& a_call) {
                const auto* actor = reinterpret_cast<const RE::Actor*>(a_call.args[1]);
                return std::string(actor && reinterpret_cast<std::uint64_t>(actor->currentProcess) == a_call.args[0] ? "the actor's process" : "WRONG: not the actor's process");
            };
            keepText(*a_watches[2], [](const re::WatchCall& a_call) {
                const auto* actor = reinterpret_cast<const RE::NiPointer<RE::Actor>*>(a_call.args[0])->get();
                return actor && actor->currentProcess ? "an actor of level " + std::to_string(static_cast<int>(actor->currentProcess->processLevel))
                                                      : std::string("WRONG: no actor with a process");
            });
            keepText(*a_watches[3], ownsProcess);
            keepText(*a_watches[4], ownsProcess);
            keepText(*a_watches[5], [](const re::WatchCall& a_call) {
                const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                return name == "Actor" || name == "PlayerCharacter" ? name : "WRONG: a " + name;
            });
        }

        struct Frame
        {
            RE::ObjectRefHandle settler;
            std::vector<re::WatchSpec> specs;
            std::vector<re::Watch*> watches;
            std::uint64_t from = 0;
        };

        Step frame(Context& ctx)
        {
            constexpr std::uint32_t WATCHED_FRAMES = 120;
            auto& run = ctx.state<Frame>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                run.specs = frameSpecs();
                run.watches = installAll(ctx, run.specs);
                keepWho(run.watches);
                for (auto* watch : run.watches) {
                    watch->clear();
                }
                run.from = re::frameCount();
                return Step::next();
            }
            if (ctx.frame() < WATCHED_FRAMES) {
                return Step::next();
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.settler);
                return a_step;
            };
            const auto main = GetCurrentThreadId();
            const auto frames = re::frameCount() - run.from;
            const auto* lists = RE::ProcessLists::GetSingleton();
            std::uint32_t seen = 0;
            for (std::size_t i = 0; i < run.specs.size(); ++i) {
                auto& watch = *run.watches[i];
                if (!watch.written()) {
                    continue; // another mod's hook sits on it: installAll noted it
                }
                std::uint32_t elsewhere = 0;
                std::string last;
                const auto why = judgeSeen(ctx, run.specs[i], watch, [&](const re::WatchCall& a_call) -> Why {
                    elsewhere += a_call.thread != main;
                    if (i == 1) {
                        last = std::format("time {}", a_call.floats[0]);
                        return a_call.args[0] == reinterpret_cast<std::uint64_t>(lists) ? std::nullopt : Why("called on another object than the process lists");
                    }
                    last = i == 0 ? std::format("argument {:#x}", a_call.args[0]) : keptText(watch, a_call);
                    return last.starts_with("WRONG") ? Why(last) : std::nullopt;
                });
                ctx.note(std::string(run.specs[i].binding) + ", per frame / off the main thread",
                    std::format("{:.2f} / {} of the last {}, last: {}",
                        frames ? static_cast<double>(watch.calls()) / static_cast<double>(frames) : 0.0,
                        elsewhere,
                        watch.recent().size(),
                        last));
                if (why) {
                    return finish(Step::fail(*why));
                }
                seen += watch.calls() != 0;
            }
            return finish(seen ? Step::pass(std::format("{} of {} seen", seen, run.specs.size())) : Step::fail("the engine called none of them"));
        }
    }

    REBENCH_PROBE("R23", "hooks-sites", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 5,
            .description = "The round's 21 call sites hold a call, the game's own or a mod's (which module is noted), and its 2 patch sites the game's bytes or a patch",
        },
        sites);

    REBENCH_PROBE("R23", "hooks-frame", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 200,
            .description =
                "ActorAndCellUpdates, ProcessLists::RunActorUpdates and UpdateActorAnimScenegraph, AIProcess::Update and UpdateDetection, Actor::Process over 120 frames with a "
                "settler of the probe's own: their arguments, calls a frame, and how many came off the main thread",
        },
        frame);

    REBENCH_PROBE("R23", "hooks-live", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 5,
            .description = "A recording hook on each call site of rounds 22 and 23 since plugin load: which of them the engine went through",
            .atLoad =
                [] {
                    installAtLoad(siteSpecs());
                },
        },
        live);
}
