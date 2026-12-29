// Probes of constructors and of functions that work on one object: everything happens on memory of the probe's own, and the members are
// read directly after it.

#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSTypedItem.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSSystemUtility.h"
#include "RE/Bethesda/CombatObject.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/PipboyDataGroup.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/Havok/hkbAnimationBindingWithTriggers.h"
#include "RE/Havok/hkbCharacter.h"
#include "RE/NetImmerse/NiBillboardNode.h"
#include "RE/NetImmerse/NiCamera.h"
#include "RE/NetImmerse/NiController.h"
#include "RE/NetImmerse/NiFrustum.h"
#include "RE/NetImmerse/NiInterpolator.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_objects
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::className;
        using r32_common::forEachForm;

        // ----------------------------------------------------------------------------------------------------------- constructors

        /**
         * Memory of a class filled with a pattern, so that a constructor that writes less than it should leaves it there.
         */
        template <class T>
        struct Raw
        {
            alignas(16) std::array<std::uint8_t, sizeof(T)> bytes;

            Raw()
            {
                bytes.fill(0xCD);
            }

            T* operator->()
            {
                return reinterpret_cast<T*>(bytes.data());
            }
        };

        /**
         * The constructors of plain records: each argument has a value of its own and has to come out in the member named after it.
         */
        void judgeRecords(Tally& a_tally)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto handle = player->GetHandle();
            {
                // the player's own handle and a value: the constructor of another pair writes other members, or leaves the pattern
                Raw<RE::BGSPickPocket> pocket;
                const auto* made = pocket->ctor(player, 0x12345678);
                a_tally.check("BGSPickPocket::ctor", made == pocket.operator->() && pocket->victim == handle && pocket->value == 0x12345678, [&] {
                    return std::format("handle {:X}, value {:X}", pocket->victim.native_handle(), pocket->value);
                });
                (void)pocket->ctor(nullptr, 7);
                a_tally.check("BGSPickPocket::ctor", !pocket->victim && pocket->value == 7);
            }
            {
                // radius and height are of one type: the other way round, each would have the other's value
                Raw<RE::BGSAIWorldLocationRefRadius> place;
                const RE::NiPointer<RE::TESObjectREFR> reference(player);
                (void)place->ctor(reference, 1000.0F, 333.0F);
                a_tally.check("BGSAIWorldLocationRefRadius::ctor",
                    className(place.operator->()).contains("BGSAIWorldLocationRefRadius") && place->ref == handle && fEqual(place->radius, 1000.0F) &&
                        fEqual(place->height, 333.0F),
                    [&] {
                        return std::format("radius {}, height {}, class {}", place->radius, place->height, className(place.operator->()));
                    });
                // a lower height than the game's least is raised to it
                (void)place->ctor(reference, 1000.0F, 1.0F);
                a_tally.check("BGSAIWorldLocationRefRadius::ctor", place->height > 1.0F && place->height < 333.0F, [&] {
                    return std::format("height {} for 1", place->height);
                });
            }
            {
                // only addresses are kept, none is followed: a physics interface with a size of 0 isn't counted
                Blank<RE::hkbCharacter> character;
                alignas(16) std::array<std::byte, 0x40> physicsBytes{};
                auto* physics = reinterpret_cast<RE::hkbPhysicsInterface*>(physicsBytes.data());
                Raw<RE::hkbContext> context;
                (void)context->ctor(&*character, physics, nullptr);
                a_tally.check("hkbContext::ctor",
                    context->character == &*character && context->physicsInterface.get() == physics && !context->attachmentManager && !context->behavior &&
                        !context->eventTriggeredTransition);
                // given to the attachment manager as well, which is the third argument and not the second
                alignas(16) std::array<std::byte, 0x80> managerBytes{};
                auto* manager = reinterpret_cast<RE::hkbAttachmentManager*>(managerBytes.data());
                (void)context->ctor(nullptr, physics, manager);
                a_tally.check("hkbContext::ctor",
                    !context->character && context->attachmentManager == manager && *reinterpret_cast<RE::hkbPhysicsInterface**>(managerBytes.data() + 0x10) == physics);
            }
            {
                Raw<RE::hkbAnimationBindingWithTriggers> binding;
                const auto* made = binding->ctor();
                // the class by RTTI, and one reference as every Havok object starts with
                a_tally.check("hkbAnimationBindingWithTriggers::ctor",
                    made == binding.operator->() && className(made).contains("hkbAnimationBindingWithTriggers") &&
                        (*reinterpret_cast<const std::uint32_t*>(binding.bytes.data() + 8) & 0xFFFF) == 1,
                    [&] {
                        return className(made);
                    });
            }
            {
                // without a combat controller it is added to none
                Raw<RE::CombatAimController> aim;
                (void)aim->ctor(nullptr, static_cast<RE::CombatAimController::PRIORITY>(5));
                a_tally.check("CombatAimController::ctor",
                    className(aim.operator->()).contains("CombatAimController") && !aim->controller && aim->priority == 5 && aim->defaultPriority == 5 && aim->flags == 0 &&
                        !aim->target,
                    [&] {
                        return std::format("priority {}, default {}, class {}", aim->priority, aim->defaultPriority, className(aim.operator->()));
                    });
            }
