// Round 26 (R26), the rest called: bindings the engine calls only in rare moments, asked by the probe on objects of its own,
// each against the data it reads.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/RadioManager.h"
#include "RE/Bethesda/SplineUtils.h"

#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_rest
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;

        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t CAPS = 0xF;
        constexpr std::uint32_t TOOLBOX = 0x1930B;
        constexpr std::uint32_t RADIATOR = 0x240A70; // a workshop power radiator, whose model has a P-WS-Snap connect point

        struct Run
        {
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle box;
            RE::ObjectRefHandle radiator;
            Checks checks;
        };

        Step finish(Context& ctx, Run& a_run, std::optional<Step> a_outcome = std::nullopt)
        {
            a_run.checks.report(ctx);
            removeSettler(ctx, a_run.settler);
            removeSettler(ctx, a_run.box);
            removeSettler(ctx, a_run.radiator);
            return a_outcome ? *a_outcome : a_run.checks.result();
        }

        RE::ObjectRefHandle placeAside(Context& ctx, RE::TESBoundObject& a_base, const float a_aside)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::NiPoint3 position = player.data.location;
            position.x += std::sin(player.data.angle.z + a_aside) * 300.0F;
            position.y += std::cos(player.data.angle.z + a_aside) * 300.0F;
            position.z += 20.0F;
            const auto handle = f4cf::game::placeInWorld(a_base, position, 0.7F);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        /**
         * A cost of three pins and a cap asked of a container without them, with a part of them, and with all.
         */
        void checkRequired(Checks& a_checks, RE::TESObjectREFR& a_box)
        {
            using Cost = RE::BSTTuple<RE::TESForm*, RE::BGSTypedFormValuePair::SharedVal>;
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            auto* cap = RE::TESForm::GetFormByID<RE::TESBoundObject>(CAPS);
            RE::BSTArray<Cost> cost;
            cost.push_back(Cost{ pin, { .i = 3 } });
            cost.push_back(Cost{ cap, { .i = 1 } });
            f4cf::game::emptyInventory(a_box);
            const bool none = RE::BGSConstructibleObject::RefHasRequiredItems(&cost, a_box, nullptr, false);
            f4cf::game::addToInventory(a_box, *pin, 3);
            const bool part = RE::BGSConstructibleObject::RefHasRequiredItems(&cost, a_box, nullptr, false);
            f4cf::game::addToInventory(a_box, *cap, 2);
            RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>> found;
            const bool all = RE::BGSConstructibleObject::RefHasRequiredItems(&cost, a_box, &found, false);
            std::uint32_t pins = 0;
            std::uint32_t caps = 0;
            for (const auto& [object, count] : found) {
                pins += object == pin ? count : 0;
                caps += object == cap ? count : 0;
            }
            a_checks.that(!none && !part && all && pins == 3 && caps == 1,
                "BGSConstructibleObject::RefHasRequiredItems",
                std::format("empty {}, with the pins {}, with the caps too {}; it takes {} pins and {} caps", none, part, all, pins, caps));
        }

        /**
         * Every topic of the quests, asked of the settler and the player: the info it chooses is one of those that match, and
         * it chooses none only where none match. The game may put a flag that turns its choice into none, noted.
         */
        void checkTopics(Checks& a_checks, RE::TESObjectREFR& a_settler)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t asked = 0;
            std::uint32_t chosen = 0;
            std::uint32_t withheld = 0;
            std::string wrong;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || chosen >= 60 || asked >= 4000) {
                    continue;
                }
                for (const auto& topics : quest->topics) {
                    for (auto* topic : topics) {
                        if (!topic || !topic->numTopicInfos || asked >= 4000) {
                            continue;
                        }
                        ++asked;
                        const auto* info = topic->GetMatchingInfo(&a_settler, player);
                        RE::BSTArray<RE::TESTopicInfo*> infos;
                        bool flag = false;
                        topic->GetAllMatchingInfos(&infos, flag, &a_settler, player, false, nullptr);
                        if (!info) {
                            withheld += !infos.empty();
                            continue;
                        }
                        ++chosen;
                        // a topic of this subtype chooses without its quest's conditions, which the list doesn't do
                        constexpr std::uint16_t PAST_QUEST = 0x11;
                        const auto* own = topic->topicInfos;
                        const bool isOwn = std::find(own, own + topic->numTopicInfos, info) != own + topic->numTopicInfos;
                        const bool matches = std::find(infos.begin(), infos.end(), info) != infos.end() || (topic->data.subtype == PAST_QUEST && infos.empty());
                        if ((!isOwn || !matches) && wrong.empty()) {
                            wrong = std::format("{:08X} chooses {:08X}, not one of its {} that match", topic->GetFormID(), info->GetFormID(), infos.size());
                        }
                    }
                }
            }
            a_checks.that(wrong.empty() && chosen > 0,
                "TESTopic::GetMatchingInfo",
                wrong.empty() ? std::format("{} topics asked, {} chose one of those that match, {} none though some match", asked, chosen, withheld) : wrong);
        }

        /**
         * The references of the loaded cells: one that can be collected is a static or movable static with 3D and without an
         * enable parent, and some can.
         */
        void checkCollect(Checks& a_checks)
        {
            std::uint32_t can = 0;
            std::uint32_t statics = 0;
            std::uint32_t all = 0;
            std::string wrong;
            RE::TES::GetSingleton()->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                if (!a_ref || !a_ref->GetObjectReference()) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                const bool isPlain = a_ref->GetObjectReference()->Is(RE::ENUM_FORM_ID::kSTAT) || a_ref->GetObjectReference()->Is(RE::ENUM_FORM_ID::kMSTT);
                const bool hasParent = a_ref->extraList && a_ref->extraList->HasType(RE::EXTRA_DATA_TYPE::kEnableStateParent);
                const bool answer = a_ref->CanCollectObject();
                ++all;
                statics += isPlain;
                can += answer;
                if (answer && (!isPlain || hasParent || !a_ref->Get3D()) && wrong.empty()) {
                    wrong = std::format("{:08X} can, though it is {}", a_ref->GetFormID(), !isPlain ? "no static" : hasParent ? "enabled by a parent" : "without 3D");
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            a_checks.that(wrong.empty() && can > 0 && statics < all,
                "TESObjectREFR::CanCollectObject",
                wrong.empty() ? std::format("{} of the loaded cells' {} statics, none of their {} others", can, statics, all - statics) : wrong);
        }

        /**
         * The connect point of the radiator's model named P-WS-Snap, from its extra data {reference count, parent, name,
         * rotation, position at 28}, in the world; and an object without a point of the kind gives where it stands.
         */
        void checkSnapPoint(Checks& a_checks, RE::TESObjectREFR& a_radiator)
        {
            auto* root = a_radiator.Get3D();
            const auto* parents = root ? root->GetExtraData<RE::BSConnectPoint::Parents>("CPA") : nullptr;
            std::optional<RE::NiPoint3> expected;
            std::string names;
            if (parents) {
                for (const auto* point : parents->points) {
                    const auto base = reinterpret_cast<std::uintptr_t>(point);
                    const auto& name = *reinterpret_cast<const RE::BSFixedString*>(base + 0x10);
                    names += std::string(name.c_str()) + " ";
                    if (std::string_view(name.c_str()) == "P-WS-Snap" && !expected) {
                        const auto& local = *reinterpret_cast<const RE::NiPoint3*>(base + 0x28);
                        RE::NiPoint3 world = a_radiator.data.location;
                        const float sine = std::sin(a_radiator.data.angle.z);
                        const float cosine = std::cos(a_radiator.data.angle.z);
                        world.x += local.x * cosine + local.y * sine;
                        world.y += local.y * cosine - local.x * sine;
                        world.z += local.z;
                        expected = world;
                    }
                }
            }
            if (!expected) {
                a_checks.that(false, "SplineUtils::GetSplineSnapPointLocation", std::format("the radiator's model has no P-WS-Snap but {}", names));
                return;
            }
            std::array<RE::NiPoint3, 3> at;
            for (std::uint32_t i = 0; i < at.size(); ++i) {
                RE::SplineUtils::GetSplineSnapPointLocation(a_radiator, i, at[i]);
            }
            const auto away = [](const RE::NiPoint3& a_left, const RE::NiPoint3& a_right) {
                return (a_left - a_right).Length();
            };
            const auto& own = a_radiator.data.location;
            const bool hasIn = names.contains("P-WS-Input");
            const bool hasOut = names.contains("P-WS-Output");
            a_checks.that(away(at[0], *expected) < 0.5F && away(*expected, own) > 1.0F && (hasIn || away(at[1], own) < 0.01F) && (hasOut || away(at[2], own) < 0.01F),
                "SplineUtils::GetSplineSnapPointLocation",
                std::format("points {}: kind 0 {:.2f} from the P-WS-Snap point, which is {:.1f} from the object; 1 and 2 {:.1f} and {:.1f} from the object",
                    names,
                    away(at[0], *expected),
                    away(*expected, own),
                    away(at[1], own),
                    away(at[2], own)));
        }

        /**
         * A skinned shape of the settler's bound to the settler's own skeleton again: it gets a skin of its own with the same
         * bones, and hangs under the skeleton's root.
         */
        void checkSkinPart(Checks& a_checks, RE::TESObjectREFR& a_settler)
        {
            auto* root = a_settler.Get3D();
            auto* skeleton = root ? root->IsNode() : nullptr;
            RE::NiPointer<RE::BSGeometry> shape;
            if (skeleton) {
                RE::BSVisit::TraverseScenegraphGeometries(skeleton, [&](RE::BSGeometry* a_geometry) {
                    if (a_geometry->skinInstance && a_geometry->skinInstance->bones.size() > 2 && a_geometry->parent != skeleton) {
                        shape.reset(a_geometry);
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            if (!shape) {
                a_checks.that(false, "BSDismember::AttachSkinPart", "the settler has no skinned shape");
                return;
            }
            const auto before = shape->skinInstance;
            const std::vector<RE::NiAVObject*> bones(before->bones.begin(), before->bones.end());
            std::vector<RE::NiPoint3> places;
            for (const auto* transform : before->worldTransforms) {
                places.push_back(transform ? transform->translate : RE::NiPoint3());
            }
            RE::BSDismember::AttachSkinPart(shape.get(), skeleton);
            const auto& after = shape->skinInstance;
            // a skeleton may have a bone's name twice: the one of the name the search meets counts as the same. A bone without a
            // node, which the flattened tree holds, becomes the node made for it at the same place, or the skeleton itself
            std::size_t others = 0;
            std::string wrong;
            for (std::size_t i = 0; after && i < bones.size(); ++i) {
                const auto* own = i < after->bones.size() ? after->bones[static_cast<std::uint32_t>(i)] : nullptr;
                const bool isMade = !bones[i] && own && i < places.size() && (own->world.translate - places[i]).Length() < 1.0F;
                if (own == bones[i] || (!bones[i] && own == skeleton) || isMade) {
                    continue;
                }
                ++others;
                if (!own || !bones[i] || own->name != bones[i]->name) {
                    wrong = std::format("{}: {} to {}", i, bones[i] ? bones[i]->name.c_str() : "none", own ? own->name.c_str() : "none");
                }
            }
            const bool same = after && after->bones.size() == bones.size() && wrong.empty();
            a_checks.that(after && after != before && same && after->rootNode == skeleton && shape->parent == skeleton,
                "BSDismember::AttachSkinPart",
                std::format("{}: a skin of its own {}, its {} bones the same {} ({} by name only){}, root the skeleton {}, parent the skeleton {}",
                    shape->name.c_str(),
                    after != before,
                    bones.size(),
                    same,
                    others,
                    wrong.empty() ? "" : " " + wrong,
                    after && after->rootNode == skeleton,
                    shape->parent == skeleton));
        }

        /**
         * The game's scenes that don't run: one without an action of the player's dialogue has nothing to show, nor has one with
         * it but without kLookAhead. A few of those get the flag for a second call, each at its first phase: some have one then.
         */
        void checkSpeechChallenge(Checks& a_checks)
        {
            constexpr std::uint32_t ASKED = 40;
            std::uint32_t without = 0;
            std::uint32_t with = 0;
            std::uint32_t shown = 0;
            std::string wrong;
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                const bool hasDialogue = std::ranges::any_of(scene->actions, [](const RE::BGSSceneAction* a_action) {
                    return a_action && className(a_action) == "BGSSceneActionPlayerDialogue";
                });
                const bool isActive = (*reinterpret_cast<const std::uint32_t*>(&scene->niFlags) & std::to_underlying(RE::BGSScene::BOOL_BITS::kActive)) != 0;
                constexpr auto LOOK_AHEAD = 1U << std::to_underlying(RE::BGSScene::FLAG::kLookAhead);
                if (isActive || (scene->flags & LOOK_AHEAD) != 0 || (hasDialogue ? with == ASKED : without == ASKED * 10)) {
                    continue;
                }
                ++(hasDialogue ? with : without);
                if (scene->DisplayPlayerSpeechChallenge() && wrong.empty()) {
                    wrong = std::format("{:08X} shows one without the flag", scene->GetFormID());
                }
                const auto phase = std::exchange(scene->currentActivePhase, 0U);
                scene->flags |= LOOK_AHEAD;
                const bool answer = scene->DisplayPlayerSpeechChallenge();
                scene->flags &= ~LOOK_AHEAD;
                scene->currentActivePhase = phase;
                shown += answer;
                if (answer && !hasDialogue && wrong.empty()) {
                    wrong = std::format("{:08X} shows one without a player dialogue", scene->GetFormID());
                }
            }
            a_checks.that(wrong.empty() && without > 0 && shown > 0,
                "BGSScene::DisplayPlayerSpeechChallenge",
                wrong.empty() ? std::format("with the flag {} of {} scenes with a player dialogue, none of {} without; none without the flag", shown, with, without) : wrong);
        }

        /**
         * A buffer of the probe's own: it returns at once with no request pending, and with one only after the buffer's event
         * is set, which another thread does later.
         */
        void checkBufferWait(Checks& a_checks)
        {
            using Clock = std::chrono::steady_clock;
            constexpr auto LATER = std::chrono::milliseconds(60);
            RE::BSGraphics::Buffer buffer{};
            const auto start = Clock::now();
            RE::BSGraphics::WaitBufferUntilReady(&buffer, false);
            const auto idle = Clock::now() - start;

            RE::BSEventFlag flag{ CreateEventW(nullptr, TRUE, FALSE, nullptr) };
            buffer.requestEventToWait = &flag;
            *reinterpret_cast<std::uint32_t*>(&buffer.pendingRequests) = 1;
            std::atomic<bool> isSet = false;
            const auto second = Clock::now();
            std::thread setter([&] {
                std::this_thread::sleep_for(LATER);
                isSet = true;
                SetEvent(flag.event);
            });
            RE::BSGraphics::WaitBufferUntilReady(&buffer, false);
            const bool wasSet = isSet;
            const auto waited = Clock::now() - second;
            setter.join();
            CloseHandle(flag.event);
            const auto ms = [](const Clock::duration a_time) {
                return std::chrono::duration<double, std::milli>(a_time).count();
            };
            a_checks.that(idle < LATER / 2 && wasSet && waited >= LATER,
                "BSGraphics::WaitBufferUntilReady",
                std::format("{:.2f} ms with nothing pending, {:.1f} ms with a request done after {} ms", ms(idle), ms(waited), LATER.count()));
        }

        REBENCH_PROBE("R26", "rest-calls", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 500,
                .description = "a cost asked of a toolbox, the infos topics choose for a settler, the statics that can be drawn together, a radiator's snap point, "
                               "a settler's shape bound to his skeleton again, and a buffer waited for",
            },
            [](Context& ctx) -> Step {
                auto& run = ctx.state<Run>();
                if (ctx.step() == 0) {
                    auto* box = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                    auto* radiator = RE::TESForm::GetFormByID<RE::TESBoundObject>(RADIATOR);
                    if (!box || !radiator) {
                        return Step::fail("the toolbox's or the radiator's base is missing");
                    }
                    run.settler = placeSettler(ctx);
                    run.box = placeAside(ctx, *box, 0.6F);
                    run.radiator = placeAside(ctx, *radiator, -0.8F);
                    return run.settler && run.box && run.radiator ? Step::next() : finish(ctx, run, Step::fail("the settler, the toolbox or the radiator wasn't placed"));
                }
                const auto settler = run.settler.get();
                const auto box = run.box.get();
                const auto radiator = run.radiator.get();
                if (!settler || !box || !radiator) {
                    return finish(ctx, run, Step::fail("the settler, the toolbox or the radiator is gone"));
                }
                if (!settler->Get3D() || !radiator->Get3D() || ctx.step() < 60) {
                    return ctx.step() < 450 ? Step::next() : finish(ctx, run, Step::fail("their 3D never loaded"));
                }
                checkRequired(run.checks, *box);
                checkTopics(run.checks, *settler);
                checkCollect(run.checks);
                checkSnapPoint(run.checks, *radiator);
                checkSkinPart(run.checks, *settler);
                checkBufferWait(run.checks);
                checkSpeechChallenge(run.checks);
                return finish(ctx, run);
            });

        // ---------------------------------------------------------------------------------------------------- the radio

        /**
         * A transmitter as the radio manager keeps it, in part: what it plays by scene, its reference and its frequency.
         */
        struct Transmitter
        {
            RE::BSTHashMap<std::uint32_t, void*> sounds; // 00
            std::uint32_t handle; // 30
            std::uint32_t unk34; // 34
            float frequency; // 38
        };

        static_assert(offsetof(Transmitter, frequency) == 0x38);

        /**
         * The radio manager's transmitters by reference handle. The engine's own table starts 8 bytes into the library's.
         */
        const RE::BSTHashMap<std::uint32_t, Transmitter*>& transmitters()
        {
            static REL::Relocation<std::uintptr_t> table{ REL::RelocationID(1346468, 2664039) };
            return *reinterpret_cast<const RE::BSTHashMap<std::uint32_t, Transmitter*>*>(table.address() - 0x8);
        }

        const Transmitter* transmitterOf(const std::uint32_t a_handle)
        {
            const auto entry = transmitters().find(a_handle);
            return entry != transmitters().end() ? entry->second : nullptr;
        }

        /**
         * The player's radio tuned to one transmitter after the other until a sound sent to one is heard: RadioSound gives the
         * sound's form ID and the transmitter plays for the scene, which StopSceneSounds ends. For one that nothing hears
         * RadioSound gives -1 and nothing plays.
         */
        REBENCH_PROBE("R26", "rest-radio", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 6000,
                .description = "tunes the player's radio to the transmitters there are, plays a sound for a scene on one he hears and stops it; the radio is put back",
            },
            [](Context& ctx) -> Step {
                struct Radio
                {
                    bool wasOn = false;
                    float was = 0.0F;
                    std::vector<std::uint32_t> handles;
                    std::size_t next = 0;
                    std::uint32_t since = 0;
                    std::uint32_t deaf = 0;
                };
                constexpr std::uint32_t WAIT = 40; // frames for the manager to look which transmitters are in range
                constexpr std::uint32_t NONE = 0xFFFFFFFF;

                auto& radio = ctx.state<Radio>();
                const auto end = [&radio](Step a_step) {
                    RE::RadioManager::TunePlayerRadio(radio.was, false);
                    RE::RadioManager::EnablePlayerRadio(radio.wasOn, false);
                    return a_step;
                };
                if (ctx.step() == 0) {
                    radio.wasOn = RE::RadioManager::QPlayerRadioEnabled();
                    radio.was = RE::RadioManager::QCurrentPlayerFreq();
                    for (const auto& [handle, data] : transmitters()) {
                        if (data && data->handle == handle && data->frequency > 0.0F) {
                            radio.handles.push_back(handle);
                        }
                    }
                    ctx.note("transmitters", std::format("{} of {} with a frequency", radio.handles.size(), transmitters().size()));
                    RE::RadioManager::EnablePlayerRadio(true, false);
                }
                if (radio.next >= radio.handles.size()) {
                    return end(Step::fail(std::format("no transmitter is heard ({} asked)", radio.deaf)));
                }
                const auto* transmitter = transmitterOf(radio.handles[radio.next]);
                const auto reference = RE::ObjectRefHandle(radio.handles[radio.next]).get();
                if (!transmitter || !reference) {
                    ++radio.next;
                    radio.since = 0;
                    return Step::next();
                }
                if (radio.since++ == 0) {
                    RE::RadioManager::TunePlayerRadio(transmitter->frequency, false);
                }
                if (radio.since < WAIT) {
                    return Step::next();
                }
                const auto& scenes = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>();
                const auto& sounds = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSSoundDescriptorForm>();
                if (scenes.empty() || sounds.empty()) {
                    return end(Step::fail("no scene or no sound"));
                }
                const auto isPlaying = [&](const std::uint32_t a_scene) {
                    return transmitter->sounds.find(a_scene) != transmitter->sounds.end();
                };
                // a scene the transmitter plays nothing for
                const auto idle = std::ranges::find_if(scenes, [&](const auto* a_scene) {
                    return a_scene && !isPlaying(a_scene->GetFormID());
                });
                const auto scene = idle != scenes.end() ? (*idle)->GetFormID() : 0;
                const auto answer = RE::RadioManager::RadioSound(scene, *reference, *sounds[0], 0.0F);
                const bool played = isPlaying(scene);
                if (answer == NONE && !played) {
                    ++radio.deaf;
                    ++radio.next;
                    radio.since = 0;
                    return Step::next();
                }
                RE::RadioManager::StopSceneSounds(scene);
                const bool stopped = !isPlaying(scene);
                ctx.note("heard",
                    std::format("{:08X} at {:.1f}, after {} that aren't: answers {:08X} for the sound {:08X}, plays {}, stopped {}",
                        reference->GetFormID(),
                        transmitter->frequency,
                        radio.deaf,
                        answer,
                        sounds[0]->GetFormID(),
                        played,
                        stopped));
                return end(answer == sounds[0]->GetFormID() && played && stopped
                               ? Step::pass()
                               : Step::fail("RadioSound doesn't answer the sound it plays, or StopSceneSounds leaves it playing"));
            });
    }
}
