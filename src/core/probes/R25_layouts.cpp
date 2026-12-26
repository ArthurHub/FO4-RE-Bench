// Round 25 (R25): members that were empty or at the wrong place: the movie, the save's form map, decals, face generation,
// the input queue, the water, quest stages and targets.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>

#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/BSFaceGenManager.h"
#include "RE/Bethesda/BSInputEventQueue.h"
#include "RE/Bethesda/TESWaterForm.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r25_layouts
{
    namespace
    {
        using namespace d_common;

        /**
         * Whether a_object is one of a_name's objects by RTTI, or null where a_mayBeNull.
         */
        bool isClass(const void* a_object, const std::string_view a_name, const bool a_mayBeNull = true)
        {
            return a_object ? className(a_object) == a_name : a_mayBeNull;
        }

        // ------------------------------------------------------------------------------------------------ the movie

        /**
         * The members behind MovieImpl's input queue against the movie's own virtual getters and setters.
         */
        Step movie(Context& ctx)
        {
            auto* movie = anyMovie();
            if (!movie) {
                return Step::skip("no menu with a movie is open");
            }
            auto& impl = static_cast<RE::Scaleform::GFx::MovieImpl&>(*movie);
            const float alpha = movie->GetBackgroundAlpha();
            movie->SetBackgroundAlpha(0.5F);
            const auto half = impl.backgroundColor.channels.alpha;
            movie->SetBackgroundAlpha(alpha);
            auto* const data = movie->GetUserData();
            int mark = 0;
            movie->SetUserData(&mark);
            const bool isUserData = impl.userData == &mark;
            movie->SetUserData(data);
            const auto cursors = movie->GetMouseCursorCount();
            const auto pads = movie->GetControllerCount();
            ctx.note("movie",
                std::format("alpha {} -> {}, user data {}, cursors {} / {}, controllers {} / {}",
                    alpha,
                    half,
                    isUserData,
                    impl.mouseCursorCount,
                    cursors,
                    impl.controllerCount,
                    pads));
            if (half < 0x7E || half > 0x81 || !isUserData || impl.mouseCursorCount != cursors || impl.controllerCount != pads) {
                return Step::fail("a member doesn't hold what the movie's own function reads or writes");
            }
            const auto timers = impl.intervalTimers.data.size;
            ctx.note("timers", std::format("{}, last ID {}; paused at {}", timers, impl.lastIntervalTimerId, impl.pauseTickMS));
            return timers < 0x1000 && impl.lastIntervalTimerId >= 0 ? Step::pass() : Step::fail("the interval timers don't read as a list");
        }

        REBENCH_PROBE("R25", "layouts-movie", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "MovieImpl's background colour, user data, cursor and controller counts against the movie's own functions; both set values are put back",
            },
            [](Context& ctx) -> Step {
                return movie(ctx);
            });

        // --------------------------------------------------------------------------------------- the save's form map

        /**
         * The engine's index of the player's form ID and its way back, against the two maps.
         */
        Step formMap(Context& ctx)
        {
            auto* game = RE::BGSSaveLoadGame::GetSingleton();
            if (!game) {
                return Step::skip("no save and load data yet");
            }
            auto& map = game->formIDMap;
            constexpr std::uint32_t PLAYER = 0x14;
            const auto index = map.AddFormID(PLAYER);
            const auto formID = map.GetFormID(index);
            const auto to = map.formIDToIndex.find(PLAYER);
            const auto from = map.indexToFormID.find(index);
            const bool hasTo = to != map.formIDToIndex.end() && to->second == index;
            const bool hasFrom = from != map.indexToFormID.end() && from->second == PLAYER;
            ctx.note("map",
                std::format("player's index {}, back {:X}; in the maps {} {}; {} and {} entries, last index {}",
                    index,
                    formID,
                    hasTo,
                    hasFrom,
                    map.formIDToIndex.size(),
                    map.indexToFormID.size(),
                    map.currentIndex));
            if (formID != PLAYER || !hasTo || !hasFrom || index > map.currentIndex || map.formIDToIndex.size() != map.indexToFormID.size()) {
                return Step::fail("the maps don't hold what AddFormID and GetFormID answer");
            }
            ctx.note("version", std::format("minor {}, saved by \"{}\"", game->currentMinorVersion, game->savedGameVersion.c_str()));
            ctx.note("lists", std::format("{} notes, {} forms loaded, {} forms with a changed ID", game->history.size(), game->formData.size(), game->changedFormIDs.size()));
            for (const auto* data : game->formData) {
                if (!data) {
                    return Step::fail("a loaded form's data is null");
                }
            }
#if !defined(ENABLE_FALLOUT_VR)
            for (const auto* file : game->savedFiles) {
                if (!file) {
                    return Step::fail("a plugin of the save is null");
                }
            }
            ctx.note("plugins", std::format("{} and {} light", game->savedFiles.size(), game->savedSmallFiles.size()));
#endif
            return Step::pass();
        }

        REBENCH_PROBE("R25", "layouts-form-map", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "BGSSaveLoadGame's formIDMap: AddFormID and GetFormID of the player against the two maps; the lists behind it",
            },
            [](Context& ctx) -> Step {
                return formMap(ctx);
            });

        // ---------------------------------------------------------------------------------------------------- decals

        /**
         * The decal arrays: their entries are decals and decal nodes by RTTI, and the counts by group add up to no more than
         * the ring holds.
         */
        Step decals(Context& ctx)
        {
            auto* manager = RE::BGSDecalManager::GetSingleton();
            if (!manager) {
                return Step::fail("no decal manager");
            }
            std::uint32_t live = 0;
            for (const auto* list : { &manager->decals, &manager->permanentDecals }) {
                for (const auto& decal : *list) {
                    if (!decal) {
                        continue;
                    }
                    const auto name = className(decal.get());
                    // the screen-space decal's class is in an anonymous namespace, so its name comes back as RTTI writes it
                    if (!name.contains("BSTempEffect")) {
                        return Step::fail(std::format("a decal is a {}", name));
                    }
                    ++live;
                }
            }
            for (const auto& node : manager->decalNodes) {
                if (!isClass(node.get(), "BGSDecalNode")) {
                    return Step::fail(std::format("a decal node is a {}", className(node.get())));
                }
            }
            ctx.note("decals",
                std::format("{} live, ring {} next {}, {} permanent, {} nodes, {} emitters; counted {} and {} skinned, this frame {} and {}",
                    live,
                    manager->decals.size(),
                    manager->nextDecalWriteIndex,
                    manager->permanentDecals.size(),
                    manager->decalNodes.size(),
                    manager->decalEmitters.size(),
                    manager->decalCount,
                    manager->skinnedDecalCount,
                    manager->decalsThisFrame,
                    manager->skinnedDecalsThisFrame));
            if (manager->nextDecalWriteIndex > manager->decals.size() || manager->decalCount > 0x10000) {
                return Step::fail("the ring's write index is outside the ring");
            }
            return live || !manager->decalNodes.empty() ? Step::pass() : Step::skip("no decal in this session: shoot a wall and run it again");
        }

        REBENCH_PROBE("R25", "layouts-decals", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "BGSDecalManager's arrays hold decals and decal nodes; it needs a decal in the world",
            },
            [](Context& ctx) -> Step {
                return decals(ctx);
            });

        // ----------------------------------------------------------------------------------------------- face generation

        /**
         * The manager's copies of two INI values, and the classes of what it points to.
         */
        Step faces(Context& ctx)
        {
            auto* manager = RE::BSFaceGenManager::GetSingleton();
            const auto* morphs = RE::GetINISetting("uiNumActorsAllowedToMorph:FaceGen");
            const auto* disable = RE::GetINISetting("bDisableCustomFaceGeneration:General");
            if (!manager || !morphs || !disable) {
                return Step::fail("no face manager or no setting");
            }
            ctx.note("settings",
                std::format("{} of {} actors morph, custom faces off {} / {}",
                    manager->numActorsAllowedToMorph,
                    morphs->GetUInt(),
                    manager->disableCustomFaceGeneration,
                    disable->GetBinary()));
            ctx.note("work",
                std::format("state {}, preset {} from {}, {} presets, camera {}, current {}, next {}",
                    manager->state,
                    manager->presetCursor,
                    manager->presetStartIndex,
                    manager->npcs.size(),
                    className(manager->camera),
                    className(manager->current.npc),
                    className(manager->next.npc)));
            for (const void* npc :
                { static_cast<const void*>(manager->current.npc), static_cast<const void*>(manager->next.npc), static_cast<const void*>(manager->preloadedNPC) }) {
                if (!isClass(npc, "TESNPC")) {
                    return Step::fail(std::format("an NPC of a request is a {}", className(npc)));
                }
            }
            for (const auto* npc : manager->npcs) {
                if (!isClass(npc, "TESNPC", false)) {
                    return Step::fail(std::format("a preset is a {}", className(npc)));
                }
            }
            if (!isClass(manager->camera, "NiCamera") || manager->presetCursor < -2 || manager->state > 0x40) {
                return Step::fail("the camera, the preset cursor or the state doesn't read as one");
            }
            return manager->numActorsAllowedToMorph == morphs->GetUInt() && manager->disableCustomFaceGeneration == disable->GetBinary()
                       ? Step::pass()
                       : Step::fail("the manager's copies differ from the settings");
        }

        REBENCH_PROBE("R25", "layouts-faces", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "BSFaceGenManager's two INI values, its requests' NPCs, its camera and its presets",
            },
            [](Context& ctx) -> Step {
                return faces(ctx);
            });

        // ------------------------------------------------------------------------------------------------ the input queue

        /**
         * A mouse movement of nothing goes into the queue: it is the new tail and has the time code that was next.
         */
        Step inputQueue(Context& ctx)
        {
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            if (!queue) {
                return Step::fail("no input queue");
            }
            const auto before = queue->GetNextTimeCode();
            queue->AddMouseMoveEvent(0, 0, 0);
            const auto after = queue->GetNextTimeCode();
            queue->GetLock().lock_read();
            const auto* tail = queue->GetQueueTail();
            std::uint32_t length = 0;
            const RE::InputEvent* last = nullptr;
            for (const auto* event = queue->GetQueueHead(); event && length < 0x1000; event = event->next) {
                last = event;
                ++length;
            }
            const auto code = tail ? tail->timeCode : 0;
            const bool isMouse = tail && tail->eventType.get() == RE::INPUT_EVENT_TYPE::kMouseMove;
            queue->GetLock().unlock_read();
            ctx.note("queue", std::format("time code {} -> {}, the tail's {}, {} events, a mouse movement last {}", before, after, code, length, isMouse));
            if (!tail || !isMouse || last != tail) {
                return Step::fail("the list from the head doesn't end at the event just queued");
            }
            // another thread may queue an event of its own in between
            return after > before && code >= before && code < after ? Step::pass() : Step::fail("the event didn't get the next time code");
        }

        REBENCH_PROBE("R25", "layouts-input-queue", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .frameBudget = 5,
                .description = "BSInputEventQueue's lock, head, tail and next time code around a mouse movement of zero that the probe queues",
            },
            [](Context& ctx) -> Step {
                return inputQueue(ctx);
            });

        // ------------------------------------------------------------------------------------------------------ the water

        /**
         * The water's lock is free on the game thread between frames, and its displacement members read as what they are.
         */
        Step water(Context& ctx)
        {
            auto& idle = ctx.state<float>();
            auto* system = RE::TESWaterSystem::GetSingleton();
            if (!system) {
                return Step::fail("no water system");
            }
            if (ctx.step() == 0) {
                idle = system->displacementIdleTime;
                return Step::next();
            }
            const bool isFree = system->lock.try_lock_write();
            if (isFree) {
                system->lock.unlock_write();
            }
            ctx.note("water",
                std::format("lock free {}, idle {} -> {}, clear pending {}, displacement object {}, skip {}",
                    isFree,
                    idle,
                    system->displacementIdleTime,
                    system->displacementClearPending,
                    className(system->defaultDisplacementWaterObject.get()),
                    system->skipNextUpdate));
            const auto name = className(system->defaultDisplacementWaterObject.get());
            const bool isObject = name == "no object" || name.starts_with("Ni") || name.starts_with("BS");
            if (!isFree || !isObject || !std::isfinite(system->displacementIdleTime) || system->displacementIdleTime < 0.0F) {
                return Step::fail("a member doesn't read as what it is");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R25", "layouts-water", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "TESWaterSystem's lock, idle time and default displacement object",
            },
            [](Context& ctx) -> Step {
                return water(ctx);
            });

        // ------------------------------------------------------------------------------------------------------- quests

        /**
         * Every stage item of every quest names its quest, its stage and the quest that follows, if any; the player's quest targets have a queue of path
         * answers or none.
         */
        Step quests(Context& ctx)
        {
            std::uint32_t items = 0;
            std::uint32_t followed = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                for (auto* stage : quest->stages) {
                    if (!stage) {
                        continue;
                    }
                    for (auto* item : stage->items) {
                        if (!item) {
                            continue;
                        }
                        ++items;
                        if (item->ownerQuest != quest || item->owningStage != stage) {
                            return Step::fail(std::format("item {} of stage {} of quest {:08X} names another quest or stage", item->index, stage->data.index, quest->GetFormID()));
                        }
                        if (item->nextQuest) {
                            ++followed;
                            if (className(item->nextQuest) != "TESQuest") {
                                return Step::fail(std::format("item {} of stage {} of quest {:08X} is followed by a {}",
                                    item->index,
                                    stage->data.index,
                                    quest->GetFormID(),
                                    className(item->nextQuest)));
                            }
                        }
                    }
                }
            }
            std::uint32_t targets = 0;
            std::uint32_t queues = 0;
            for (const auto& [quest, list] : RE::PlayerCharacter::GetSingleton()->questTargets) {
                if (!list) {
                    continue;
                }
                for (auto* target : *list) {
                    for (auto* data : target->target) {
                        ++targets;
                        if (const auto* queue = data->pathMessageQueue.get()) {
                            ++queues;
                            if (queue->QRefCount() == 0 || queue->QRefCount() > 0x100 || queue->messages.size() > 0x1000) {
                                return Step::fail("a target's path answers don't read as a queue");
                            }
                        }
                    }
                }
            }
            ctx.note("quests", std::format("{} stage items, {} followed by a quest; {} targets, {} with a queue of path answers", items, followed, targets, queues));
            return items ? Step::pass() : Step::fail("no quest has a stage item");
        }

        REBENCH_PROBE("R25", "layouts-quests", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "TESQuestStageItem's quest, stage and next quest on every quest; the path answers of the player's quest targets",
            },
            [](Context& ctx) -> Step {
                return quests(ctx);
            });

        // ----------------------------------------------------------------------------------------------------------- saves