#ifdef ENABLE_FALLOUT_VR
            {
                // 1.10.984 and later have it inlined. The two counts are of one type: the table takes the first, rounded up to a power of
                // two, and the array the second as it is
                auto* extra = static_cast<RE::ExtraCombinedRefs*>(RE::malloc(sizeof(RE::ExtraCombinedRefs)));
                (void)extra->ctor(20, 100);
                // the table's room, a number it keeps to itself
                const auto room = *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(extra) + 0x24);
                a_tally.check("ExtraCombinedRefs::ctor",
                    extra->GetExtraType() == RE::EXTRA_DATA_TYPE::kCellCombinedRefs && extra->combinedObjects.capacity() == 100 && extra->combinedObjects.empty() && room == 32,
                    [&] {
                        return std::format("room for {} objects and {} references", extra->combinedObjects.capacity(), room);
                    });
                delete extra;
            }
#endif
        }

        /**
         * A line of dialogue made from a response of the game's: its text and its speaker's idle are the response's.
         */
        void judgeResponse(Tally& a_tally)
        {
            const std::string binding = "DialogueResponse::ctor";
            std::size_t judged = 0;
            std::vector<RE::TESTopicInfo*> infos;
            forEachForm<RE::TESTopicInfo>([&](RE::TESTopicInfo& a_info) {
                if (infos.size() < 400) {
                    infos.push_back(&a_info);
                }
            });
            for (auto* info : infos) {
                auto* response = info->responses.head;
                const std::string text = response && response->GetResponseText() ? response->GetResponseText() : "";
                if (text.empty() || !info->parentTopic) {
                    continue;
                }
                auto line = std::make_unique<RE::DialogueResponse>();
                (void)line->ctor(info->parentTopic, info, RE::PlayerCharacter::GetSingleton(), response, info->parentTopic->ownerQuest);
                // the text comes from the fourth argument: a line made from another response has another one
                a_tally.check(binding, text == line->text.c_str() && line->speakerIdle == response->GetSpeakerIdle(), [&] {
                    return std::format("info {:X} says \"{}\", not \"{}\"", info->GetFormID(), line->text.c_str(), text);
                });
                if (++judged == 20) {
                    break;
                }
            }
        }

        REBENCH_PROBE("R38", "objects-made", Safety::Safe,
            { .kind = Kind::Call, .needs = { "world" }, .description = "Constructors on memory of the probe's own: each argument in the member named after it, the class by RTTI" },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeRecords(tally);
                judgeResponse(tally);
                return tally.result(ctx);
            });

        // -------------------------------------------------------------------------------------------------------- one object's work

        /**
         * A billboard node by its factory, and a sequence's weights put into two blends of the probe's own.
         */
        void judgeScene(Tally& a_tally)
        {
            if (const RE::NiPointer<RE::NiObject> object(RE::NiBillboardNode::CreateObject()); object) {
                // the factory of another class of node gives another RTTI; a wrong offset of the mode doesn't have the 1 it starts with
                const auto* node = static_cast<const RE::NiBillboardNode*>(object.get());
                a_tally.check("NiBillboardNode::CreateObject",
                    className(object.get()).contains("NiBillboardNode") && object->refCount == 1 &&
                        node->GetBillboardFlags().flags == static_cast<std::uint16_t>(RE::NiBillboardNode::FaceMode::kRotateAboutUp),
                    [&] {
                        return std::format("a {}, mode {}", className(object.get()), node->GetBillboardFlags().flags);
                    });
            }
#ifdef ENABLE_FALLOUT_VR
            // 1.10.984 and later have it inlined. The three numbers are alike in type and different in value
            Blank<RE::NiControllerSequence> sequence;
            std::array<Blank<RE::NiControllerSequence::InterpArrayItem>, 2> items;
            std::array<Blank<RE::NiBlendInterpolator>, 2> blends;
            std::array<Blank<RE::NiBlendInterpolator::InterpArrayItem>, 3> weights;
            blends[0]->interpCount = 2;
            blends[0]->interpArray = &*weights[0];
            blends[1]->interpCount = 1;
            blends[1]->singleIdx = 1;
            items[0]->blendInterp = &*blends[0];
            items[0]->blendIdx = 2;
            items[1]->blendInterp = &*blends[1];
            items[1]->blendIdx = 1;
            sequence->arraySize = 2;
            sequence->interpArray = &*items[0];
            sequence->SetInterpsWeightAndTime(0.25F, 0.5F, 7.5F);
            const auto& set = *weights[2];
            a_tally.check("NiControllerSequence::SetInterpsWeightAndTime",
                fEqual(set.weight, 0.25F) && fEqual(set.easeSpinner, 0.5F) && fEqual(set.updateTime, 7.5F) && fEqual(weights[0]->weight, 0.0F) &&
                    fEqual(blends[1]->singleTime, 7.5F),
                [&] {
                    return std::format("weight {}, ease {}, time {}, single time {}", set.weight, set.easeSpinner, set.updateTime, blends[1]->singleTime);
                });

            // a camera of the probe's own with a view for each eye: the frustum goes into the one around both
            if (const RE::NiPointer<RE::NiCamera> camera(RE::NiCamera::Create(2)); camera) {
                const RE::NiFrustum frustum{ -0.4F, 0.6F, 0.7F, -0.8F, 20.0F, 5000.0F, false };
                camera->SetOwnCombinedFrustum(frustum);
                // left, right, top, bottom, near and far, in this order
                const auto* seen = reinterpret_cast<const float*>(&camera->GetViewFrustum());
                a_tally.check("NiCamera::SetOwnCombinedFrustum",
                    fEqual(seen[0], -0.4F) && fEqual(seen[1], 0.6F) && fEqual(seen[2], 0.7F) && fEqual(seen[3], -0.8F) && fEqual(seen[5], 5000.0F) && seen[4] >= 20.0F,
                    [&] {
                        return std::format("({}, {}, {}, {}), near {}, far {}", seen[0], seen[1], seen[2], seen[3], seen[4], seen[5]);
                    });
            }
#endif
        }

        /**
         * The game's destructor of a hit lets go of the attack data the hit held; its lock functions lock and free a group's section.
         */
        void judgeHeld(Tally& a_tally)
        {
            RE::NiPointer<RE::BGSAttackData> attack;
            forEachForm<RE::TESRace>([&](RE::TESRace& a_race) {
                if (!attack && a_race.attackDataMap) {
                    for (const auto& [event, data] : a_race.attackDataMap->attackDataMap) {
                        if (data) {
                            attack = data;
                            break;
                        }
                    }
                }
            });
            if (attack) {
                const auto before = attack->refCount;
                std::uint32_t during = 0;
                {
                    RE::ScopedHitData hit;
                    hit->attackData = attack;
                    during = attack->refCount;
                }
                // a destructor of something else leaves the count where the hit put it
                a_tally.check("ScopedHitData::~ScopedHitData", during == before + 1 && attack->refCount == before, [&] {
                    return std::format("{} references before, {} during, {} after", before, during, attack->refCount);
                });
            }

            Blank<RE::PipboyDataGroup> group;
            auto& section = group->pipboyDataMutex;
            REX::W32::InitializeCriticalSectionAndSpinCount(&section, 0);
            const auto depth = [&] {
                return section.recursionCount;
            };
            group->LockDataGroup();
            const auto locked = depth();
            group->LockDataGroup();
            const auto twice = depth();
            group->UnlockDataGroup();
            const auto once = depth();
            group->UnlockDataGroup();
            // the system's own count of the section: the unlock at the lock's address counts up, a section elsewhere stays at 0
            a_tally.check("PipboyDataGroup::LockDataGroup", locked == 1 && twice == 2);
            a_tally.check("PipboyDataGroup::UnlockDataGroup", once == 1 && depth() == 0, [&] {
                return std::format("{} and {} deep after an unlock each", once, depth());
            });
            REX::W32::DeleteCriticalSection(&section);

            const auto* utility = RE::BSSystemUtility::QInstance();
            a_tally.check("BSSystemUtility::QInstance", utility && className(utility).contains("SystemUtility") && RE::BSSystemUtility::QInstance() == utility, [&] {
                return utility ? className(utility) : "null";
            });
        }

        REBENCH_PROBE("R38", "objects-work", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "Functions that work on one object, on objects of the probe's own: a factory, blend weights, a camera's frustum, the hit's destructor and the "
                               "Pip-Boy's lock",
            },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeScene(tally);
                judgeHeld(tally);
                return tally.result(ctx);
            });
    }
}
