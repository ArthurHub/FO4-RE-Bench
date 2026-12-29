// What the game says of references and cells, against the members and the extra data it says it from, over every one the
// session has; and the extra data's own functions on a list of the probe's.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSBaseAliases.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSMultiBound.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_refs
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using r32_common::forEachForm;
        using Extra = RE::EXTRA_DATA_TYPE;

        // ------------------------------------------------------------------------------------- the extra data of a list of ours

        /**
         * A form of class T that a_holds says yes to, null when there is none.
         */
        template <class T, class Holds>
        T* findForm(const Holds& a_holds)
        {
            T* found = nullptr;
            forEachForm<T>([&](T& a_form) {
                found = !found && a_holds(a_form) ? &a_form : found;
            });
            return found;
        }

        /**
         * Getters that give a member of one extra: null without it, then the very thing put there. Each fails when it reads another extra's
         * type (the list has only the one) or another member of it (the rest is zero).
         */
        void plainExtras(Tally& a_tally, RE::ExtraDataList& a_list)
        {
            a_tally.pointer("ExtraDataList::GetPrimitive", a_list.GetPrimitive(), static_cast<void*>(nullptr));
            auto* primitive = makeExtra<RE::ExtraPrimitive>();
            // any address will do: the getter hands it on. It goes back to null before the extra would delete it
            primitive->primitive = reinterpret_cast<RE::BGSPrimitive*>(&a_list);
            a_list.AddExtra(primitive);
            a_tally.pointer("ExtraDataList::GetPrimitive", a_list.GetPrimitive(), &a_list);
            primitive->primitive = nullptr;

            a_tally.pointer("ExtraDataList::GetEnchantment", a_list.GetEnchantment(), static_cast<void*>(nullptr));
            auto* enchantment = findForm<RE::EnchantmentItem>([](const auto&) {
                return true;
            });
            auto* enchanted = makeExtra<RE::ExtraEnchantment>();
            enchanted->enchantment = enchantment;
            a_list.AddExtra(enchanted);
            a_tally.pointer("ExtraDataList::GetEnchantment", a_list.GetEnchantment(), enchantment);

            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            a_tally.answer("ExtraDataList::GetOpenCloseActivateRef", static_cast<bool>(a_list.GetOpenCloseActivateRef()), false);
            auto* opener = makeExtra<RE::ExtraOpenCloseActivateRef>();
            opener->activateRef = player;
            a_list.AddExtra(opener);
            a_tally.answer("ExtraDataList::GetOpenCloseActivateRef", a_list.GetOpenCloseActivateRef() == player, true);

            const auto isEmptyName = a_list.GetTeleportName().empty();
            a_tally.answer("ExtraDataList::GetTeleportName", !isEmptyName, false);
            auto* message = findForm<RE::BGSMessage>([](const RE::BGSMessage& a_message) {
                return !std::string_view(a_message.GetFullName() ? a_message.GetFullName() : "").empty();
            });
            if (message) {
                auto* name = makeExtra<RE::ExtraTeleportName>();
                name->message = message;
                a_list.AddExtra(name);
                const std::string_view given = a_list.GetTeleportName();
                a_tally.answer("ExtraDataList::GetTeleportName", given == message->GetFullName(), true, [&] {
                    return std::format("'{}', the message is '{}'", given, message->GetFullName());
                });
            }

            // the binding calls the result a material swap; it is the model the extra has
            RE::TESModel model;
            a_list.SetModelSwap(&model, enchantment);
            const auto* swap = a_list.GetByType<RE::ExtraModelSwap>();
            const auto isModel = static_cast<const void*>(a_list.GetModelSwap()) == &model;
            a_tally.check("the result of GetModelSwap is ExtraModelSwap::model, a TESModel", swap && swap->model == &model && isModel);
            a_list.SetModelSwap(nullptr, nullptr);
        }

        /**
         * Extras that hold references. The player and another reference stand in for rooms, planes and parents: only their handles count.
         */
        void linkedExtras(Tally& a_tally, RE::ExtraDataList& a_list, RE::TESObjectREFR& a_other)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto first = player->GetHandle();
            const auto second = a_other.GetHandle();

            // four planes, two of them linked, each to another reference: an index that counts from one, or from the other end, fails
            a_tally.answer("ExtraDataList::GetLinkedPlaneRef", static_cast<bool>(a_list.GetLinkedPlaneRef(0)), false);
            const std::array<RE::ObjectRefHandle, 4> planes{ first, RE::ObjectRefHandle{}, second, RE::ObjectRefHandle{} };
            auto* data = RE::malloc(sizeof(planes));
            std::memcpy(data, planes.data(), sizeof(planes));
            a_list.SetOcclusionPlaneLinkedRefData(static_cast<RE::OcclusionPlaneLinkedRefData*>(data));
            for (std::int32_t i = 0; i < static_cast<std::int32_t>(planes.size()); ++i) {
                const bool isSame = a_list.GetLinkedPlaneRef(i) == planes[static_cast<std::size_t>(i)];
                a_tally.answer("ExtraDataList::GetLinkedPlaneRef", isSame, true, [&] {
                    return std::format("side {}", i);
                });
            }
            a_list.SetOcclusionPlaneLinkedRefData(nullptr);

            // a linked portal isn't a room; a linked room without data of its own is the master; a room that is a master itself has none
            a_tally.answer("ExtraDataList::GetMasterRoom", static_cast<bool>(a_list.GetMasterRoom()), false);
            a_list.AddRoomLinkedPortalRef(second);
            a_tally.answer("ExtraDataList::GetMasterRoom", static_cast<bool>(a_list.GetMasterRoom()), false, [] {
                return std::string("with a portal only");
            });
            a_list.AddRoomLinkedRoomRef(first);
            a_tally.answer("ExtraDataList::GetMasterRoom", a_list.GetMasterRoom() == first, true, [] {
                return std::string("with a room linked");
            });
            a_list.SetRoomIsMaster(true);
            a_tally.answer("ExtraDataList::GetMasterRoom", static_cast<bool>(a_list.GetMasterRoom()), false, [] {
                return std::string("as a master room");
            });

            // the entry of the parent asked for, not the first or the last one
            const auto parentOf = [&](RE::TESObjectREFR* a_parent) {
                const auto* entry = a_list.GetActivateData(a_parent);
                return entry ? entry->parent : RE::ObjectRefHandle{};
            };
            a_tally.answer("ExtraDataList::GetActivateData", static_cast<bool>(parentOf(player)), false);
            a_list.AddActivateParent(player);
            a_tally.answer("ExtraDataList::GetActivateData", static_cast<bool>(parentOf(&a_other)), false);
            a_list.AddActivateParent(&a_other);
            a_tally.answer("ExtraDataList::GetActivateData", parentOf(player) == first, true);
            a_tally.answer("ExtraDataList::GetActivateData", parentOf(&a_other) == second, true);

            // of two children the one named goes and the other stays
            const auto children = [&] {
                std::vector<RE::ObjectRefHandle> handles;
                if (const auto* extra = a_list.GetByType<RE::ExtraAttachRefChildren>()) {
                    for (const auto& handle : extra->children) {
                        if (handle) {
                            handles.push_back(handle);
                        }
                    }
                }
                return handles;
            };
            a_list.AddAttachRefChild(first);
            a_list.AddAttachRefChild(second);
            const auto before = children();
            a_list.RemoveAttachRefChild(first);
            const auto after = children();
            a_tally.check("ExtraDataList::RemoveAttachRefChild", before.size() == 2 && after.size() == 1 && after.front() == second, [&] {
                return std::format("{} children, then {}", before.size(), after.size());
            });
            a_list.RemoveAttachRefChild(second);
            a_tally.check("ExtraDataList::RemoveAttachRefChild", children().empty());
        }

        /**
         * An alias that is a quest object and one that isn't, each put on the list by the engine's own function. Fails for a function that
         * says whether there is any alias, and for one that reads another flag of it.
         */
        void questAliases(Tally& a_tally, RE::ExtraDataList& a_plain, RE::ExtraDataList& a_quest)
        {
            RE::TESQuest* quests[2]{};
            RE::BGSRefAlias* aliases[2]{};
            forEachForm<RE::TESQuest>([&](RE::TESQuest& a_form) {
                for (auto* alias : a_form.aliases) {
                    const std::size_t index = alias && alias->IsQuestObject() ? 1 : 0;
                    if (alias && !aliases[index] && alias->QType() == "Ref") {
                        aliases[index] = reinterpret_cast<RE::BGSRefAlias*>(alias);
                        quests[index] = &a_form;
                    }
                }
            });
            a_tally.answer("ExtraDataList::HasQuestObjectAlias", a_plain.HasQuestObjectAlias(), false);
            if (!aliases[0] || !aliases[1]) {
                return;
            }
            a_plain.AddAliasToExtraInstanceArray(quests[0], aliases[0], nullptr);
            a_tally.answer("ExtraDataList::HasQuestObjectAlias", a_plain.HasQuestObjectAlias(), false, [] {
                return std::string("with an alias that isn't a quest object");
            });
            a_quest.AddAliasToExtraInstanceArray(quests[1], aliases[1], nullptr);
            a_tally.answer("ExtraDataList::HasQuestObjectAlias", a_quest.HasQuestObjectAlias(), true);
        }

        /**
         * The three setters of what a room is culled by: the extra holds what was given, with a reference to it where it counts them, and
         * null takes the extra out and gives the reference back. Fails for a neighbour (each adds another extra) and for a setter that
         * doesn't count.
         */
        void ownedExtras(Tally& a_tally, RE::ExtraDataList& a_list)
        {
            const RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
            const auto counted = [&](const std::string_view a_binding, const Extra a_type, const auto& a_set, const auto& a_held) {
                const auto before = node->refCount;
                a_set(node.get());
                const bool isSet = a_list.GetByType(a_type) && a_held() == static_cast<const void*>(node.get()) && node->refCount == before + 1;
                a_set(static_cast<RE::NiNode*>(nullptr));
                a_tally.check(a_binding, isSet && !a_list.GetByType(a_type) && node->refCount == before, [&] {
                    return std::format("held {}, then {} references more than before", isSet, node->refCount - before);
                });
            };
            // the extras count any object of the scene the same way, so a plain node will do for a multibound and a room
            counted(
                "ExtraDataList::SetMultiBound",
                RE::ExtraMultiBound::TYPE,
                [&](RE::NiNode* a_node) {
                    a_list.SetMultiBound(reinterpret_cast<RE::BSMultiBound*>(a_node));
                },
                [&] {
                    return static_cast<const void*>(a_list.GetByType<RE::ExtraMultiBound>()->multiBound.get());
                });
            counted(
                "ExtraDataList::SetRoom",
                Extra::kRoom,
                [&](RE::NiNode* a_node) {
                    a_list.SetRoom(reinterpret_cast<RE::BSMultiBoundRoom*>(a_node));
                },
                [&] {
                    return static_cast<const void*>(a_list.GetByType<RE::ExtraRoom>()->room.get());
                });

            constexpr std::size_t DATA_AT = 0x18;
            constexpr std::size_t DATA_SIZE = 0x40;
            auto* data = RE::malloc(DATA_SIZE);
            std::memset(data, 0, DATA_SIZE);
            a_list.SetMultiBoundData(static_cast<RE::MultiBoundMarkerData*>(data));
            const auto* extra = reinterpret_cast<const std::byte*>(a_list.GetByType(RE::ExtraMultiBoundData::TYPE));
            const bool isHeld = extra && *reinterpret_cast<void* const*>(extra + DATA_AT) == data;
            a_list.SetMultiBoundData(nullptr);
            a_tally.check("ExtraDataList::SetMultiBoundData", isHeld && !a_list.GetByType(RE::ExtraMultiBoundData::TYPE), [&] {
                return std::format("the extra {} the data", isHeld ? "held" : "didn't hold");
            });
        }

        REBENCH_PROBE("R38", "refs-own-list", Safety::Safe,
            { .kind = Kind::Call, .needs = { "world" }, .description = "Getters and setters of extra data on lists of the probe's own, which hold nothing else" },
            [](Context& ctx) -> Step {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* other = findForm<RE::TESObjectREFR>([&](RE::TESObjectREFR& a_reference) {
                    return &a_reference != player && !a_reference.IsDeleted() && a_reference.GetObjectReference();
                });
                if (!other) {
                    return Step::skip("no reference beside the player");
                }
                Tally tally;
                std::array<RE::ExtraDataList*, 3> lists{ new RE::ExtraDataList(), new RE::ExtraDataList(), new RE::ExtraDataList() };
                plainExtras(tally, *lists[0]);
                ownedExtras(tally, *lists[0]);
                linkedExtras(tally, *lists[1], *other);
                questAliases(tally, *lists[1], *lists[2]);
                for (auto* list : lists) {
                    destroyList(list);
                }
                return tally.result(ctx);
            });

        // --------------------------------------------------------------------------------------------------- every reference

        std::string named(const RE::TESForm& a_form)
        {
            return std::format("{:08X}", a_form.GetFormID());
        }

        /**
         * The level of a base actor: its own, or the player's times its thousandths, kept between its two limits.
         */
        std::uint16_t levelOf(const RE::TESNPC& a_npc)
        {
            const auto& data = a_npc.actorData;
            if (!data.actorBaseFlags.all(RE::ACTOR_BASE_DATA::Flag::kPCLevelMult)) {
                return data.level;
            }
            const auto* player = RE::PlayerCharacter::GetSingleton()->GetObjectReference()->As<RE::TESNPC>();
            const auto level = static_cast<std::uint16_t>(static_cast<float>(player->actorData.level) * (static_cast<float>(data.level) * 0.001f));
            if (data.calcLevelMin != 0 && level < data.calcLevelMin) {
                return data.calcLevelMin;
            }
            return data.calcLevelMax != 0 && level > data.calcLevelMax ? data.calcLevelMax : level;
        }

        /**
         * What a light reference says of itself: its own light data where it has a value, else its base's; 0 for anything else. The two fail
         * for each other wherever the light data holds two values.
         */
        void light(Tally& a_tally, RE::TESObjectREFR& a_reference, const RE::TESBoundObject& a_base)
        {
            const auto* lamp = a_base.As<RE::TESObjectLIGH>();
            const auto* own = a_reference.extraList ? a_reference.extraList->GetByType<RE::ExtraLightData>() : nullptr;
            const float cap = own ? own->data.endDistanceCap : 0.0f;
            const float clip = own ? own->data.spotNear : 0.0f;
            const float givenCap = a_reference.GetEndDistanceCap();
            const float givenClip = a_reference.GetLightSpotNearClip();
            const float wantedCap = !lamp ? 0.0f : std::abs(cap) > 0.0f ? cap : a_reference.GetRadius();
            const float wantedClip = !lamp ? 0.0f : std::abs(clip) > 0.0f ? clip : lamp->data.nearDistance;
            a_tally.answer("TESObjectREFR::GetEndDistanceCap", fEqual(givenCap, wantedCap, 0.01f), true, [&] {
                return std::format("{}: {}, not {}", named(a_reference), givenCap, wantedCap);
            });
            a_tally.answer("TESObjectREFR::GetLightSpotNearClip", fEqual(givenClip, wantedClip, 0.01f), true, [&] {
                return std::format("{}: {}, not {}", named(a_reference), givenClip, wantedClip);
            });
            if (std::abs(wantedCap) > 0.0f) {
                a_tally.answer("TESObjectREFR::GetEndDistanceCap", givenCap < 0.0001f && givenCap > -0.0001f, false);
            }
            if (std::abs(wantedClip) > 0.0f) {
                a_tally.answer("TESObjectREFR::GetLightSpotNearClip", givenClip < 0.0001f && givenClip > -0.0001f, false);
            }
        }

        /**
         * Every reference the game has in memory: the persistent ones of the world and those of the loaded cells. Each question is compared
         * with the member or the extra it stands for, found by walking the list, and counts only when both answers were seen.
         */
        Step everyReference(Context& ctx)
        {
            constexpr std::uint32_t PERSISTENT = 1u << 10;
            constexpr std::uint16_t FOR_GOOD = 1u << 6;
            constexpr std::uint32_t OPEN = 8;
            constexpr std::uint32_t OPEN_CHANGED = 0x400000;
            std::vector<RE::TESObjectREFR*> references;
            forEachForm<RE::TESObjectREFR>([&](RE::TESObjectREFR& a_reference) {
                if (!a_reference.IsDeleted() && a_reference.GetObjectReference()) {
                    references.push_back(&a_reference);
                }
            });
            Tally tally;
            auto* saved = RE::BGSSaveLoadGame::GetSingleton();
            for (auto* reference : references) {
                const auto& base = *reference->GetObjectReference();
                const auto seen = [&] {
                    return std::format("{} of {}", named(*reference), named(base));
                };
                const auto* extras = reference->extraList.get();

                // fails for another getter of a marker, which gives its name or its flags
                const auto* marker = extras ? extras->GetByType<RE::ExtraMapMarker>() : nullptr;
                tally.pointer("TESObjectREFR::GetMapMarkerData", reference->GetMapMarkerData(), marker ? marker->mapMarkerData : nullptr, seen);

                // the two split the persistent references between them: each fails on the other's
                const bool isForGood = (reference->inGameFormFlags & FOR_GOOD) != 0;
                const bool persists = (reference->GetFormFlags() & PERSISTENT) != 0;
                tally.answer("TESObjectREFR::GetPermanentlyPersistent", reference->GetPermanentlyPersistent(), isForGood, seen);
                tally.answer("TESObjectREFR::GetTemporarilyPersistent", reference->GetTemporarilyPersistent(), persists && !isForGood, seen);

                // the ref type of the base object, not of the reference: fails for GetLocationRefType, which reads the reference's extra
                const auto* forced = base.As<RE::BGSForcedLocRefType>();
                tally.pointer("TESObjectREFR::GetBaseLocationRefType", reference->GetBaseLocationRefType(), forced ? forced->forcedType : nullptr, seen);

                const bool isLeveled = extras && extras->GetByType(Extra::kLeveledCreature);
                tally.answer("TESObjectREFR::HasLeveledCreatureCalced", reference->HasLeveledCreatureCalced(), isLeveled && base.Is(RE::ENUM_FORM_ID::kNPC_), seen);

                if (reference->Is(RE::ENUM_FORM_ID::kACHR)) {
                    if (const auto* npc = base.As<RE::TESNPC>()) {
                        const auto wanted = levelOf(*npc);
                        tally.check("TESObjectREFR::GetCalcLevel", reference->GetCalcLevel() == wanted, [&] {
                            return std::format("{}: level {}, not {}", seen(), reference->GetCalcLevel(), wanted);
                        });
                    }
                }
                light(tally, *reference, base);

                if (base.Is(RE::ENUM_FORM_ID::kDOOR)) {
                    const bool isOpen = reference->extraList && reference->extraList->GetAction(OPEN);
                    const bool wasChanged = saved && saved->GetChange(reference, OPEN_CHANGED);
                    tally.answer("TESObjectREFR::GetOriginalOpenByDefaultState", reference->GetOriginalOpenByDefaultState(), isOpen != wasChanged, seen);
                }
            }
            ctx.note("references", std::to_string(references.size()));
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "refs-every", Safety::Safe,
            { .kind = Kind::Call,
                .needs = { "world" },
                .description = "What every reference in memory says of its persistence, level, light, marker and lock, against its members" },
            [](Context& ctx) -> Step {
                return everyReference(ctx);
            });

        // ----------------------------------------------------------------------------------------------------- cells and worlds

        /**
         * The cell's questions over every cell in memory. Each stands for one extra, and is wrong when it reads another's.
         */
        void everyCell(Tally& a_tally)
        {
            std::vector<RE::TESObjectCELL*> cells;
            forEachForm<RE::TESObjectCELL>([&](RE::TESObjectCELL& a_cell) {
                if (a_cell.extraList) {
                    cells.push_back(&a_cell);
                }
            });
            for (auto* cell : cells) {
                const auto seen = [&] {
                    return named(*cell);
                };
                auto& extras = *cell->extraList;
                const auto* detached = extras.GetByType<RE::ExtraDetachTime>();
                const auto time = cell->GetDetachTime();
                a_tally.answer("TESObjectCELL::GetDetachTime", time != 0, detached && detached->detachTime != 0, seen);
                a_tally.check("TESObjectCELL::GetDetachTime", time == (detached ? detached->detachTime : 0), seen);
                a_tally.answer("TESObjectCELL::GetLowestProcessMiddleLow", cell->GetLowestProcessMiddleLow(), extras.GetByType(Extra::kCellMidLowProcess) != nullptr, seen);

                const auto* north = extras.GetByType<RE::ExtraNorthRotation>();
                if (cell->IsInterior() || cell->worldSpace) {
                    const float wanted = cell->IsInterior() ? north ? north->northRotation : 0.0f : cell->worldSpace->northRotation;
                    const float given = cell->GetNorthRotation();
                    a_tally.answer("TESObjectCELL::GetNorthRotation", std::abs(given) > 0.0001f, std::abs(wanted) > 0.0001f, seen);
                    a_tally.check("TESObjectCELL::GetNorthRotation", fEqual(given, wanted, 0.0001f), [&] {
                        return std::format("{}: {}, not {}", named(*cell), given, wanted);
                    });
                }

                // the cell's own zone; without one, and without a location or a world to ask, none
                const auto* zone = extras.GetByType<RE::ExtraEncounterZone>();
                const bool hasZone = zone && zone->encounterZone;
                if (hasZone || (cell->IsInterior() && !extras.GetByType(Extra::kLocation))) {
                    a_tally.pointer("TESObjectCELL::CalculateEncounterZone", cell->CalculateEncounterZone(), hasZone ? zone->encounterZone : nullptr, seen);
                }
            }
        }

        /**
         * The player's cell with a lock list of the probe's: nobody, the player's base, somebody else's, and an empty form list, which
         * doesn't count. Fails when either question answers for the other. The cell's own list is put back.
         */
        void lockList(Tally& a_tally)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player->GetParentCell();
            auto* self = player->GetObjectReference();
            auto* stranger = findForm<RE::TESNPC>([&](const RE::TESNPC& a_npc) {
                return &a_npc != self;
            });
            auto* emptyList = findForm<RE::BGSListForm>([](RE::BGSListForm& a_list) {
                return a_list.arrayOfForms.empty() && (!a_list.scriptAddedTempForms || a_list.scriptAddedTempForms->empty());
            });
            if (!cell || !cell->extraList || !stranger) {
                return;
            }
            auto* before = cell->extraList->GetLockList();
            const auto ask = [&](RE::TESForm* a_list, const bool a_has, const bool a_holdsPlayer, const char* a_what) {
                cell->extraList->SetLockList(a_list);
                const auto seen = [&] {
                    return std::string("with ") + a_what;
                };
                a_tally.answer("TESObjectCELL::GetHasLockList", cell->GetHasLockList(), a_has, seen);
                a_tally.answer("TESObjectCELL::GetActorInLockList", cell->GetActorInLockList(*player), a_holdsPlayer, seen);
            };
            ask(nullptr, false, false, "no list");
            ask(self, true, true, "the player");
            ask(stranger, true, false, "somebody else");
            if (emptyList) {
                ask(emptyList, false, false, "an empty form list");
            }
            cell->extraList->SetLockList(before);
        }

        /**
         * Whether another thread gets a cell's lock at once; it lets go of it again.
         */
        bool isFreeForOthers(RE::TESObjectCELL& a_cell)
        {
            bool isFree = false;
            std::thread([&] {
                if (a_cell.spinLock.try_lock()) {
                    isFree = true;
                    a_cell.spinLock.unlock();
                }
            }).join();
            return isFree;
        }

        /**
         * The lock of the player's cell. Fails when the two are swapped (nothing would be held after the first), when they take another lock
         * of the cell, or when leaving doesn't undo one entering.
         */
        void cellLock(Tally& a_tally)
        {
            auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            if (!cell) {
                return;
            }
            // another thread of the game may hold the lock for a moment
            bool wasFree = false;
            for (int i = 0; i < 100 && !wasFree; ++i) {
                wasFree = isFreeForOthers(*cell);
            }
            cell->CellRefLockEnter();
            const bool isHeld = !isFreeForOthers(*cell);
            cell->CellRefLockEnter();
            cell->CellRefLockLeave();
            const bool isHeldStill = !isFreeForOthers(*cell);
            cell->CellRefLockLeave();
            bool isFree = false;
            for (int i = 0; i < 100 && !isFree; ++i) {
                isFree = isFreeForOthers(*cell);
            }
            const auto seen = [&] {
                return std::format("free {}, entered {}, entered twice and left once {}, left {}",
                    wasFree,
                    isHeld ? "held" : "free",
                    isHeldStill ? "held" : "free",
                    isFree ? "free" : "held");
            };
            a_tally.check("TESObjectCELL::CellRefLockEnter", wasFree && isHeld, seen);
            a_tally.check("TESObjectCELL::CellRefLockLeave", isHeldStill && isFree, seen);
        }

        /**
         * The perch nearest to each point of a wide grid. Of all the perches the grid turned up, the one given has to be the closest, and at
         * a perch's own place it has to be that perch. Fails for the farthest or the first perch, or for one that ignores the point.
         */
        void perches(Context& ctx, Tally& a_tally)
        {
            constexpr std::int32_t SIDE = 12;
            constexpr float STEP = 12000.0f;
            auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->worldSpace : nullptr;
            if (!world) {
                ctx.note("perches", "the player isn't in a world");
                return;
            }
            std::vector<std::pair<RE::NiPoint3, RE::TESObjectREFR*>> answers;
            std::vector<RE::TESObjectREFR*> found;
            for (std::int32_t x = -SIDE; x <= SIDE; ++x) {
                for (std::int32_t y = -SIDE; y <= SIDE; ++y) {
                    const RE::NiPoint3 point{ static_cast<float>(x) * STEP, static_cast<float>(y) * STEP, 5000.0f };
                    auto* perch = world->FindClosestPerch(point);
                    answers.emplace_back(point, perch);
                    if (perch && !std::ranges::contains(found, perch)) {
                        found.push_back(perch);
                    }
                }
            }
            ctx.note("perches", std::to_string(found.size()));
            if (found.size() < 2) {
                return;
            }
            for (auto* perch : found) {
                answers.emplace_back(perch->data.location, perch);
            }
            const auto distance = [](const RE::NiPoint3& a_point, const RE::TESObjectREFR* a_perch) {
                const auto away = a_perch->data.location - a_point;
                return std::sqrt(away.x * away.x + away.y * away.y + away.z * away.z);
            };
            for (const auto& [point, perch] : answers) {
                auto* given = world->FindClosestPerch(point);
                const auto* nearest = *std::ranges::min_element(found, {}, [&](const auto* a_perch) {
                    return distance(point, a_perch);
                });
                a_tally.check("TESWorldSpace::FindClosestPerch", given && distance(point, given) <= distance(point, nearest) + 1.0f, [&] {
                    return std::format("at ({}, {}): one {} away, another is {} away", point.x, point.y, given ? distance(point, given) : -1.0f, distance(point, nearest));
                });
            }
        }

        REBENCH_PROBE("R38", "refs-cells", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .description = "What every cell in memory says of itself, against its extra data; the lock list and the lock of the player's cell; the perches of the world" },
            [](Context& ctx) -> Step {
                Tally tally;
                everyCell(tally);
                lockList(tally);
                cellLock(tally);
                perches(ctx, tally);
                return tally.result(ctx);
            });
    }
}