#ifdef ENABLE_FALLOUT_VR
        /**
         * VR's lock on the queued load: free between loads, taken and given back by the probe, with the flag beside it.
         */
        Step queuedLoad(Context& ctx)
        {
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (!manager) {
                return Step::fail("no save manager");
            }
            std::uint32_t words[3]{};
            const auto* at = reinterpret_cast<const std::byte*>(manager) + 0x7C0;
            const bool isTaken = manager->queuedLoadLock.try_lock();
            std::memcpy(words, at, sizeof(words));
            if (isTaken) {
                manager->queuedLoadLock.unlock();
            }
            ctx.note("lock", std::format("taken {}: thread {:X}, count {}; waiting {}", isTaken, words[0], words[1], words[2] & 0xFF));
            return isTaken && words[1] == 1 && (words[2] & 0xFF) == static_cast<std::uint32_t>(manager->queuedLoadIsWaiting) && !manager->queuedLoadIsWaiting
                       ? Step::pass()
                       : Step::fail("the lock isn't a free one, or a load waits with none queued");
        }

        REBENCH_PROBE("R25", "layouts-queued-load", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "BGSSaveLoadManager's queued load on VR: its lock is free and no load waits",
            },
            [](Context& ctx) -> Step {
                return queuedLoad(ctx);
            });
#endif
    }
}
