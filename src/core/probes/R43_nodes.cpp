// Calls on nodes and objects of the bench's own: a scene's lights, a cell's markers, a plant, the local map's camera, a fight.

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/MovementController.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/NetImmerse/NiCamera.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiSwitchNode.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
#ifdef ENABLE_FALLOUT_VR
        constexpr bool IS_VR = true;
#else
        constexpr bool IS_VR = false;
#endif

        // ---- the lights of a scene

        /**
         * An own scene with a light on each of its three lists and one the shadows are gathered for: all three are queued to go, stay on
         * their lists until then, and the last is forgotten.
         */
        void judgeLights(Checks& a_tally)
        {
            // the scene takes no light out while this is false
            constexpr std::size_t TAKES_OUT = IS_VR ? 0x350 : 0x318;
            constexpr std::size_t GATHERED = IS_VR ? 0x280 : 0x240;
            constexpr std::size_t INDEX = 0x1B0;
            constexpr std::uint32_t NO_INDEX = 0xFF;
            static_assert(sizeof(RE::ShadowSceneNode) > TAKES_OUT);
            Blank<RE::ShadowSceneNode> own;
            Blank<RE::BSShadowLight> first;
            Blank<RE::BSShadowLight> second;
            Blank<RE::BSShadowLight> third;
            const std::array<RE::BSLight*, 3> lights{ &*first, &*second, &*third };
            std::uint32_t number = 1;
            for (auto* light : lights) {
                // one reference is the bench's, so that nothing deletes them; and each is around another light of the engine's
                light->refCount = 1;
                at<std::uintptr_t>(light, 0xB8) = number++;
            }
            at<bool>(&*own, TAKES_OUT) = true;
            const std::array lists{ &own->nonShadowLights, &own->shadowLights, &own->specialLights };
            for (std::size_t i = 0; i < lists.size(); ++i) {
                lists[i]->push_back(RE::NiPointer<RE::BSLight>(lights[i]));
            }
            auto& gathered = at<RE::BSTArray<RE::BSLight*>>(&*own, GATHERED);
            gathered.push_back(lights[1]);
            at<std::uint32_t>(lights[1], INDEX) = 3;

            own->RemoveAllLights();
            const auto& queue = own->queuedLightRemovals;
            const bool queued = queue.size() == lights.size() && std::ranges::equal(queue, lights, {}, [](const auto& a_light) {
                return a_light.get();
            });
            const bool stays = std::ranges::all_of(lists, [](const auto* a_list) {
                return a_list->size() == 1;
            });
            a_tally.check("ShadowSceneNode::RemoveAllLights", queued && stays && gathered.size() == 1 && !gathered[0] && at<std::uint32_t>(lights[1], INDEX) == NO_INDEX, [&] {
                return std::format("{} are queued, still on their lists {}, the gathered one is {}, its index {}",
                    queue.size(),
                    stays,
                    gathered[0] ? "kept" : "forgotten",
                    at<std::uint32_t>(lights[1], INDEX));
            });
            for (auto* list : { lists[0], lists[1], lists[2], &own->queuedLightRemovals }) {
                list->clear();
                list->shrink_to_fit();
            }
            gathered.clear();
            gathered.shrink_to_fit();
        }

        // ---- the markers of a cell

        /**
         * A reference that answers with its 3D.
         */
        struct OwnReference
        {
            Blank<RE::TESObjectREFR> form;
            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
        };

        RE::NiAVObject* giveNode(OwnReference* a_reference)
        {
            return a_reference->node.get();
        }

        /**
         * An own cell with a marker, something else and a marker without 3D: only the first is hidden and shown again.
         */
        void judgeMarkers(Checks& a_tally)
        {
            constexpr std::size_t GET_3D = 0x8C;
            static const REL::Relocation<RE::TESBoundObject**> marker{ REL::RelocationID(598906, 2690889, 598906, 4798182) };
            std::array<std::uintptr_t, 0x100> table{};
            table[GET_3D] = reinterpret_cast<std::uintptr_t>(&giveNode);
            Blank<RE::TESBoundObject> otherBase;
            std::array<OwnReference, 3> references;
            for (auto& reference : references) {
                at<const void*>(&*reference.form, 0) = table.data();
                reference.form->refCount = 1;
                reference.form->data.objectReference = *marker;
            }
            references[1].form->data.objectReference = &*otherBase;
            const auto kept = references[2].node;
            references[2].node = nullptr;
            Blank<RE::TESObjectCELL> cell;
            for (auto& reference : references) {
                cell->references.push_back(RE::NiPointer<RE::TESObjectREFR>(&*reference.form));
            }
            for (const bool hides : { true, false }) {
                cell->SetCullCellMarkers(hides);
                a_tally.answer("TESObjectCELL::SetCullCellMarkers", references[0].node->GetAppCulled(), hides, [] {
                    return std::string("whether the marker is hidden");
                });
                a_tally.check("TESObjectCELL::SetCullCellMarkers", !references[1].node->GetAppCulled(), "another reference is hidden");
            }
            cell->references.clear();
            cell->references.shrink_to_fit();
        }

        // ---- a plant's two forms

        /**
         * An own plant whose 3D has a switch with two children: the switch goes to the second when the plant is harvested, and back. A
         * reference to something else leaves it alone.
         */
        void judgePlant(Checks& a_tally)
        {
            constexpr auto BINDING = "TESProduceForm::UpdateProduce3D";
            constexpr std::uint32_t HARVESTED = 1U << 13;
            constexpr std::size_t GET_RTTI = 2;
            constexpr std::int32_t NONE = -1;
            // a plain node in the room of a switch, that says it is one: the engine frees it as it was made
            void* const room = RE::calloc(1, sizeof(RE::NiSwitchNode));
            auto* const plain = ::new (room) RE::NiNode(2);
            auto* const choice = reinterpret_cast<RE::NiSwitchNode*>(plain);
            const RE::NiPointer<RE::NiNode> root(new RE::NiNode(1));
            root->AttachChild(plain, true);
            plain->AttachChild(new RE::NiNode(0), true);
            plain->AttachChild(new RE::NiNode(0), true);
            auto& index = choice->GetSwitchRuntimeData().index;
            Blank<RE::TESObjectREFR> plant;
            Blank<RE::TESBoundObject> base;
            plant->data.objectReference = &*base;

            struct Case
            {
                RE::ENUM_FORM_ID type;
                bool harvested;
                std::int32_t wanted;
            };

            {
                OwnVtable<0x48> table(plain);
                table.set(
                    GET_RTTI,
                    +[](void*) {
                        static const REL::Relocation<const RE::NiRTTI*> rtti{ RE::NiSwitchNode::Ni_RTTI };
                        return rtti.get();
                    });
                for (const auto& one : { Case{ RE::ENUM_FORM_ID::kFLOR, false, 0 }, Case{ RE::ENUM_FORM_ID::kFLOR, true, 1 }, Case{ RE::ENUM_FORM_ID::kMISC, true, NONE } }) {
                    base->formType = one.type;
                    plant->formFlags = one.harvested ? HARVESTED : 0;
                    index = NONE;
                    RE::TESProduceForm::UpdateProduce3D(*plant, root.get(), false);
                    a_tally.check(BINDING, index == one.wanted, [&] {
                        return std::format("a reference of form type {:#x}, harvested {}: the switch is at {}, not {}",
                            std::to_underlying(one.type),
                            one.harvested,
                            index,
                            one.wanted);
                    });
                }
            }
        }

        // ---- the local map's camera

        /**
         * An own local map while none is there: three corners of what its camera sees, by the camera's place, its axes and its frustum.
         */
        void judgeMapCorners(Checks& a_tally)
        {
            constexpr auto BINDING = "nsPipboy_LocalMap::GetLocalMapCameraExtents";
            constexpr std::size_t ROOT = 0x1A0 + 0x20;
            constexpr std::size_t CAMERA = 0x1F8;
            static const REL::Relocation<void**> openMap{ REL::RelocationID(717197, 2696849, 717197, 4804221) };
            if (*openMap) {
                return a_tally.leave({ BINDING }, "a local map is open");
            }
            const RE::NiPoint3 before(-1.0F, -2.0F, -3.0F);
            std::array corners{ before, before, before };
            RE::nsPipboy_LocalMap::GetLocalMapCameraExtents(corners[0], corners[1], corners[2]);
            a_tally.check(BINDING,
                std::ranges::all_of(corners,
                    [&](const RE::NiPoint3& a_corner) {
                        return isNear((a_corner - before).Length(), 0.0F);
                    }),
                "without a map the places change");

            // the frustum in the engine's order: left, right, top, bottom
            std::array<float, 8> frustum{ -30.0F, 50.0F, 20.0F, -10.0F, 1.0F, 100.0F };
            Blank<RE::NiCamera> camera;
            const RE::NiPoint3 up(0.0F, 0.6F, 0.8F);
            const RE::NiPoint3 right(1.0F, 0.0F, 0.0F);
            const RE::NiPoint3 place(1000.0F, 2000.0F, 300.0F);
            at<RE::NiPoint3>(&*camera, 0x80) = up;
            at<RE::NiPoint3>(&*camera, 0x90) = right;
            at<RE::NiPoint3>(&*camera, 0xA0) = place;
            if constexpr (IS_VR) {
                at<const float*>(&*camera, 0x1A0) = frustum.data();
            } else {
                std::ranges::copy(frustum, &at<float>(&*camera, 0x160));
            }
            // the root's place isn't the origin: the engine would set up the camera first
            const RE::NiPointer<RE::NiNode> root(new RE::NiNode(0));
            root->local.translate = place;
            alignas(16) std::array<std::byte, sizeof(RE::LocalMapRenderer)> map{};
            at<void*>(map.data(), ROOT) = root.get();
            at<void*>(map.data(), CAMERA) = &*camera;
            {
                const Swapped swap(*openMap, static_cast<void*>(map.data()));
                RE::nsPipboy_LocalMap::GetLocalMapCameraExtents(corners[0], corners[1], corners[2]);
            }
            const std::array wanted{ place + right * frustum[0] + up * frustum[2], place + right * frustum[1] + up * frustum[2], place + right * frustum[0] + up * frustum[3] };
            for (std::size_t i = 0; i < wanted.size(); ++i) {
                a_tally.check(BINDING, (corners[i] - wanted[i]).Length() < 0.01F, [&] {
                    return std::format("corner {} is at ({}, {}, {}), not ({}, {}, {})", i, corners[i].x, corners[i].y, corners[i].z, wanted[i].x, wanted[i].y, wanted[i].z);
                });
            }
        }

        // ---- an actor that isn't one

        /**
         * A controller that hands out one goal, and the goal, which counts how often it is cleared.
         */
        struct OwnMovement
        {
            const std::uintptr_t* vtable = nullptr;
            std::uint32_t references = 5;
            std::uint32_t asked = 0;
            OwnMovement* goal = nullptr;
            std::uint32_t cleared = 0;
        };

        void* giveGoal(OwnMovement* a_controller, const void*)
        {
            ++a_controller->asked;
            return a_controller->goal;
        }

        void clearGoal(OwnMovement* a_goal)
        {
            ++a_goal->cleared;
        }

        /**
         * The path is dropped by clearing the goal of the actor's movement controller; without one, or without a controller, nothing happens.
         */
        void judgePath(Checks& a_tally)
        {
            constexpr std::size_t GET_INTERFACE = 3;
            constexpr std::size_t CLEAR = 4;
            std::array<std::uintptr_t, 0x20> controls{};
            std::array<std::uintptr_t, 0x20> clears{};
            controls[GET_INTERFACE] = reinterpret_cast<std::uintptr_t>(&giveGoal);
            clears[CLEAR] = reinterpret_cast<std::uintptr_t>(&clearGoal);
            OwnMovement goal{ .vtable = clears.data() };
            OwnMovement controller{ .vtable = controls.data() };
            Blank<RE::Actor> actor;
            Blank<RE::ActorMover> mover;
            at<void*>(&*mover, 8) = &*actor;

            struct Case
            {
                OwnMovement* controller;
                OwnMovement* goal;
                std::uint32_t asked;
                std::uint32_t cleared;
            };

            for (const auto& one : { Case{ nullptr, &goal, 0, 0 }, Case{ &controller, nullptr, 1, 0 }, Case{ &controller, &goal, 2, 1 } }) {
                at<void*>(&actor->movementController, 0) = one.controller;
                controller.goal = one.goal;
                mover->ClearPath();
                a_tally.check("ActorMover::ClearPath", controller.asked == one.asked && goal.cleared == one.cleared && controller.references == 5, [&] {
                    return std::format("controller {}, goal {}: asked {} times, cleared {} times, {} references",
                        one.controller != nullptr,
                        one.goal != nullptr,
                        controller.asked,
                        goal.cleared,
                        controller.references);
                });
            }
            at<void*>(&actor->movementController, 0) = nullptr;
        }

        /**
         * The stance a fighter is to take, on own controls of nobody: 0 becomes the first, and what he counts as having waits for an actor.
         */
        void judgeStance(Checks& a_tally)
        {
            Blank<RE::CombatController> own;
            own->stance = 7;
            for (const std::uint32_t stance : { 2U, 5U, 0U, 3U }) {
                own->ChangeStance(stance);
                const auto wanted = stance == 0 ? 1U : stance;
                a_tally.check("CombatController::ChangeStance", own->desiredStance == wanted && own->stance == 7, [&] {
                    return std::format("asked for {}: the wanted stance is {}, the taken one {}", stance, own->desiredStance, own->stance);
                });
            }
        }

        bool s_fights = false;

        bool sayFights(void*)
        {
            return s_fights;
        }

        void ignoreChange(void*, std::uint32_t)
        {}

        /**
         * An own player who draws after a yield: the faction he yielded to notes the time only in a fight and after a yield.
         */
        void judgeResistance(Checks& a_tally)
        {
            constexpr std::size_t FIGHTS = IS_VR ? 0xFF : 0xFE;
            constexpr std::size_t FLAGS = IS_VR ? 0x129F : 0xDFF;
            constexpr std::size_t CRIME_FACTION = 0x60;
            constexpr std::size_t ADD_CHANGE = 0x0D;
            constexpr std::uint8_t HAS_YIELDED = 4;
            constexpr float NEVER = -777.0F;
            std::array<std::uintptr_t, 0x140> actorTable{};
            std::array<std::uintptr_t, 0x80> factionTable{};
            actorTable[FIGHTS] = reinterpret_cast<std::uintptr_t>(&sayFights);
            factionTable[ADD_CHANGE] = reinterpret_cast<std::uintptr_t>(&ignoreChange);
            Blank<RE::PlayerCharacter> own;
            Blank<RE::TESFaction> faction;
            std::array<std::uintptr_t, 0x20> crime{};
            at<const void*>(&*own, 0) = actorTable.data();
            at<const void*>(&*faction, 0) = factionTable.data();
            at<void*>(crime.data(), CRIME_FACTION) = &*faction;

            struct Case
            {
                bool fights;
                bool yielded;
                bool crime;
                bool notes;
            };

            for (const auto& one : { Case{ false, true, true, false }, Case{ true, false, true, false }, Case{ true, true, false, false }, Case{ true, true, true, true } }) {
                s_fights = one.fights;
                at<std::uint8_t>(&*own, FLAGS) = one.yielded ? HAS_YIELDED : 0;
                own->resistArrestCrime = one.crime ? reinterpret_cast<RE::Crime*>(crime.data()) : nullptr;
                faction->resistArrestTimeStamp.timeStamp = NEVER;
                own->YieldOrResistArrest(false);
                const auto stamp = faction->resistArrestTimeStamp.timeStamp;
                a_tally.check("PlayerCharacter::YieldOrResistArrest", isNear(stamp, one.notes ? RE::AITimer::fTimer() : NEVER), [&] {
                    return std::format("in a fight {}, yielded {}, a crime {}: the faction's time is {} at {}", one.fights, one.yielded, one.crime, stamp, RE::AITimer::fTimer());
                });
            }
            own->resistArrestCrime = nullptr;
        }

        // ---- the state of the alias fills

        /**
         * What the fills of conditional aliases share, two blocks of it: a place and two flags of each are filled in and are empty after it.
         */
        void judgeAliasState(Checks& a_tally)
        {
            static const REL::Relocation<void**> firstPlace{ REL::RelocationID(1336228, 2662426) };
            static const REL::Relocation<std::uint16_t*> firstFlags{ REL::RelocationID(810470, 2662436) };
            static const REL::Relocation<void**> secondPlace{ REL::RelocationID(1149821, 2662442) };
            static const REL::Relocation<std::uint16_t*> secondFlags{ REL::RelocationID(623958, 2662452) };
            constexpr std::uint16_t BOTH = 0x0101;
            if (*firstPlace || *secondPlace) {
                return a_tally.leave({ "TESQuest::ClearConditionalAliasStateData" }, "a fill is under way");
            }
            static std::uintptr_t s_something = 0;
            *firstPlace = *secondPlace = &s_something;
            *firstFlags = *secondFlags = BOTH;
            const bool filled = *firstPlace && *secondPlace && *firstFlags == BOTH && *secondFlags == BOTH;
            RE::TESQuest::ClearConditionalAliasStateData();
            a_tally.check("TESQuest::ClearConditionalAliasStateData", filled && !*firstPlace && !*secondPlace && *firstFlags == 0 && *secondFlags == 0, [&] {
                return std::format("places {} and {}, flags {:#x} and {:#x} are left", *firstPlace != nullptr, *secondPlace != nullptr, *firstFlags, *secondFlags);
            });
        }

        Step ownNodes(Context& ctx)
        {
            Checks tally;
            judgeLights(tally);
            judgeMarkers(tally);
            judgePlant(tally);
            judgeMapCorners(tally);
            judgePath(tally);
            judgeStance(tally);
            judgeResistance(tally);
            judgeAliasState(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-nodes", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an own scene's lights, a cell's markers, a plant, a local map's camera and actors that aren't in the world do as their functions say",
            },
            ownNodes);
    }
}
