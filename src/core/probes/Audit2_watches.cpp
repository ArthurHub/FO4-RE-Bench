// Slice audit, watches: functions no probe reached, seen when the engine calls them. A clip generator's own node functions on an actor
// that plays animations, and the buffers a save is written from and read back into.

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <mutex>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSLoadGameBuffer.h"
#include "RE/Bethesda/BGSSaveGameBuffer.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Havok/hkbClipGenerator.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::audit2_watches
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        template <class T>
        T* pointerOf(const re::WatchCall& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<T*>(a_call.args[a_index]);
        }

        // ------------------------------------------------------------------------------------------- clip generators

        /**
         * What the clips' calls showed. The engine's animation jobs call them from several threads.
         */
        struct Clips
        {
            std::atomic<std::uint32_t> notClips{ 0 };
            std::atomic<std::uint32_t> advanced{ 0 };
            std::atomic<std::uint32_t> elsewhere{ 0 };
            std::atomic<std::uint32_t> generated{ 0 };
            std::atomic<std::uint32_t> withControl{ 0 };
            std::atomic<std::uint32_t> withoutControl{ 0 };
            std::atomic<std::uint32_t> released{ 0 };
            std::atomic<std::uint32_t> kept{ 0 };
            std::mutex lock;
            // a clip's place in its animation after its last update
            std::map<const void*, float> places;
        };

        Clips& clips()
        {
            static Clips s_clips;
            return s_clips;
        }

        bool isClip(const RE::hkbClipGenerator* a_clip)
        {
            const bool is = className(a_clip) == "hkbClipGenerator";
            clips().notClips += is ? 0 : 1;
            return is;
        }

        /**
         * After Update: a clip that isn't at its end stands a_timestep times its speed farther than after its last update. A loop's
         * turn and a jump by another node put it elsewhere now and then.
         */
        void afterUpdate(const re::WatchCall& a_call)
        {
            const auto* clip = pointerOf<const RE::hkbClipGenerator>(a_call, 0);
            if (!isClip(clip)) {
                return;
            }
            auto& all = clips();
            const float step = a_call.floats[0] * clip->playbackSpeed;
            const std::scoped_lock guard(all.lock);
            const auto [place, isNew] = all.places.try_emplace(clip, clip->localTime);
            if (!isNew && !clip->atEnd && clip->mode != RE::hkbClipGenerator::PlaybackMode::kUserControlled && std::abs(step) > 0.0001F) {
                (isNear(clip->localTime - place->second, step, 0.0005F) ? all.advanced : all.elsewhere)++;
            }
            place->second = clip->localTime;
        }

        /**
         * After Activate the clip has the control that plays its animation; after Deactivate it has none, or keeps one without an animation.
         */
        void afterActivate(const re::WatchCall& a_call)
        {
            const auto* clip = pointerOf<const RE::hkbClipGenerator>(a_call, 0);
            if (isClip(clip)) {
                (clip->animationControl ? clips().withControl : clips().withoutControl)++;
            }
        }

        void afterDeactivate(const re::WatchCall& a_call)
        {
            const auto* clip = pointerOf<const RE::hkbClipGenerator>(a_call, 0);
            if (isClip(clip)) {
                const auto* control = clip->animationControl.get();
                (clip->animationBindingIndex != -1 || (control && control->binding) ? clips().kept : clips().released)++;
                const std::scoped_lock guard(clips().lock);
                clips().places.erase(clip);
            }
        }

        void afterGenerate(const re::WatchCall& a_call)
        {
            if (isClip(pointerOf<const RE::hkbClipGenerator>(a_call, 0)) && a_call.args[1] && a_call.args[3]) {
                ++clips().generated;
            }
        }

        std::vector<re::WatchSpec> clipSpecs()
        {
            return {
                { .binding = "hkbClipGenerator::Update",
                    .function = REL::VariantID(935260, 2261061, 0x192D0D0).address(),
                    .prologues = { "4C8BDC49895B10", "4C8BDC49895B10", "4C8BDC49895B10", "4C8BDC49895B10" },
                    .shape = re::WatchShape::ThisIntFloat },
                { .binding = "hkbClipGenerator::Generate",
                    .function = REL::VariantID(1091200, 2261065, 0x192D9A0).address(),
                    .prologues = { "488BC448895010", "488BC448895010", "488BC448895010", "488BC448895010" } },
                { .binding = "hkbClipGenerator::Activate",
                    .function = REL::RelocationID(752071, 2261060).address(),
                    .prologues = { "4053555657", "4053555657", "4053555657", "4053555657" } },
                { .binding = "hkbClipGenerator::Deactivate",
                    .function = REL::VariantID(707979, 2261062, 0x192D510).address(),
                    .prologues = { "48895C2420", "48895C2410", "48895C2410", "48895C2420" } },
            };
        }

        struct ClipRun
        {
            RE::ObjectRefHandle settler;
            std::uint32_t placed = 0;
        };

        /**
         * A settler comes into the world, moves for some seconds and goes again: his clips are activated, updated, posed and
         * deactivated.
         */
        Step clipGenerators(Context& ctx)
        {
            constexpr std::uint32_t WATCHED_FRAMES = 400;
            constexpr std::uint32_t LEAVING_FRAMES = 200;
            auto& run = ctx.state<ClipRun>();
            const auto specs = clipSpecs();
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (const auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail("a hook wasn't written: " + watch->failure());
                    }
                }
                constexpr std::array<void (*)(const re::WatchCall&), 4> AFTER{ afterUpdate, afterGenerate, afterActivate, afterDeactivate };
                for (std::size_t i = 0; i < AFTER.size(); ++i) {
                    watches[i]->setAfter(AFTER[i]);
                }
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("no settler was placed");
            }
            if (ctx.step() == WATCHED_FRAMES) {
                removeSettler(ctx, run.settler);
            }
            if (ctx.step() < WATCHED_FRAMES + LEAVING_FRAMES) {
                return Step::next();
            }
            for (auto* watch : watches) {
                watch->setAfter({});
            }
            const auto& all = clips();
            const std::uint32_t advanced = all.advanced;
            const std::uint32_t elsewhere = all.elsewhere;
            Checks checks;
            checks.that(all.notClips == 0, "class", std::format("{} calls on something else than an hkbClipGenerator", all.notClips.load()));
            checks.that(advanced > 50 && advanced > elsewhere * 4,
                "hkbClipGenerator::Update",
                std::format("{} calls, {} moved the clip by the time step times its speed, {} elsewhere", watches[0]->calls(), advanced, elsewhere));
            checks.that(all.generated > 0, "hkbClipGenerator::Generate", std::format("{} calls with a context and an output", all.generated.load()));
            checks.that(all.withControl > 0 && all.withoutControl == 0,
                "hkbClipGenerator::Activate",
                std::format("{} clips with an animation control after it, {} without", all.withControl.load(), all.withoutControl.load()));
            checks.that(all.released > 0 && all.kept == 0,
                "hkbClipGenerator::Deactivate",
                std::format("{} clips without an animation after it, {} with one", all.released.load(), all.kept.load()));
            checks.report(ctx);
            return checks.result();
        }

        // ------------------------------------------------------------------------------------------- the save's buffers

        /**
         * The size and a hash of a buffer's bytes: what a save wrote and a load must read again.
         */
        using Content = std::pair<std::uint32_t, std::uint64_t>;

        Content contentOf(const void* a_bytes, const std::uint32_t a_size)
        {
            std::uint64_t hash = 0xCBF29CE484222325;
            for (const auto byte : std::span(static_cast<const std::uint8_t*>(a_bytes), a_bytes ? a_size : 0)) {
                hash = (hash ^ byte) * 0x100000001B3;
            }
            return { a_size, hash };
        }

        struct Buffers
        {
            std::mutex lock;
            std::set<Content> saved;
            std::uint32_t empty = 0;
            std::uint32_t loaded = 0;
            std::uint32_t others = 0;
            std::uint32_t wrongClass = 0;
        };

        Buffers& buffers()
        {
            static Buffers s_buffers;
            return s_buffers;
        }

        void afterBufferSave(const re::WatchCall& a_call)
        {
            const auto* buffer = pointerOf<const RE::BGSSaveGameBuffer>(a_call, 0);
            auto& all = buffers();
            const std::scoped_lock guard(all.lock);
            if (!className(buffer).starts_with("BGSSave")) {
                ++all.wrongClass;
                return;
            }
            if (buffer->bufferPosition == 0) {
                ++all.empty;
            } else {
                all.saved.insert(contentOf(buffer->buffer, buffer->bufferPosition));
            }
        }

        void afterBufferLoad(const re::WatchCall& a_call)
        {
            const auto* buffer = pointerOf<const RE::BGSLoadGameBuffer>(a_call, 0);
            auto& all = buffers();
            const std::scoped_lock guard(all.lock);
            if (!className(buffer).starts_with("BGSLoad")) {
                ++all.wrongClass;
                return;
            }
            if (buffer->bufferSize != 0) {
                (all.saved.contains(contentOf(buffer->buffer, buffer->bufferSize)) ? all.loaded : all.others)++;
            }
        }

        std::vector<re::WatchSpec> bufferSpecs()
        {
            constexpr std::string_view START = "48895C2408";
            return {
                { .binding = "BGSSaveGameBuffer::Save", .function = REL::RelocationID(1274385, 2228312).address(), .prologues = { START, START, START, START } },
                { .binding = "BGSLoadGameBuffer::Load", .function = REL::RelocationID(1413062, 2228260).address(), .prologues = { START, START, START, START } },
            };
        }

        struct SaveRun
        {
            std::string name;
            bool isLoading = false;
            std::uint32_t settled = 0;
            std::uint64_t since = 0;
        };

        /**
         * A save of the probe's own and a load of it: every buffer the load reads has the bytes of one the save wrote.
         */
        Step saveBuffers(Context& ctx)
        {
            constexpr std::uint32_t SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& run = ctx.state<SaveRun>();
            auto& all = buffers();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            const auto specs = bufferSpecs();
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                if (!manager || manager->simulatedMode || !watches[0]->written() || !watches[1]->written()) {
                    return Step::fail("no save manager, it only measures, or a hook wasn't written");
                }
                watches[0]->setAfter(afterBufferSave);
                watches[1]->setAfter(afterBufferLoad);
                run.name = ctx.makeSaveName();
                run.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", run.name).c_str());
                return Step::next();
            }
            const auto deleteSave = [&] {
                ctx.destroySave(run.name, [&] {
                    manager->DeleteSaveFile(run.name.c_str());
                });
            };
            if (!run.isLoading) {
                const auto* recent = manager->mostRecentSaveGame;
                run.settled = recent && std::string_view(recent).contains(run.name) ? run.settled + 1 : 0;
                if (run.settled < SETTLING_FRAMES) {
                    return ctx.frame() - run.since < SAVING_FRAMES ? Step::next() : Step::fail("the save wasn't written");
                }
                run.isLoading = true;
                run.settled = 0;
                run.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", run.name).c_str());
                return Step::next();
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const bool isThere = watches[1]->calls() > 0 && player && player->Get3D() && player->GetParentCell() && player->GetParentCell()->IsAttached();
            run.settled = isThere ? run.settled + 1 : 0;
            if (run.settled < SETTLING_FRAMES) {
                if (ctx.frame() - run.since < LOAD_FRAMES) {
                    return Step::next();
                }
                deleteSave();
                return Step::fail("the load never finished");
            }
            deleteSave();
            for (auto* watch : watches) {
                watch->setAfter({});
            }
            const std::scoped_lock guard(all.lock);
            Checks checks;
            checks.that(all.wrongClass == 0, "class", std::format("{} calls on another class", all.wrongClass));
            checks.that(!all.saved.empty(),
                "BGSSaveGameBuffer::Save",
                std::format("{} calls, {} different buffers, {} empty ones", watches[0]->calls(), all.saved.size(), all.empty));
            checks.that(all.loaded > 0 && all.loaded > all.others,
                "BGSLoadGameBuffer::Load",
                std::format("{} calls, {} buffers with the bytes of one the save wrote, {} with others", watches[1]->calls(), all.loaded, all.others));
            checks.report(ctx);
            return checks.result();
        }
    }

    REBENCH_PROBE("audit", "clip-generators", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "the engine's calls of hkbClipGenerator's Activate, Update, Generate and Deactivate on a settler that comes and goes: control made and "
                           "released, the clip moved by the time step",
        },
        [](Context& ctx) -> Step {
            return clipGenerators(ctx);
        });

    REBENCH_PROBE("audit", "save-buffers", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "a save of its own and a load of it: every buffer BGSLoadGameBuffer::Load reads has the bytes BGSSaveGameBuffer::Save wrote",
        },
        [](Context& ctx) -> Step {
            return saveBuffers(ctx);
        });
}
