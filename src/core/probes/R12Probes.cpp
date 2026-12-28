// Round 12 (R12): r9's bindings still VR: checked (part probes9), the functions that waited on a type CL lacked
// (fntypes), r7's open questions (r7q) and the classes the template bases unblock (cls). Each part keeps its helpers
// in its own namespace.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/LipSynchAnim.h"
#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- part probes9
namespace re_bench::probe::r12_r9
{
    namespace
    {
        using Type = RE::EXTRA_DATA_TYPE;

        // a toolbox without items, scripts or respawn; the 10mm pistol; WorkshopNPC, a settler every runtime has
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t EQUIP_FRAMES = 600;
        constexpr std::size_t MAX_OBJECTS = 60000;

        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        const char* yesNo(const bool a_value)
        {
            return a_value ? "yes" : "no";
        }

        template <class T>
        T* formAt(const std::uint32_t a_index)
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<T>();
            return a_index < forms.size() ? forms[a_index] : nullptr;
        }

        /**
         * Calls a_visit on a_root and everything under it, breadth first, at most MAX_OBJECTS objects.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID a_base, const float a_side, const float a_ahead = 150.0f)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            if (!base) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*base, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference) {
                const auto reference = a_reference;
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_reference = nullptr;
        }

        /**
         * An extra of class T made as the engine's constructors make one, on the game's heap: zeroed, T's vtable, the
         * type byte at 0x12 (BSExtraData's layout). The list it is added to owns it; RemoveExtra frees it through its own
         * destructor.
         */
        template <class T>
        T* makeExtra(const Type a_type)
        {
            auto* memory = static_cast<std::byte*>(RE::malloc(sizeof(T)));
            if (!memory) {
                return nullptr;
            }
            std::memset(memory, 0, sizeof(T));
            auto* extra = reinterpret_cast<T*>(memory);
            RE::stl::emplace_vtable(extra);
            memory[0x12] = static_cast<std::byte>(a_type);
            return extra;
        }

        template <class T>
        T& at(void* a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            RE::NiPointer<RE::TESObjectREFR> pistol;
            std::uint32_t waited = 0;
        };

        /**
         * Places a toolbox and a pistol on step 0 and waits (up to PLACING_FRAMES) for both to have extra data, and the
         * box's 3D when a_need3D; a_check runs once on the step after. Every exit removes them.
         */
        template <class F>
        Step withPlaced(Context& ctx, const bool a_need3D, F&& a_check)
        {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                remove(ctx, placed.pistol);
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx, TOOLBOX, -60.0f);
                placed.pistol = place(ctx, PISTOL, 60.0f);
                return placed.box && placed.pistol ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            const bool ready = placed.box->extraList && placed.pistol->extraList && (!a_need3D || placed.box->Get3D());
            if (!ready) {
                return ++placed.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("the placed references got no extra data or 3D"));
            }
            const std::optional<std::string> error = a_check(*placed.box, *placed.pistol);
            return finish(error ? Step::fail(*error) : Step::pass("as expected"));
        }

        // ------------------------------------------------------------------------------------------- extra data

        RE::BGSRefAlias* refAlias(const bool a_essential, RE::TESQuest*& a_quest)
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            for (auto* quest : handler->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    if (alias && className(alias) == "BGSRefAlias" && alias->flags.any(RE::BGSBaseAlias::FLAGS::kEssential) == a_essential &&
                        (a_essential || !alias->flags.any(RE::BGSBaseAlias::FLAGS::kProtected))) {
                        a_quest = quest;
                        return static_cast<RE::BGSRefAlias*>(alias);
                    }
                }
            }
            return nullptr;
        }

        bool aliasListed(RE::ExtraDataList& a_list, const RE::BGSRefAlias* a_alias)
        {
            const auto* array = a_list.GetByType<RE::ExtraAliasInstanceArray>();
            if (!array) {
                return false;
            }
            return std::ranges::any_of(array->aliasArray, [&](const RE::BGSRefAliasInstanceData& a_data) {
                return a_data.alias == a_alias;
            });
        }

        /**
         * Activate parents against the tested list getter; alias instances against ExtraAliasInstanceArray and the
         * aliases' own flags; the dismemberment extra against GetByType; followers against the tested AddFollower /
         * RemoveFollower and ExtraFollower's array; friend hits.
         */
        std::optional<std::string> checkParentsAliases(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            auto& player = *RE::PlayerCharacter::GetSingleton();

            // activate parents
            list.AddActivateParent(&a_pistol);
            list.AddActivateParent(&a_pistol);
            std::uint32_t entries = 0;
            float delay = -1.0f;
            if (auto* parents = list.GetActivateParentList()) {
                for (auto* entry : *parents) {
                    if (entry && entry->parent == a_pistol.GetHandle()) {
                        ++entries;
                        delay = entry->activateDelay;
                    }
                }
            }
            const float got = list.GetActivateDelay(&a_pistol);
            const float none = list.GetActivateDelay(&player);
            list.RemoveActivateParent(&a_pistol);
            ctx.note("activate parents", std::format("{} entries for the pistol (delay {}), GetActivateDelay {} / {} for the player", entries, delay, got, none));
            if (entries != 1 || !common::fEqual(got, delay) || !common::fEqual(none, 0.0f)) {
                return "AddActivateParent didn't add one entry, or GetActivateDelay isn't its delay (0 for another reference)";
            }

            // alias instances: IsEssentialFromAlias / IsProtectedFromAlias follow the alias's flags 6 and 10
            RE::TESQuest* essentialQuest = nullptr;
            RE::TESQuest* plainQuest = nullptr;
            auto* essential = refAlias(true, essentialQuest);
            auto* plain = refAlias(false, plainQuest);
            if (!essential || !plain) {
                return "no essential or plain reference alias in the loaded quests";
            }
            list.AddAliasToExtraInstanceArray(essentialQuest, essential, nullptr);
            auto& pistolList = *a_pistol.extraList;
            pistolList.AddAliasToExtraInstanceArray(plainQuest, plain, nullptr);
            const bool protectedFlag = essential->flags.any(RE::BGSBaseAlias::FLAGS::kProtected);
            ctx.note("aliases",
                std::format("essential alias {}:{} listed {} -> essential {}, protected {} (flag {}); plain {}:{} listed {} -> {}, {}",
                    formText(essentialQuest),
                    essential->aliasID,
                    aliasListed(list, essential),
                    list.IsEssentialFromAlias(),
                    list.IsProtectedFromAlias(),
                    protectedFlag,
                    formText(plainQuest),
                    plain->aliasID,
                    aliasListed(pistolList, plain),
                    pistolList.IsEssentialFromAlias(),
                    pistolList.IsProtectedFromAlias()));
            if (!aliasListed(list, essential) || !aliasListed(pistolList, plain)) {
                return "AddAliasToExtraInstanceArray didn't put the alias in ExtraAliasInstanceArray";
            }
            if (!list.IsEssentialFromAlias() || list.IsProtectedFromAlias() != protectedFlag || pistolList.IsEssentialFromAlias() || pistolList.IsProtectedFromAlias()) {
                return "IsEssentialFromAlias / IsProtectedFromAlias don't follow the aliases' flags";
            }
            list.RemoveExtra(Type::kAliasInstanceArray);
            pistolList.RemoveExtra(Type::kAliasInstanceArray);

            // dismemberment
            auto* first = list.AddDismembermentExtra();
            auto* second = list.AddDismembermentExtra();
            const auto* found = list.GetByType<RE::ExtraDismemberedLimbs>();
            ctx.note("AddDismembermentExtra",
                std::format("{} {} (GetByType {}), {}", static_cast<void*>(first), static_cast<void*>(second), static_cast<const void*>(found), className(first)));
            if (!first || first != second || first != found || className(first) != "ExtraDismemberedLimbs") {
                return "AddDismembermentExtra didn't add one ExtraDismemberedLimbs and give it back";
            }
            list.RemoveExtra(Type::kDismemberedLimbs);

            // followers: the pistol's list gets a follower through the tested AddFollower, the box's copies it. AddFollower
            // refuses the player's handle and only stores the handle's value (OG 384117), so the box's own handle stands in
            const RE::ActorHandle follower{ a_box.GetHandle().native_handle() };
            pistolList.AddFollower(follower, 1.0f);
            auto* source = pistolList.GetByType<RE::ExtraFollower>();
            if (!source) {
                return "the tested AddFollower made no ExtraFollower";
            }
            const bool before = list.HasFollower(follower);
            list.AddFollowersUnchecked(source);
            const bool after = list.HasFollower(follower);
            const bool other = list.HasFollower(RE::ActorHandle{});
            const auto* copied = list.GetByType<RE::ExtraFollower>();
            const bool inArray = copied && std::ranges::any_of(copied->followers, [&](const auto& a_data) {
                return a_data.actor == follower;
            });
            list.RemoveFollower(follower);
            pistolList.RemoveFollower(follower);
            ctx.note("followers", std::format("HasFollower {} -> {} (ExtraFollower lists it {}), an empty handle {}", before, after, inArray, other));
            if (before || !after || !inArray || other) {
                return "AddFollowersUnchecked didn't copy the follower, or HasFollower doesn't follow ExtraFollower";
            }

            // friend hits: AddFriendHit records a hit only when the last one is 0.5 s of game time old or more, so the
            // second call in the same frame adds none
            const auto hitsBefore = list.GetFriendHitCount();
            const auto givenOne = list.AddFriendHit();
            const auto hitsOne = list.GetFriendHitCount();
            const auto givenTwo = list.AddFriendHit();
            const auto hitsTwo = list.GetFriendHitCount();
            ctx.note("friend hits",
                std::format("{} -> {} -> {} (AddFriendHit gave {}, {}; extra {})", hitsBefore, hitsOne, hitsTwo, givenOne, givenTwo, list.HasType(Type::kFriendHits)));
            if (hitsBefore != 0 || hitsOne != 1 || hitsTwo != 1 || givenOne != 1 || givenTwo != 1 || !list.HasType(Type::kFriendHits)) {
                return "GetFriendHitCount doesn't count AddFriendHit's hits (one, then none within 0.5 s), or AddFriendHit doesn't return them";
            }
            list.RemoveExtra(Type::kFriendHits);
            return std::nullopt;
        }

        /**
         * Room links, the run-once packages, text data, the from-alias extra, the input layer, instance data, ragdoll
         * data, the spell light, the starting position, power links, location ref types and the teleport marker, each
         * against a tested getter, the extra's mapped fields or its presence.
         */
        std::optional<std::string> checkLinksAndData(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto pistolHandle = a_pistol.GetHandle();
            const auto playerHandle = player.GetHandle();

            // rooms
            const bool masterBefore = list.GetRoomIsMaster();
            const auto* imageBefore = list.GetRoomImageSpace();
            list.AddRoomLinkedRoomRef(pistolHandle);
            const bool linked = list.GetRoomIsLinked(pistolHandle);
            const bool roomData = list.HasType(Type::kRoomRefData);
            const bool otherLinked = list.GetRoomIsLinked(playerHandle);
            list.AddRoomLinkedPortalRef(playerHandle);
            const bool portalAsRoom = list.GetRoomIsLinked(playerHandle);
            auto* lighting = formAt<RE::BGSLightingTemplate>(0);
            list.SetRoomLightingTemplate(lighting);
            const auto* template_ = list.GetRoomLightingTemplate();
            const auto* image = list.GetRoomImageSpace();
            const bool masterLinked = list.GetRoomIsMaster();
            list.RemoveRoomLinkedRoomRef(pistolHandle);
            const bool unlinked = !list.GetRoomIsLinked(pistolHandle);
            ctx.note("room data", std::format("after the link {}, after the unlink {}", roomData, list.HasType(Type::kRoomRefData)));
            ctx.note("rooms",
                std::format("master {} (image space {}) before; linked {}, the player {}, the portal as a room {}, lighting {} (set {}), image space {}, master {}; "
                            "after RemoveRoomLinkedRoomRef unlinked {}",
                    masterBefore,
                    formText(imageBefore),
                    linked,
                    otherLinked,
                    portalAsRoom,
                    formText(template_),
                    formText(lighting),
                    formText(image),
                    masterLinked,
                    unlinked));
            if (!masterBefore || imageBefore || !linked || otherLinked || !lighting || template_ != lighting || !unlinked || !roomData) {
                return "the room links don't follow Add/RemoveRoomLinkedRoomRef, or SetRoomLightingTemplate isn't what the tested getter gives";
            }
            if (image && image->GetFormType() != RE::ENUM_FORM_ID::kIMGS) {
                return "GetRoomImageSpace gave a form that isn't an image space";
            }
            list.RemoveExtra(Type::kRoomRefData);

            // run-once packages: CheckRemoveRunOnceDayPackage takes off every package recorded for another day
            auto* package = formAt<RE::TESPackage>(0);
            auto* package2 = formAt<RE::TESPackage>(1);
            if (!package || !package2) {
                return "fewer than two packages";
            }
            list.SetRunOnceExtraPackage(package, 3);
            const auto day = list.GetExtraRunOnceDay(package);
            const auto noDay = list.GetExtraRunOnceDay(package2);
            const bool listed = list.IsInRunOnceDayPackageList(package);
            const bool otherListed = list.IsInRunOnceDayPackageList(package2);
            list.RemoveRunOnceDayPackage(package);
            const bool removed = !list.IsInRunOnceDayPackageList(package) && list.GetExtraRunOnceDay(package) == -1;
            list.SetRunOnceExtraPackage(package, 3);
            list.SetRunOnceExtraPackage(package2, 5);
            list.CheckRemoveRunOnceDayPackage(5);
            const bool otherDayGone = !list.IsInRunOnceDayPackageList(package);
            const bool sameDayKept = list.IsInRunOnceDayPackageList(package2);
            ctx.note("run once",
                std::format("day {} (other {}), listed {} (other {}), RemoveRunOnceDayPackage {}, CheckRemove(5): day 3 gone {}, day 5 kept {}",
                    day,
                    noDay,
                    listed,
                    otherListed,
                    removed,
                    otherDayGone,
                    sameDayKept));
            if (day != 3 || noDay != -1 || !listed || otherListed || !removed || !otherDayGone) {
                return "the run-once package calls don't agree with each other";
            }
            list.RemoveExtra(Type::kRunOncePackages);

            // text data: ExtraTextDisplayData's message and owner quest
            auto* message = formAt<RE::BGSMessage>(0);
            auto* message2 = formAt<RE::BGSMessage>(1);
            auto* quest = formAt<RE::TESQuest>(0);
            if (!message || !message2 || !quest) {
                return "no messages or quest";
            }
            list.SetTextData(message, quest, 0);
            const auto* text = list.GetByType<RE::ExtraTextDisplayData>();
            const bool textSet = text && text->displayNameText == message && text->ownerQuest == quest;
            list.ClearMatchingTextData(message2, quest, nullptr);
            text = list.GetByType<RE::ExtraTextDisplayData>();
            const bool keptOther = text && text->displayNameText == message;
            list.ClearMatchingTextData(message, quest, nullptr);
            text = list.GetByType<RE::ExtraTextDisplayData>();
            const bool cleared = !text || (!text->displayNameText && !text->ownerQuest);
            ctx.note("text data", std::format("set {}, another message's clear keeps it {}, the matching clear {}", textSet, keptOther, cleared));
            if (!textSet || !keptOther || !cleared) {
                return "SetTextData / ClearMatchingTextData don't follow ExtraTextDisplayData's message and quest";
            }
            list.RemoveExtra(Type::kTextDisplayData);

            // from alias
            list.SetFromAlias(quest, 2);
            const bool fromAlias = list.HasType(Type::kFromAlias);
            const auto* fromAliasExtra = list.GetByType(Type::kFromAlias);
            const auto* aliasQuest = fromAliasExtra ? *reinterpret_cast<RE::TESQuest* const*>(reinterpret_cast<const std::byte*>(fromAliasExtra) + 0x18) : nullptr;
            list.SetFromAlias(nullptr, 0);
            ctx.note("from alias", std::format("added {} (quest at +0x18 {}), removed by a null quest {}", fromAlias, formText(aliasQuest), !list.HasType(Type::kFromAlias)));
            if (!fromAlias || list.HasType(Type::kFromAlias)) {
                return "SetFromAlias didn't add the extra, or a null quest didn't remove it";
            }

            // the input layer against the tested GetInputEnableLayer
            RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            if (!manager || !manager->AllocateNewLayer(layer, "REBench R12 extra") || !layer) {
                return "BSInputEnableManager gave no layer";
            }
            list.SetInputEnableLayer(layer);
            RE::BSTSmartPointer<RE::BSInputEnableLayer> gotLayer;
            list.GetInputEnableLayer(gotLayer);
            const bool layerSet = gotLayer.get() == layer.get();
            gotLayer.reset();
            list.SetInputEnableLayer(RE::BSTSmartPointer<RE::BSInputEnableLayer>{});
            RE::BSTSmartPointer<RE::BSInputEnableLayer> afterLayer;
            list.GetInputEnableLayer(afterLayer);
            ctx.note("input layer", std::format("set {}, an empty pointer removes it {}", layerSet, !afterLayer && !list.HasType(Type::kInputEnableLayer)));
            if (!layerSet || afterLayer || list.HasType(Type::kInputEnableLayer)) {
                return "SetInputEnableLayer isn't what the tested GetInputEnableLayer gives";
            }

            // instance data against the tested GetInstanceData and ExtraInstanceData's base
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::TBO_InstanceData* data = a_pistol.extraList->GetInstanceData();
            if (!data) {
                data = player.GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).instanceData.get();
            }
            if (!data || !gun) {
                return "no weapon instance data (neither the placed pistol nor the player's weapon has one)";
            }
            list.SetInstanceData(data, gun);
            const auto* instance = list.GetByType<RE::ExtraInstanceData>();
            const bool instanceSet = list.GetInstanceData() == data && instance && instance->base == gun;
            list.RemoveExtra(Type::kInstanceData);
            ctx.note("instance data", std::format("set {}", instanceSet));
            if (!instanceSet) {
                return "SetInstanceData isn't what the tested GetInstanceData gives";
            }

            // ragdoll data: a copy, against the tested GetRagDollData
            RE::RagDollData ragdoll{};
            ragdoll.bip01Rot = { 1.0f, 2.0f, 3.0f };
            list.SetRagDollDataFromCopy(&ragdoll);
            const auto* copy = list.GetRagDollData();
            const bool copied = copy && copy != &ragdoll && copy->boneCount == 0 && common::fEqual(copy->bip01Rot.y, 2.0f);
            list.SetRagDollDataFromCopy(nullptr);
            ctx.note("ragdoll", std::format("a copy {}, null removes it {}", copied, list.GetRagDollData() == nullptr));
            if (!copied || list.GetRagDollData()) {
                return "SetRagDollDataFromCopy didn't keep a copy, or null didn't remove it";
            }

            // the spell light, against the tested GetSpellEffectLight
            RE::REFR_LIGHT light{};
            light.wantDimmer = 0.25f;
            list.SetSpellEffectLight(light);
            RE::REFR_LIGHT gotLight{};
            gotLight.wantDimmer = -1.0f;
            const bool hasLight = list.GetSpellEffectLight(gotLight);
            list.RemoveExtra(Type::kMagicLight);
            ctx.note("spell light", std::format("{} (dimmer {})", hasLight, gotLight.wantDimmer));
            if (!hasLight || !common::fEqual(gotLight.wantDimmer, 0.25f)) {
                return "SetSpellEffectLight isn't what the tested GetSpellEffectLight gives";
            }

            // starting position: ExtraStartingPosition's fields and the tested GetEditorLocation
            auto* location = formAt<RE::BGSLocation>(0);
            const RE::NiPoint3 position{ 10.0f, 20.0f, 30.0f };
            const RE::NiPoint3 angle{ 0.0f, 0.0f, 1.0f };
            list.SetStartingLocation(&a_box, position, angle, location);
            const auto* start = list.GetByType<RE::ExtraStartingPosition>();
            const bool started =
                start && common::fEqual(start->position.y, 20.0f) && common::fEqual(start->angle.z, 1.0f) && start->location == location && list.GetEditorLocation() == location;
            ctx.note("starting position", std::format("set {} (location {})", started, formText(location)));
            if (!started) {
                return "SetStartingLocation didn't write ExtraStartingPosition";
            }

            // power links after the tested AddPowerLink
            list.AddPowerLink(a_pistol, 0);
            const bool link = list.IsPowerLink(a_pistol.GetFormID());
            const bool otherLink = list.IsPowerLink(player.GetFormID());
            list.RemovePowerLink(a_pistol);
            const bool linkGone = !list.IsPowerLink(a_pistol.GetFormID());
            ctx.note("power links", std::format("linked {}, the player {}, after RemovePowerLink gone {}", link, otherLink, linkGone));
            if (!link || otherLink || !linkGone) {
                return "IsPowerLink / RemovePowerLink don't follow the tested AddPowerLink";
            }

            // location ref types after the tested AddLocationRefType
            auto* type1 = formAt<RE::BGSLocationRefType>(0);
            auto* type2 = formAt<RE::BGSLocationRefType>(1);
            if (!type1 || !type2) {
                return "fewer than two location ref types";
            }
            list.AddLocationRefType(type1);
            const bool hasType1 = list.HasLocationRefType(type1);
            const bool hasType2 = list.HasLocationRefType(type2);
            // null asks whether the extra is there at all (the game's body answers true for it)
            const bool hasNull = list.HasLocationRefType(nullptr);
            list.RemoveExtra(Type::kLocationRefType);
            ctx.note("location ref types", std::format("added {}, another {}, null {}", hasType1, hasType2, hasNull));
            if (!hasType1 || hasType2 || !hasNull) {
                return "HasLocationRefType doesn't follow the tested AddLocationRefType";
            }

            // the teleport marker after the tested SetRandomTeleportMarker
            list.SetRandomTeleportMarker(&a_pistol);
            const auto* marker = list.GetRandomTeleportMarker();
            ctx.note("teleport marker", std::format("{} (set {})", formText(marker), formText(&a_pistol)));
            if (marker != &a_pistol) {
                return "GetRandomTeleportMarker isn't what the tested SetRandomTeleportMarker set";
            }
            return std::nullopt;
        }

        /**
         * The enable-state flags byte (+0x18 of ExtraEnableStateParent, which the tested SetEnableStateParent makes: bit 0
         * inverse, 1 pop in, 2 pop out on all four exes), the trespass package with a null package, portals and occlusion
         * shapes holding a node of the probe's own (both setters only count references on it), the weapon test, and
         * extras of the probe's own (ExtraOwnership, ExtraPackage, ExtraGlobal, ExtraCachedScale, ExtraEssentialProtected)
         * against their getters and the tested TESObjectREFR::GetOwnerAsNPC / GetPackageExtra.
         */
        std::optional<std::string> checkFlagsAndMade(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            auto& player = *RE::PlayerCharacter::GetSingleton();

            // enable-state flags
            list.SetEnableStateParent(player.GetHandle());
            auto* parent = list.GetByType(Type::kEnableStateParent);
            if (!parent) {
                return "the tested SetEnableStateParent made no extra";
            }
            std::string flags;
            for (const std::uint8_t pattern : std::array<std::uint8_t, 7>{ 0, 1, 2, 4, 3, 6, 7 }) {
                at<std::uint8_t>(parent, 0x18) = pattern;
                const bool inverse = list.IsEnableStateInverse();
                const bool popIn = list.ShouldPopInWhenEnabledByParent();
                const bool popOut = list.ShouldPopOutWhenDisabledByParent();
                flags += std::format(" {}:{}{}{}", pattern, inverse ? 1 : 0, popIn ? 1 : 0, popOut ? 1 : 0);
                if (inverse != ((pattern & 1) != 0) || popIn != ((pattern & 2) != 0) || popOut != ((pattern & 4) != 0)) {
                    ctx.note("enable-state flags", flags);
                    return "the enable-state getters don't follow the flags byte";
                }
            }
            at<std::uint8_t>(parent, 0x18) = 0;
            list.RemoveExtra(Type::kEnableStateParent);
            ctx.note("enable-state flags", flags);

            // trespass package: null makes the extra with no package
            list.SetTrespassPackageExtra(nullptr);
            const bool trespass = list.HasType(Type::kTrespassPackage) && list.GetTrespassPackage() == nullptr;
            list.RemoveExtra(Type::kTrespassPackage);
            ctx.note("trespass", std::format("an extra without a package {}", trespass));
            if (!trespass) {
                return "SetTrespassPackageExtra(null) didn't make the extra, or the tested GetTrespassPackage isn't null";
            }

            // portal and occlusion shape: the extra holds the object (+0x18) with a reference of its own
            RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(0) };
            if (!node) {
                return "NiNode::Create made nothing";
            }
            const auto references = node->refCount;
            list.SetPortal(reinterpret_cast<RE::BSPortal*>(node.get()));
            auto* portal = list.GetByType(Type::kPortal);
            const bool portalHeld = portal && at<void*>(portal, 0x18) == node.get() && node->refCount == references + 1;
            list.SetPortal(nullptr);
            const bool portalGone = !list.HasType(Type::kPortal) && node->refCount == references;
            list.SetOcclusionShape(reinterpret_cast<RE::BSOcclusionShape*>(node.get()));
            auto* shape = list.GetByType(Type::kOcclusionShape);
            const bool shapeHeld = shape && at<void*>(shape, 0x18) == node.get() && node->refCount == references + 1;
            list.SetOcclusionShape(nullptr);
            const bool shapeGone = !list.HasType(Type::kOcclusionShape) && node->refCount == references;
            ctx.note("portal, occlusion shape", std::format("held {} {}, released {} {}", portalHeld, shapeHeld, portalGone, shapeGone));
            if (!portalHeld || !portalGone || !shapeHeld || !shapeGone) {
                return "SetPortal / SetOcclusionShape didn't hold the object in their extra, or null didn't remove it";
            }

            // the weapon test
            const bool pistolPlayable = RE::ExtraDataList::GetIsPlayableDroppedWeapon(a_pistol);
            const bool boxPlayable = RE::ExtraDataList::GetIsPlayableDroppedWeapon(a_box);
            ctx.note("GetIsPlayableDroppedWeapon", std::format("the 10mm pistol {}, the toolbox {}", pistolPlayable, boxPlayable));
            if (!pistolPlayable || boxPlayable) {
                return "GetIsPlayableDroppedWeapon: the 10mm pistol isn't a playable weapon, or the toolbox is";
            }

            // ownership: an NPC owner, a faction owner, an actor reference owner (the player)
            auto* npc = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
            auto* faction = formAt<RE::TESFaction>(0);
            if (!npc || !faction) {
                return "no settler base or faction";
            }
            std::string owners;
            for (int i = 0; i < 3; ++i) {
                auto* owned = makeExtra<RE::ExtraOwnership>(Type::kOwnership);
                if (!owned) {
                    return "no memory for an ExtraOwnership";
                }
                owned->owner = i == 0 ? static_cast<RE::TESForm*>(npc) : i == 1 ? static_cast<RE::TESForm*>(faction) : nullptr;
                owned->ownerRefID = i == 2 ? player.GetFormID() : 0;
                list.AddExtra(owned);
                const auto* asNPC = list.GetOwnerAsNPC();
                const auto* byRef = a_box.GetOwnerAsNPC();
                const RE::TESForm* expected = i == 0 ? npc : i == 1 ? nullptr : player.GetNPC();
                owners += std::format(" {} -> {} (the reference's {}, expected {})", i, formText(asNPC), formText(byRef), formText(expected));
                list.RemoveExtra(Type::kOwnership);
                if (asNPC != expected || (i < 2 && byRef != asNPC)) {
                    ctx.note("owners", owners);
                    return "ExtraDataList::GetOwnerAsNPC doesn't follow ExtraOwnership (or the tested TESObjectREFR::GetOwnerAsNPC)";
                }
            }
            ctx.note("owners", owners);

            // ExtraPackage's bytes 0x28 complete, 0x29 activate, 0x2A done once
            auto* package = formAt<RE::TESPackage>(0);
            std::string packages;
            for (const std::uint8_t pattern : std::array<std::uint8_t, 4>{ 1, 2, 4, 0 }) {
                auto* extra = makeExtra<RE::ExtraPackage>(Type::kPackage);
                if (!extra) {
                    return "no memory for an ExtraPackage";
                }
                extra->package = package;
                extra->index = -1;
                extra->actionComplete = (pattern & 1) != 0;
                extra->activated = (pattern & 2) != 0;
                extra->doneOnce = (pattern & 4) != 0;
                list.AddExtra(extra);
                const bool seen = list.GetPackageExtra() == package;
                const bool complete = list.GetPackageExtraComplete();
                const bool activate = list.GetPackageExtraActivate();
                const bool doneOnce = list.GetPackageExtraDoneOnce();
                list.RemoveExtra(Type::kPackage);
                packages += std::format(" {}:{}{}{}{}", pattern, seen ? "" : "!", complete ? 1 : 0, activate ? 1 : 0, doneOnce ? 1 : 0);
                if (!seen || complete != ((pattern & 1) != 0) || activate != ((pattern & 2) != 0) || doneOnce != ((pattern & 4) != 0)) {
                    ctx.note("package flags", packages);
                    return "GetPackageExtraComplete / Activate / DoneOnce don't follow ExtraPackage's bytes 0x28..0x2A";
                }
            }
            ctx.note("package flags", packages);
            if (list.GetPackageExtraComplete() || list.GetPackageExtraActivate() || list.GetPackageExtraDoneOnce()) {
                return "a package flag getter says yes without ExtraPackage";
            }

            // ExtraGlobal (+0x18), ExtraCachedScale (+0x18 3D, +0x1C reference), ExtraEssentialProtected (bytes 0x18, 0x19:
            // 0 not overridden, 1 yes, 2 no)
            auto* global = formAt<RE::TESGlobal>(0);
            const auto* noGlobal = list.GetGlobal();
            if (auto* extra = makeExtra<RE::ExtraGlobal>(Type::kGlobal)) {
                at<RE::TESGlobal*>(extra, 0x18) = global;
                list.AddExtra(extra);
            }
            const auto* gotGlobal = list.GetGlobal();
            list.RemoveExtra(Type::kGlobal);

            const bool scaleDefault = !list.HasType(Type::kCachedScale) && common::fEqual(list.GetCached3DScale(), 1.0f) && common::fEqual(list.GetCachedRefScale(), 1.0f);
            const bool hadScale = list.HasType(Type::kCachedScale);
            float scale3D = 0.0f;
            float scaleRef = 0.0f;
            if (!hadScale) {
                if (auto* extra = makeExtra<RE::ExtraCachedScale>(Type::kCachedScale)) {
                    at<float>(extra, 0x18) = 2.5f;
                    at<float>(extra, 0x1C) = 3.5f;
                    list.AddExtra(extra);
                }
                scale3D = list.GetCached3DScale();
                scaleRef = list.GetCachedRefScale();
                list.RemoveExtra(Type::kCachedScale);
            }

            bool essential = true;
            bool protect = true;
            const bool noneOverridden = !list.GetEssentialOverridden(essential) && !list.GetProtectedOverridden(protect);
            std::string overrides;
            for (const auto& [e, p] : std::array<std::pair<std::uint8_t, std::uint8_t>, 3>{ { { 1, 2 }, { 2, 1 }, { 0, 1 } } }) {
                if (auto* extra = makeExtra<RE::ExtraEssentialProtected>(Type::kEssentialProtected)) {
                    at<std::uint8_t>(extra, 0x18) = e;
                    at<std::uint8_t>(extra, 0x19) = p;
                    list.AddExtra(extra);
                }
                bool essentialValue = false;
                bool protectedValue = false;
                const bool essentialOverridden = list.GetEssentialOverridden(essentialValue);
                const bool protectedOverridden = list.GetProtectedOverridden(protectedValue);
                list.RemoveExtra(Type::kEssentialProtected);
                overrides += std::format(" {}{}:{}{}/{}{}", e, p, essentialOverridden ? 1 : 0, essentialValue ? 1 : 0, protectedOverridden ? 1 : 0, protectedValue ? 1 : 0);
                if (essentialOverridden != (e != 0) || (e != 0 && essentialValue != (e == 1)) || protectedOverridden != (p != 0) || (p != 0 && protectedValue != (p == 1))) {
                    ctx.note("essential, protected", overrides);
                    return "GetEssentialOverridden / GetProtectedOverridden don't follow ExtraEssentialProtected's bytes";
                }
            }
            ctx.note("global, scale, essential",
                std::format("global {} -> {} (set {}); scale default {}, made {} / {} (had one {}); none overridden {};{}",
                    formText(noGlobal),
                    formText(gotGlobal),
                    formText(global),
                    scaleDefault,
                    scale3D,
                    scaleRef,
                    hadScale,
                    noneOverridden,
                    overrides));
            if (noGlobal || !global || gotGlobal != global) {
                return "GetGlobal doesn't give ExtraGlobal's global (or something without one)";
            }
            if (!hadScale && (!scaleDefault || !common::fEqual(scale3D, 2.5f) || !common::fEqual(scaleRef, 3.5f))) {
                return "GetCached3DScale / GetCachedRefScale don't give ExtraCachedScale's scales (1 without one)";
            }
            if (!noneOverridden) {
                return "GetEssentialOverridden / GetProtectedOverridden say overridden without ExtraEssentialProtected";
            }
            return std::nullopt;
        }

        // ------------------------------------------------------------------------------------------- world getters

        struct Met
        {
            std::uint32_t count = 0;
            std::string first;
        };

        /**
         * The getters of extras only the engine fills, on every reference of the loaded cells: each against what the extra
         * or another binding says. Counts what it met; a disagreement fails at once.
         */
        Step worldGetters(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            if (!tes) {
                return Step::fail("no TES");
            }
            std::vector<RE::TESObjectCELL*> cells;
            if (tes->interiorCell) {
                cells.push_back(tes->interiorCell);
            } else if (tes->gridCells) {
                for (std::uint32_t x = 0; x < tes->gridCells->dimension; ++x) {
                    for (std::uint32_t y = 0; y < tes->gridCells->dimension; ++y) {
                        if (auto* cell = tes->gridCells->GetCell(x, y); cell && cell->IsAttached()) {
                            cells.push_back(cell);
                        }
                    }
                }
            }
            std::map<std::string, Met> met;
            std::string wrong;
            std::uint32_t references = 0;
            const auto record = [&](const std::string& a_what, RE::TESObjectREFR& a_ref) {
                auto& entry = met[a_what];
                if (entry.count++ == 0) {
                    entry.first = formText(&a_ref);
                }
            };
            for (auto* cell : cells) {
                cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                    if (!a_ref || !a_ref->extraList || !wrong.empty()) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    ++references;
                    auto& list = *a_ref->extraList;
                    const auto id = formText(a_ref);

                    // map marker: ExtraMapMarker's data
                    const auto* marker = list.GetByType<RE::ExtraMapMarker>();
                    if (list.GetMapMarkerData() != (marker ? marker->mapMarkerData : nullptr)) {
                        wrong = id + ": GetMapMarkerData isn't ExtraMapMarker's data";
                    } else if (marker && marker->mapMarkerData) {
                        record("map marker", *a_ref);
                    }

                    // animation graph: the reference's own IAnimationGraphManagerHolder answer
                    if (list.HasType(Type::kHavokAnim) && !a_ref->As<RE::Actor>()) {
                        RE::BSTSmartPointer<RE::BSAnimationGraphManager> fromList;
                        RE::BSTSmartPointer<RE::BSAnimationGraphManager> fromRef;
                        const bool listHas = list.GetAnimationGraphManager(fromList);
                        a_ref->GetAnimationGraphManagerImpl(fromRef);
                        if (listHas != (fromList.get() != nullptr) || fromList.get() != fromRef.get()) {
                            wrong = id + ": GetAnimationGraphManager isn't the reference's own graph manager";
                        } else if (listHas) {
                            record("animation graph", *a_ref);
                        }
                    } else if (!list.HasType(Type::kHavokAnim)) {
                        RE::BSTSmartPointer<RE::BSAnimationGraphManager> none;
                        if (list.GetAnimationGraphManager(none) || none) {
                            wrong = id + ": GetAnimationGraphManager gave a manager without ExtraHavokAnim";
                        }
                    }

                    // biped: present with ExtraBiped; the reference's own GetBiped for one that isn't an actor
                    const auto& biped = list.GetBiped();
                    if (list.HasType(Type::kBiped) != (biped.get() != nullptr)) {
                        wrong = id + ": GetBiped doesn't follow ExtraBiped";
                    } else if (biped && !a_ref->As<RE::Actor>()) {
                        if (a_ref->GetBiped().get() != biped.get()) {
                            wrong = id + ": GetBiped isn't the reference's own biped";
                        } else {
                            record("biped", *a_ref);
                        }
                    }

                    // the activate loop sound: a handle with an ID only with the extra
                    RE::BSSoundHandle sound;
                    list.GetActivateLoopSound(sound);
                    const bool soundValid = sound.soundID != static_cast<std::uint32_t>(-1);
                    if (!list.HasType(Type::kActivateLoopSound) && soundValid) {
                        wrong = id + ": GetActivateLoopSound gave a sound without the extra";
                    } else if (list.HasType(Type::kActivateLoopSound)) {
                        record(soundValid ? "loop sound" : "loop sound (no ID)", *a_ref);
                    }

                    // multibound: a BSMultiBound with the extra; the data with its extra
                    auto* multiBound = list.GetMultiBound();
                    if (list.HasType(Type::kMultibound) ? (multiBound && className(multiBound) != "BSMultiBound") : multiBound != nullptr) {
                        wrong = id + ": GetMultiBound doesn't follow ExtraMultiBound";
                    } else if (multiBound) {
                        record("multibound", *a_ref);
                    }
                    if (list.HasType(Type::kMultiboundData) != (list.GetMultiBoundData() != nullptr)) {
                        wrong = id + ": GetMultiBoundData doesn't follow ExtraMultiBoundData";
                    } else if (list.HasType(Type::kMultiboundData)) {
                        record("multibound data", *a_ref);
                    }

                    // invested gold: 0 without the extra
                    const auto gold = list.GetExtraInvestedGold();
                    if (!list.HasType(Type::kRefInvestedGold) && gold != 0) {
                        wrong = id + ": GetExtraInvestedGold without the extra";
                    } else if (list.HasType(Type::kRefInvestedGold)) {
                        record("invested gold", *a_ref);
                    }

                    // room image space: an image space or null
                    if (const auto* image = list.GetRoomImageSpace(); image && (!list.HasType(Type::kRoomRefData) || image->GetFormType() != RE::ENUM_FORM_ID::kIMGS)) {
                        wrong = id + ": GetRoomImageSpace gave something that isn't a room's image space";
                    } else if (list.HasType(Type::kRoomRefData)) {
                        record(image ? "room image space" : "room data", *a_ref);
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            std::string seen;
            for (const auto& [what, entry] : met) {
                seen += std::format(" {} {} (first {});", what, entry.count, entry.first);
            }
            ctx.note("met", seen.empty() ? "nothing" : seen);
            ctx.note("references", std::format("{} in {} cells", references, cells.size()));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (!met.contains("map marker")) {
                return Step::fail("no map marker in the loaded cells: run it in an exterior (coc SanctuaryExt)");
            }
            return Step::pass(seen);
        }

        // ------------------------------------------------------------------------------------------- AddQueuedItem

        struct Settler
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0;
            int phase = 0; // 0 placing, 1 queue the equip, 2 wait for it, 3 wait for the unequip
        };

        Step finishSettler(Context& ctx, Settler& a_settler, Step a_answer)
        {
            if (const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_settler = {};
            return a_answer;
        }

        /**
         * A settler of the probe's own gets a pistol; AIProcess::AddQueuedItem queues its equip and then its unequip, and
         * the process carries each out (GetCurrentWeapon, tested).
         */
        Step queuedItemSteps(Context& ctx, Settler& a_settler)
        {
            if (a_settler.phase == 0) {
                if (ctx.step() == 0) {
                    auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                    if (!base) {
                        return Step::fail("there is no settler");
                    }
                    const auto& player = *RE::PlayerCharacter::GetSingleton();
                    auto position = player.data.location;
                    position.x += std::sin(player.data.angle.z) * 250.0f;
                    position.y += std::cos(player.data.angle.z) * 250.0f;
                    a_settler.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                    const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                    if (!reference) {
                        return Step::fail("the settler wasn't placed");
                    }
                    ctx.ownRef(reference->GetFormID());
                    return Step::next();
                }
                const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                const auto* process = actor ? actor->currentProcess : nullptr;
                if (process && process->high && process->middleHigh && actor->Get3D()) {
                    a_settler.phase = 1;
                } else if (++a_settler.waited > PLACING_FRAMES) {
                    return finishSettler(ctx, a_settler, Step::fail(std::format("no AI after {} frames", PLACING_FRAMES)));
                }
                return Step::next();
            }
            const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->currentProcess) {
                return finishSettler(ctx, a_settler, Step::fail("the settler is gone"));
            }
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!gun) {
                return finishSettler(ctx, a_settler, Step::fail("there is no 10mm pistol"));
            }
            RE::ObjectEquipParams params;
            params.equipSlot = RE::BGSEquipType::GetEquipSlotForForm(gun, nullptr);
            if (a_settler.phase == 1) {
                actor->AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                actor->currentProcess->AddQueuedItem(actor, true, gun, params);
                a_settler.phase = 2;
                return Step::next();
            }
            const bool holds = actor->GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).object == gun;
            if (a_settler.phase == 2) {
                if (!holds) {
                    return ++a_settler.since < EQUIP_FRAMES ? Step::next() : finishSettler(ctx, a_settler, Step::fail("AddQueuedItem(equip): the settler doesn't take the pistol"));
                }
                ctx.note("equipped after", std::format("{} frames", a_settler.since));
                actor->currentProcess->AddQueuedItem(actor, false, gun, params);
                a_settler.since = 0;
                a_settler.phase = 3;
                return Step::next();
            }
            if (holds) {
                return ++a_settler.since < EQUIP_FRAMES ? Step::next() : finishSettler(ctx, a_settler, Step::fail("AddQueuedItem(unequip): the settler keeps the pistol"));
            }
            ctx.note("unequipped after", std::format("{} frames", a_settler.since));
            return finishSettler(ctx, a_settler, Step::pass("the queued equip and unequip were carried out"));
        }

        // ------------------------------------------------------------------------------------------- camera, player

        struct CameraRun
        {
            RE::TESCameraState* original = nullptr;
            bool povAllowed = true;
            bool vrRefuses = false;
        };

        /**
         * VR's PlayerCamera::PushState (0x12D0070) and Set1stPerson (0x12CC060) do nothing while the game's IVRSystem
         * pointer (0x5BBEAB0, set by its OpenVR start-up) is set: true in a VR session, false on flat.
         */
        bool vrRefusesCameraStates()
        {
            if (!REL::Module::IsVR()) {
                return false;
            }
            static REL::Relocation<void**> system{ REL::VariantOffset(0, 0, 0x5BBEAB0) };
            return *system != nullptr;
        }

        bool isState(const RE::PlayerCamera& a_camera, const RE::CameraState a_state)
        {
            const auto* current = a_camera.currentState.get();
            return current && current == a_camera.cameraStates[a_state].get();
        }

        /**
         * StartAutoVanityMode pushes the auto vanity state, Set1stPerson sets the first person state, StartDialogueMode
         * the dialogue state (VR pushes it): each is the camera's current state the frame after (cameraStates by RTTI).
         * The first two do nothing while the tested PlayerControls::QAllowChangePOV refuses (their bodies' gate; VR's input
         * layers can hold it), and on VR none of the three changes the state while OpenVR runs (vrRefusesCameraStates):
         * the state then stays as it was, and the note says which path ran. The original state comes back at the end.
         */
        Step cameraSteps(Context& ctx, CameraRun& a_run)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera || !camera->currentState) {
                return Step::fail("no camera or current state");
            }
            const auto restore = [&](Step a_answer) {
                if (a_run.original && camera->currentState.get() != a_run.original) {
                    camera->SetState(a_run.original);
                }
                return a_answer;
            };
            switch (ctx.step()) {
            case 0:
                a_run.original = camera->currentState.get();
                a_run.povAllowed = RE::PlayerControls::QAllowChangePOV();
                a_run.vrRefuses = vrRefusesCameraStates();
                ctx.note("original state", className(a_run.original));
                if (a_run.vrRefuses) {
                    ctx.note("VR", "PushState refuses while the IVRSystem pointer is set: every call must leave the state alone (not proven)");
                    a_run.povAllowed = false;
                }
                ctx.note("QAllowChangePOV", a_run.povAllowed ? "true: the states are pushed and set" : "false: the calls must leave the state alone");
                camera->StartAutoVanityMode();
                return Step::next();
            case 1:
                ctx.note("after StartAutoVanityMode", className(camera->currentState.get()));
                if (a_run.povAllowed ? !isState(*camera, RE::CameraStates::kAutoVanity) : camera->currentState.get() != a_run.original) {
                    return restore(Step::fail(a_run.povAllowed ? "StartAutoVanityMode didn't make the auto vanity state current"
                                                               : "StartAutoVanityMode changed the state though the POV may not change"));
                }
                camera->Set1stPerson();
                return Step::next();
            case 2:
                ctx.note("after Set1stPerson", className(camera->currentState.get()));
                if (a_run.povAllowed ? !isState(*camera, RE::CameraStates::kFirstPerson) : camera->currentState.get() != a_run.original) {
                    return restore(
                        Step::fail(a_run.povAllowed ? "Set1stPerson didn't make the first person state current" : "Set1stPerson changed the state though the POV may not change"));
                }
                camera->StartDialogueMode(false);
                return Step::next();
            default:
                ctx.note("after StartDialogueMode", className(camera->currentState.get()));
                if (a_run.vrRefuses) {
                    return restore(camera->currentState.get() == a_run.original ? Step::pass("VR: the three calls left the state alone, as PushState's OpenVR gate says")
                                                                                : Step::fail("StartDialogueMode changed the state though VR's PushState refuses"));
                }
                if (!isState(*camera, RE::CameraStates::kDialogue)) {
                    return restore(Step::fail("StartDialogueMode didn't make the dialogue state current"));
                }
                return restore(Step::pass("auto vanity, first person and dialogue states made current in turn"));
            }
        }

        /**
         * SetBlendingOutFirstPersonRotationOffset's effect at the offsets the four exes' bodies write (flags byte bit 5 at
         * 0xE01 flat / 0x12A1 VR, timer 0xD54 / 0x11C4): true sets the bit; false clears a set bit, and sets a clear one;
         * every call zeroes the timer. On a mount, which an actor's interaction extra (kActorInteraction) makes of the player for
         * one call, only the timer changes. The player's bytes come back afterwards.
         */
        Step blendOutStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsOnMount()) {
                return Step::fail("no player, or the player is on a mount (the call leaves the bit then)");
            }
            auto& flags = at<std::uint8_t>(player, REL::Module::IsVR() ? 0x12A1 : 0xE01);
            auto& timer = at<float>(player, REL::Module::IsVR() ? 0x11C4 : 0xD54);
            const auto savedFlags = flags;
            const auto savedTimer = timer;
            std::string seen;
            bool right = true;
            for (const auto& [start, argument, expected] :
                std::array<std::tuple<bool, bool, bool>, 4>{ { { false, true, true }, { true, false, false }, { false, false, true }, { true, true, true } } }) {
                flags = static_cast<std::uint8_t>(start ? (flags | 0x20) : (flags & ~0x20));
                timer = 5.0f;
                player->SetBlendingOutFirstPersonRotationOffset(argument);
                const bool bit = (flags & 0x20) != 0;
                seen += std::format(" {}+{}->{} timer {}", start ? 1 : 0, argument ? 1 : 0, bit ? 1 : 0, timer);
                right = right && bit == expected && common::fEqual(timer, 0.0f);
            }
            if (!player->extraList->HasType(RE::EXTRA_DATA_TYPE::kActorInteraction)) {
                flags = static_cast<std::uint8_t>(flags & ~0x20);
                timer = 5.0f;
                player->extraList->AddExtra(new RE::BSExtraData(RE::EXTRA_DATA_TYPE::kActorInteraction));
                const bool mounted = player->IsOnMount();
                player->SetBlendingOutFirstPersonRotationOffset(true);
                static_cast<void>(player->extraList->RemoveExtra(RE::EXTRA_DATA_TYPE::kActorInteraction));
                const bool bit = (flags & 0x20) != 0;
                seen += std::format(" on a mount ({}) 0+1->{} timer {}", mounted, bit ? 1 : 0, timer);
                right = right && mounted && !bit && common::fEqual(timer, 0.0f);
            }
            flags = savedFlags;
            timer = savedTimer;
            ctx.note("bit 5 and timer", seen);
            return right ? Step::pass(seen) : Step::fail("the blend-out bit or the timer don't change as the exes' bodies do");
        }

        // ------------------------------------------------------------------------------------------- lip data

        /**
         * Lip data of the probe's own: 60 frames whose weights are k / 10 for target k on every frame. Within the clip the
         * blend of two equal frames is the frame (GetPhonemesForTime reads frameData, row by row); past its end the
         * output is zeroed and the answer is whether it held something.
         */
        Step lipStep(Context& ctx)
        {
            constexpr std::uint32_t frames = 60;
            constexpr std::uint32_t targets = 8;
            std::vector<float> data(frames * targets);
            for (std::uint32_t f = 0; f < frames; ++f) {
                for (std::uint32_t k = 0; k < targets; ++k) {
                    data[f * targets + k] = static_cast<float>(k) / 10.0f;
                }
            }
            std::vector<float*> rows(frames);
            for (std::uint32_t f = 0; f < frames; ++f) {
                rows[f] = data.data() + f * targets;
            }
            RE::LipSynchAnim lip{};
            lip.numFrames = frames;
            lip.startingFrame = 0;
            lip.numPhonemeTargets = targets;
            lip.phonemesByFrame = rows.data();
            lip.modifiersByFrame = nullptr;
            lip.frameData = data.data();
            lip.hasGestures = false;

            std::array<float, 54> out{};
            out.fill(-1.0f);
            lip.GetPhonemesForTime(0.25f, out.data(), targets, static_cast<RE::SEX>(0));
            std::string inside;
            bool insideRight = true;
            for (std::uint32_t k = 0; k < targets; ++k) {
                inside += std::format(" {:.3f}", out[k]);
                insideRight = insideRight && std::abs(out[k] - static_cast<float>(k) / 10.0f) < 0.001f;
            }
            ctx.note("at 0.25 s", inside);

            out.fill(1.0f);
            const bool held = lip.GetPhonemesForTime(100.0f, out.data(), targets, static_cast<RE::SEX>(0));
            const bool zeroed = std::all_of(out.begin(), out.begin() + targets, [](float a_value) {
                return common::fEqual(a_value, 0.0f);
            });
            const bool untouched = common::fEqual(out[targets], 1.0f);
            ctx.note("past the end", std::format("answer {}, zeroed {}, the value past a_count untouched {}", held, zeroed, untouched));
            if (!insideRight) {
                return Step::fail("inside the clip the weights aren't the frames' (k / 10)");
            }
            if (!held || !zeroed || !untouched) {
                return Step::fail("past the clip's end the output isn't zeroed (a_count values) with the answer true");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- inventory alias

        /**
         * A pistol in the probe's toolbox whose stack names the placed pistol as its original reference (an
         * ExtraReferenceHandles of the probe's own, which the remover's RefMatchFunctor reads through the tested
         * GetOriginalReferenceHandle) and holds a quest alias: RemoveQuestAlias for another reference keeps the alias,
         * for the pistol takes it off.
         */
        std::optional<std::string> checkInventoryAlias(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::TESQuest* quest = nullptr;
            auto* alias = refAlias(false, quest);
            if (!gun || !alias) {
                return "no pistol form or plain reference alias";
            }
            a_box.AddObjectToContainer(gun, RE::BSTSmartPointer<RE::ExtraDataList>{ new RE::ExtraDataList() }, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            auto* inventory = a_box.inventoryList;
            if (!inventory) {
                return "the toolbox has no inventory list after AddObjectToContainer";
            }
            const auto index = inventory->FindItemIndex(gun);
            auto* item = index < inventory->data.size() ? &inventory->data[index] : nullptr;
            auto* stack = item ? item->stackData.get() : nullptr;
            if (!stack) {
                return "the pistol has no stack in the toolbox";
            }
            if (!stack->extra) {
                stack->extra.reset(new RE::ExtraDataList());
            }
            auto& list = *stack->extra;
            auto* handles = makeExtra<RE::ExtraReferenceHandles>(Type::kReferenceHandle);
            if (!handles) {
                return "no memory for an ExtraReferenceHandles";
            }
            handles->originalRef = a_pistol.GetHandle();
            list.AddExtra(handles);
            list.AddAliasToExtraInstanceArray(quest, alias, nullptr);
            const bool original = list.GetOriginalReferenceHandle() == a_pistol.GetHandle();
            const bool before = aliasListed(list, alias);
            inventory->RemoveQuestAlias(RE::PlayerCharacter::GetSingleton()->GetHandle(), *alias);
            const bool kept = aliasListed(list, alias);
            inventory->RemoveQuestAlias(a_pistol.GetHandle(), *alias);
            const bool after = aliasListed(list, alias);
            ctx.note("RemoveQuestAlias", std::format("original reference set {}, alias {} -> another reference's call {} -> the pistol's {}", original, before, kept, after));
            if (!original || !before) {
                return "the stack's original reference or alias wasn't set up";
            }
            if (!kept || after) {
                return "RemoveQuestAlias didn't take the alias off the pistol's stack alone";
            }
            return std::nullopt;
        }

        // ------------------------------------------------------------------------------------------- material swap

        std::string normal(std::string_view a_path)
        {
            std::string text{ a_path };
            std::ranges::transform(text, text.begin(), [](unsigned char a_char) {
                return a_char == '/' ? '\\' : static_cast<char>(std::tolower(a_char));
            });
            constexpr std::string_view prefix = "materials\\";
            if (text.starts_with(prefix)) {
                text.erase(0, prefix.size());
            }
            return text;
        }

        /**
         * A world shape whose lighting property's material path (its name) a material swap of the game's replaces:
         * Apply on a clone of the shape (NiObject::Clone, as the model loader copies a model before it applies swaps)
         * changes the clone's material and leaves the world's alone.
         */
        Step materialSwapStep(Context& ctx)
        {
            std::map<std::string, std::pair<RE::BGSMaterialSwap*, std::string>> swaps; // original -> swap, replacement
            for (auto* swap : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMaterialSwap>()) {
                if (!swap) {
                    continue;
                }
                for (const auto& [original, entry] : swap->swapMap) {
                    if (!original.empty() && !entry.swapMaterial.empty() && normal(original.c_str()) != normal(entry.swapMaterial.c_str())) {
                        swaps.try_emplace(normal(original.c_str()), swap, entry.swapMaterial.c_str());
                    }
                }
            }
            RE::BSGeometry* shape = nullptr;
            const std::pair<RE::BGSMaterialSwap*, std::string>* chosen = nullptr;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = shape ? nullptr : a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                if (!property || className(property) != "BSLightingShaderProperty") {
                    return;
                }
                if (const auto found = swaps.find(normal(property->name.c_str())); found != swaps.end()) {
                    shape = geometry;
                    chosen = &found->second;
                }
            });
            ctx.note("swaps", std::format("{} originals", swaps.size()));
            if (!shape || !chosen) {
                return Step::fail("no world shape uses a material a swap replaces");
            }
            auto* worldProperty = static_cast<RE::BSShaderProperty*>(static_cast<RE::NiProperty*>(shape->GetRuntimeData().properties[1].get()));
            auto* worldMaterial = worldProperty->material;
            RE::NiPointer<RE::NiObject> copy{ shape->Clone() };
            auto* copyShape = copy ? static_cast<RE::NiAVObject*>(copy.get())->IsGeometry() : nullptr;
            auto* copyProperty = copyShape ? static_cast<RE::BSShaderProperty*>(static_cast<RE::NiProperty*>(copyShape->GetRuntimeData().properties[1].get())) : nullptr;
            ctx.note("clone", std::format("{}, its property {} ({})", className(copy.get()), className(copyProperty), copyProperty == worldProperty ? "the world's" : "its own"));
            if (!copyProperty || copyProperty == worldProperty) {
                return Step::fail("the clone has no lighting property of its own");
            }
            const auto* before = copyProperty->material;
            const std::string beforeName = copyProperty->name.c_str();
            RE::BGSModelMaterialSwap::Apply(copyShape, chosen->first, FLT_MAX, FLT_MAX, nullptr);
            const auto* after = copyProperty->material;
            const std::string afterName = copyProperty->name.c_str();
            ctx.note("swap",
                std::format("'{}' by {} to '{}': the copy's material {} -> {} ('{}' -> '{}'), the world's kept {}",
                    shape->name.c_str(),
                    formText(chosen->first),
                    chosen->second,
                    static_cast<const void*>(before),
                    static_cast<const void*>(after),
                    beforeName,
                    afterName,
                    worldProperty->material == worldMaterial));
            if (worldProperty->material != worldMaterial) {
                return Step::fail("Apply on the copy changed the world shape's material");
            }
            if (after == before && normal(afterName) != normal(chosen->second)) {
                return Step::fail("Apply didn't give the copy the swap's material");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- fade node

        /**
         * On a fade node of the probe's own: Init sets the fade distances to their largest (FLT_MAX); SetRange keeps large
         * distances as given and raises small ones to the game's minimum; GetMeshLODFadeDistances gives positive,
         * ordered distances that don't follow the bound radius while the node's radius flag (bit 32) is clear;
         * CheckFadeRadius at the camera's place is not false where far away is true; OnVisibleCamera leaves the fades in
         * [0, 1].
         */
        Step fadeNodeStep(Context& ctx)
        {
            RE::NiPointer<RE::BSFadeNode> node{ RE::BSFadeNode::Create() };
            auto* camera = RE::Main::WorldRootCamera();
            if (!node || !camera) {
                return Step::fail("no fade node or camera");
            }
            auto& data = node->GetFadeNodeRuntimeData();
            node->Init();
            const bool initRight = data.nearDistSqr == FLT_MAX && data.farDistSqr == FLT_MAX; // NOLINT: an exact constant
            node->SetRange(1.0e6f, 2.0e6f);
            const bool largeKept = common::fEqual(data.nearDistSqr, 1.0e6f) && common::fEqual(data.farDistSqr, 2.0e6f);
            node->SetRange(1.0f, 2.0f);
            const float raisedNear = data.nearDistSqr;
            const float raisedFar = data.farDistSqr;
            ctx.note("Init, SetRange", std::format("init {}; 1e6/2e6 kept {}; 1/2 -> {} / {}", initRight, largeKept, raisedNear, raisedFar));
            if (!initRight || !largeKept || raisedNear < 1.0f || raisedFar < 2.0f) {
                return Step::fail("Init or SetRange didn't set the fade distances as the engine's bodies do");
            }

            float near1 = 0.0f, far1 = 0.0f, near2 = 0.0f, far2 = 0.0f;
            node->worldBound.fRadius = 10.0f;
            node->GetMeshLODFadeDistances(near1, far1);
            node->worldBound.fRadius = 1000.0f;
            node->GetMeshLODFadeDistances(near2, far2);
            // the distances are the game's LOD fade settings times a scale: their values aren't an invariant, so noted only
            ctx.note("GetMeshLODFadeDistances", std::format("radius 10: {} / {}; radius 1000: {} / {} (not judged)", near1, far1, near2, far2));

            node->Init();
            node->worldBound.fRadius = 50.0f;
            node->world.translate = camera->world.translate;
            const bool close = node->CheckFadeRadius(camera);
            node->world.translate = camera->world.translate + RE::NiPoint3{ 1.0e7f, 0.0f, 0.0f };
            node->SetRange(4.0f, 8.0f);
            const bool distant = node->CheckFadeRadius(camera);
            node->world.translate = camera->world.translate;
            node->Init();
            node->OnVisibleCamera(*camera, false);
            const bool fadesInRange = data.currentFade >= 0.0f && data.currentFade <= 1.0f && data.currentDecalFade >= 0.0f && data.currentDecalFade <= 1.0f;
            ctx.note("CheckFadeRadius, OnVisibleCamera",
                std::format("at the camera {}, 1e7 away {}; fades after OnVisibleCamera {} / {}", close, distant, data.currentFade, data.currentDecalFade));
            if (distant && !close) {
                return Step::fail("CheckFadeRadius says yes far away and no at the camera");
            }
            if (!fadesInRange) {
                return Step::fail("OnVisibleCamera left a fade outside [0, 1]");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- renderer objects

        using RE::BSGraphics::Renderer;

        /**
         * SetVertexBuffer on renderer data of the probe's own (the tested CreateTriShape over a tested CreateVertexBuffer):
         * the new buffer is in, with a reference more, the old one has one less. CreateDynamicTriShape's data (its body
         * fills a TriShape's first 0x20 bytes, then the dynamic size at 0x20): the layout, one reference, a vertex and an
         * index buffer, numVertices times the layout's dynamic stride (its second nibble, in dwords).
         */
        std::optional<std::string> checkRendererData(Context& ctx)
        {
            auto* renderer = Renderer::GetSingleton();
            std::array<float, 9> vertices{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
            std::array<std::uint16_t, 3> indices{ 0, 1, 2 };
            std::uint32_t size = sizeof(vertices);
            auto* first = renderer->CreateVertexBuffer(size, vertices.data(), 12, 3);
            size = sizeof(vertices);
            auto* second = renderer->CreateVertexBuffer(size, vertices.data(), 12, 3);
            if (!first || !second) {
                return "CreateVertexBuffer gave nothing";
            }
            auto* shape = renderer->CreateTriShape(first, 3, indices.data(), 3);
            if (!shape || shape->vertexBuffer != first) {
                return "CreateTriShape didn't take the first buffer";
            }
            const auto firstRefs = first->refCount;
            const auto secondRefs = second->refCount;
            renderer->SetVertexBuffer(shape, second);
            const auto isSwapped = [&] {
                return shape->vertexBuffer == second && second->refCount == secondRefs + 1 && first->refCount == firstRefs - 1;
            };
            // the worker that uploads a new buffer holds it for a moment
            for (int i = 0; i < 50 && !isSwapped(); ++i) {
                Sleep(1);
            }
            const bool swapped = isSwapped();
            ctx.note("SetVertexBuffer", std::format("swapped {} (references {} -> {}, {} -> {})", swapped, firstRefs, first->refCount, secondRefs, second->refCount));
            renderer->DecRef(first);
            renderer->DecRef(second);
            if (!swapped) {
                return "SetVertexBuffer didn't put the new buffer in with a reference, or release the old one";
            }

            // nibble 0: the vertex buffer's stride, nibble 1: the dynamic data's, each in dwords (3: a position)
            constexpr std::uint64_t desc = 0x33;
            constexpr std::uint32_t dynamicStride = ((desc >> 4) & 0xF) * 4;
            auto* dynamic = reinterpret_cast<std::byte*>(renderer->CreateDynamicTriShape(vertices.data(), sizeof(vertices), desc, 3, indices.data(), 3));
            if (!dynamic) {
                return "CreateDynamicTriShape gave nothing";
            }
            const auto* view = reinterpret_cast<const RE::BSGraphics::TriShape*>(dynamic);
            const auto dataSize = *reinterpret_cast<const std::uint32_t*>(dynamic + 0x20);
            ctx.note("CreateDynamicTriShape",
                std::format("desc {:X}, vertex buffer {}, index buffer {}, references {}, dynamic size {}",
                    view->vertexDesc.desc,
                    static_cast<const void*>(view->vertexBuffer),
                    static_cast<const void*>(view->indexBuffer),
                    view->uiRefCount,
                    dataSize));
            const bool right = view->vertexDesc.desc == desc && view->vertexBuffer && view->indexBuffer && view->uiRefCount == 1 && dataSize == 3 * dynamicStride;
            if (view->vertexBuffer) {
                renderer->DecRef(view->vertexBuffer);
            }
            if (view->indexBuffer) {
                renderer->DecRef(view->indexBuffer);
            }
            return right ? std::nullopt : std::optional<std::string>{ "CreateDynamicTriShape's data isn't the layout, buffers and size it was given" };
        }

        struct PassView
        {
            const std::byte* pass;

            [[nodiscard]] const void* shader() const
            {
                return *reinterpret_cast<void* const*>(pass + 0x08);
            }

            [[nodiscard]] const void* property() const
            {
                return *reinterpret_cast<void* const*>(pass + 0x10);
            }

            [[nodiscard]] const void* geometry() const
            {
                return *reinterpret_cast<void* const*>(pass + 0x18);
            }

            [[nodiscard]] std::uint32_t technique() const
            {
                return *reinterpret_cast<const std::uint32_t*>(pass + 0x48);
            }

            [[nodiscard]] const std::byte* next() const
            {
                return *reinterpret_cast<const std::byte* const*>(pass + (REL::Module::IsVR() ? 0x40 : 0x38));
            }
        };

        RE::BSRenderPass* addPass(RE::BSShaderProperty::RenderPassArray& a_array, RE::BSShader* a_shader, RE::BSShaderProperty* a_property, RE::BSGeometry* a_geometry,
            std::uint32_t a_technique)
        {
#ifdef ENABLE_FALLOUT_VR
            return a_array.Add(a_shader, a_property, a_technique, 7, a_geometry, 0, nullptr, nullptr, nullptr, nullptr);
#else
            return a_array.Add(a_shader, a_property, a_geometry, a_technique, 0, nullptr, nullptr, nullptr, nullptr);
#endif
        }

        /**
         * A lighting pass the engine built, for its shader, property and geometry.
         */
        const std::byte* lightingPass(RE::BSGeometry*& a_geometry)
        {
            const std::byte* model = nullptr;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = model ? nullptr : a_object.IsGeometry();
                auto* property = geometry ? geometry->GetRuntimeData().properties[1].get() : nullptr;
                if (!property || className(property) != "BSLightingShaderProperty") {
                    return;
                }
                auto* lighting = static_cast<RE::BSShaderProperty*>(static_cast<RE::NiProperty*>(property));
                for (const auto* pass = reinterpret_cast<const std::byte*>(lighting->renderPassList.passList); pass; pass = PassView{ pass }.next()) {
                    if (PassView{ pass }.geometry() == geometry && PassView{ pass }.property() == lighting) {
                        model = pass;
                        a_geometry = geometry;
                        return;
                    }
                }
            });
            return model;
        }

        /**
         * ClearAfter on a list of the probe's own (three passes by the tested Add, which appends each at the tail): after
         * the head only the head is left; null clears the list. GetSilhouetteRenderPass on a lighting property of the
         * probe's own: it returns the property's debug list, whose head is the pass it makes, with the property and the
         * geometry; a second call gives the same list and head. SetPreRegisteredMaterial puts a world material in a property of
         * the probe's own with a reference of its own, which the property gives back when it goes.
         */
        std::optional<std::string> checkPasses(Context& ctx)
        {
            RE::BSGeometry* geometry = nullptr;
            const auto* model = lightingPass(geometry);
            if (!model) {
                return "no lighting pass in the world";
            }
            auto* shader = const_cast<RE::BSShader*>(static_cast<const RE::BSShader*>(PassView{ model }.shader()));
            auto* property = const_cast<RE::BSShaderProperty*>(static_cast<const RE::BSShaderProperty*>(PassView{ model }.property()));
            const auto technique = PassView{ model }.technique();

            RE::BSShaderProperty::RenderPassArray list;
            auto* head = addPass(list, shader, property, geometry, technique);
            addPass(list, shader, property, geometry, technique);
            addPass(list, shader, property, geometry, technique);
            std::uint32_t before = 0;
            for (const auto* pass = reinterpret_cast<const std::byte*>(list.passList); pass; pass = PassView{ pass }.next()) {
                ++before;
            }
            list.ClearAfter(head);
            const bool onlyHead = list.passList == head && !PassView{ reinterpret_cast<const std::byte*>(head) }.next();
            list.ClearAfter(nullptr);
            ctx.note("ClearAfter", std::format("{} passes -> the head alone {}, null clears {}", before, onlyHead, list.passList == nullptr));
            if (before != 3 || !onlyHead || list.passList) {
                list.Clear();
                return "ClearAfter didn't cut the list after the pass, or null didn't clear it";
            }

            RE::NiPointer<RE::BSLightingShaderProperty> own{ RE::BSLightingShaderProperty::Create() };
            if (!own) {
                return "BSLightingShaderProperty::Create made nothing";
            }
            auto* ownProperty = static_cast<RE::BSShaderProperty*>(own.get());
            // it returns the property's debugRenderPassList, and the pass it makes or reuses is that list's head. It writes
            // the property and geometry there only when the head's shader isn't the silhouette shader yet (a new
            // property's list already has a head on VR): noted, not judged
            const RE::BSShaderProperty::RenderPassArray* silhouette = ownProperty->GetSilhouetteRenderPass(geometry);
            const auto* debugList = &ownProperty->debugRenderPassList;
            const auto* debugHead = silhouette ? reinterpret_cast<const std::byte*>(silhouette->passList) : nullptr;
            const bool headRight = debugHead && PassView{ debugHead }.property() == ownProperty && PassView{ debugHead }.geometry() == geometry;
            const RE::BSShaderProperty::RenderPassArray* again = ownProperty->GetSilhouetteRenderPass(geometry);
            const bool sameHead = again && reinterpret_cast<const std::byte*>(again->passList) == debugHead;
            ctx.note("GetSilhouetteRenderPass",
                std::format("returned {} (the debug list at {}), its head {} with the property and geometry {}; again {}, the same head {}",
                    static_cast<const void*>(silhouette),
                    static_cast<const void*>(debugList),
                    static_cast<const void*>(debugHead),
                    headRight,
                    static_cast<const void*>(again),
                    sameHead));
            if (silhouette != debugList || !debugHead || again != silhouette || !sameHead) {
                return "GetSilhouetteRenderPass didn't give the debug list with a head pass, the same on a second call";
            }

            auto* material = property->material;
            if (!material) {
                return "the world property has no material";
            }
            auto& references = at<std::uint32_t>(material, 0x08);
            const auto referencesBefore = references;
            ownProperty->SetPreRegisteredMaterial(material);
            const bool held = ownProperty->material == material && references == referencesBefore + 1;
            own.reset();
            const bool released = references == referencesBefore;
            ctx.note("SetPreRegisteredMaterial",
                std::format("held {} (references {} -> {}), released with the property {}", held, referencesBefore, referencesBefore + (held ? 1 : 0), released));
            if (!held || !released) {
                return "SetPreRegisteredMaterial didn't hold the material with a reference of its own";
            }
            return std::nullopt;
        }

        /**
         * FindPerPixelLighting_Recurse against a walk of the probe's own in the engine's order (children by index, a
         * node's own children before the next child): the first geometry whose shader property (properties[1]) is a
         * BSLightingShaderProperty by RTTI. On the player's 3D and the world; an empty node gives null.
         */
        std::optional<std::string> checkPerPixel(Context& ctx)
        {
            std::function<RE::BSLightingShaderProperty*(RE::NiNode&)> first = [&](RE::NiNode& a_node) -> RE::BSLightingShaderProperty* {
                for (auto& child : a_node.GetRuntimeData().children) {
                    if (!child) {
                        continue;
                    }
                    if (auto* node = child->IsNode()) {
                        if (auto* found = first(*node)) {
                            return found;
                        }
                    } else if (auto* geometry = child->IsGeometry()) {
                        auto* property = geometry->GetRuntimeData().properties[1].get();
                        if (property && className(property) == "BSLightingShaderProperty") {
                            return static_cast<RE::BSLightingShaderProperty*>(static_cast<RE::NiProperty*>(property));
                        }
                    }
                }
                return nullptr;
            };
            std::string seen;
            for (auto* root : { RE::PlayerCharacter::GetSingleton()->Get3D(), static_cast<RE::NiAVObject*>(RE::Main::GetWorldRootNode()) }) {
                auto* node = root ? root->IsNode() : nullptr;
                if (!node) {
                    continue;
                }
                auto* found = RE::BSLightingShaderProperty::FindPerPixelLighting_Recurse(node);
                auto* expected = first(*node);
                seen += std::format(" {} -> {} (expected {})", node->name.c_str(), static_cast<void*>(found), static_cast<void*>(expected));
                if (found != expected) {
                    ctx.note("FindPerPixelLighting_Recurse", seen);
                    return "FindPerPixelLighting_Recurse isn't the first lighting property in the engine's order";
                }
            }
            RE::NiPointer<RE::NiNode> empty{ RE::NiNode::Create(0) };
            const auto* none = RE::BSLightingShaderProperty::FindPerPixelLighting_Recurse(empty.get());
            ctx.note("FindPerPixelLighting_Recurse", seen + std::format("; empty node {}", static_cast<const void*>(none)));
            return none ? std::optional<std::string>{ "an empty node gave a property" } : std::nullopt;
        }

        // ------------------------------------------------------------------------------------------- controllers

        RE::NiControllerManager* managerOf(RE::NiAVObject* a_root)
        {
            static REL::Relocation<const RE::NiRTTI*> managerRTTI{ RE::NiControllerManager::Ni_RTTI };
            RE::NiControllerManager* found = nullptr;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                if (!found) {
                    auto* controller = a_object.GetController(managerRTTI.get());
                    if (controller && className(controller) == "NiControllerManager") {
                        auto* manager = static_cast<RE::NiControllerManager*>(controller);
                        found = manager->GetSequenceCount() > 0 ? manager : nullptr;
                    }
                }
            });
            return found;
        }

        /**
         * On a deep copy of an animated 3D (the probe's toolbox's, else a loaded reference's): a sequence activated (the
         * engine's Activate) is anchored by its first Update (lastTime 0: the offset becomes -time) and moved by the next
         * (lastTime the time since), and DeactivateAll leaves every sequence of the manager inactive.
         */
        std::optional<std::string> checkControllers(Context& ctx, RE::TESObjectREFR& a_box)
        {
            RE::NiAVObject* source = a_box.Get3D();
            if (!managerOf(source)) {
                source = nullptr;
                if (auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell()) {
                    cell->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                        if (a_ref && a_ref->Get3D() && managerOf(a_ref->Get3D())) {
                            source = a_ref->Get3D();
                            return RE::BSContainer::ForEachResult::kStop;
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                }
            }
            if (!source) {
                return "no 3D with a controller manager (the toolbox or a reference of the cell)";
            }
            RE::NiPointer<RE::NiObject> copy;
            source->CreateDeepCopy(copy);
            auto* manager = copy ? managerOf(static_cast<RE::NiAVObject*>(copy.get())) : nullptr;
            if (!manager) {
                return "the deep copy has no controller manager";
            }
            auto* sequence = manager->GetSequenceAt(0);
            sequence->Activate(0, true, 1.0f, 0.0f, nullptr, false);
            const auto activated = sequence->state.get();
            sequence->Update(1.0f, true);
            const float anchored = sequence->lastTime;
            sequence->Update(2.25f, true);
            const float last = sequence->lastTime;
            manager->DeactivateAll(0.0f);
            std::uint32_t active = 0;
            for (std::uint16_t i = 0; i < manager->GetSequenceCount(); ++i) {
                if (auto* each = manager->GetSequenceAt(i); each && each->state.get() != RE::NiControllerSequence::AnimState::kInactive) {
                    ++active;
                }
            }
            ctx.note("sequence",
                std::format("'{}' of {}: state {} after Activate, lastTime {} after Update(1.0), {} after Update(2.25), {} still active after DeactivateAll",
                    sequence->name.c_str(),
                    manager->GetSequenceCount(),
                    static_cast<int>(activated),
                    anchored,
                    last,
                    active));
            if (activated == RE::NiControllerSequence::AnimState::kInactive) {
                return "Activate didn't start the sequence (set up)";
            }
            if (!common::fEqual(anchored, 0.0f) || !common::fEqual(last, 1.25f)) {
                return "Update didn't anchor the sequence at its first time and move it by the next";
            }
            return active ? std::optional<std::string>{ "DeactivateAll left a sequence active" } : std::nullopt;
        }

        // ------------------------------------------------------------------------------------------- NiStream

        std::uint32_t g_postProcessCalls = 0;
        std::string g_postProcessClass;

        // the loaded object goes with the reader the probe destroys after the load: its class is read here
        void countPostProcess(RE::NiStream&, RE::NiObject* a_object)
        {
            ++g_postProcessCalls;
            g_postProcessClass = className(a_object);
        }

        /**
         * A node saved to memory by a stream of the probe's own and loaded by another: a function registered with
         * RegisterPostProcessFunction is called once per load with the loaded node; after UnregisterPostProcessFunction it
         * isn't.
         */
        Step postProcessStep(Context& ctx)
        {
            RE::NiPointer<RE::NiObject> node{ RE::NiStream::CreateObjectByRTTI("NiNode") };
            auto* writer = RE::NiStream::Create();
            if (!node || !writer) {
                return Step::fail("no node or stream");
            }
            writer->InsertObject(node.get());
            char* buffer = nullptr;
            std::uint64_t size = 0;
            const bool saved = writer->Save(buffer, size);
            writer->Destroy();
            if (!saved || !buffer || !size) {
                return Step::fail("the stream didn't save the node to memory");
            }
            const auto load = [&]() {
                auto* reader = RE::NiStream::Create();
                const bool loaded = reader && reader->Load(buffer, size);
                if (reader) {
                    reader->Destroy();
                }
                return loaded;
            };
            g_postProcessCalls = 0;
            g_postProcessClass.clear();
            RE::NiStream::RegisterPostProcessFunction(countPostProcess);
            const bool firstLoad = load();
            const auto registered = g_postProcessCalls;
            const auto object = g_postProcessClass;
            RE::NiStream::UnregisterPostProcessFunction(countPostProcess);
            const bool secondLoad = load();
            const auto unregistered = g_postProcessCalls - registered;
            ctx.note("post-process", std::format("loads {} {}: {} calls registered (object {}), {} after unregistering", firstLoad, secondLoad, registered, object, unregistered));
            if (!firstLoad || !secondLoad) {
                return Step::fail("the saved node didn't load");
            }
            if (registered != 1 || object != "NiNode" || unregistered != 0) {
                return Step::fail("the post-process function wasn't called once with the node, or was called after UnregisterPostProcessFunction");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R12", "r9-extra-set", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "r9's ExtraDataList setters and getters on a placed toolbox and pistol: activate parents, alias instances, "
                           "dismemberment, followers, friend hits, rooms, run-once packages, text data, from-alias, input layer, instance "
                           "data, ragdoll, spell light, starting position, power links, location ref types, teleport marker, enable-state "
                           "flags, trespass, portal, occlusion shape, playable weapon, owner, package flags, global, cached scale, "
                           "essential / protected",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, false, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol) {
                auto error = checkParentsAliases(ctx, a_box, a_pistol);
                error = error ? error : checkLinksAndData(ctx, a_box, a_pistol);
                return error ? error : checkFlagsAndMade(ctx, a_box, a_pistol);
            });
        });

    REBENCH_PROBE("R12", "r9-extra-world", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 3,
            .description = "r9's getters of extras only the engine fills (map marker, graph manager, biped, loop sound, multibound, "
                           "invested gold, room image space) on the loaded cells' references, against the extras and the references' "
                           "own answers; best in an exterior with settlements (coc SanctuaryExt)",
        },
        worldGetters);

    REBENCH_PROBE("R12", "r9-queued-item", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2200,
            .description = "AIProcess::AddQueuedItem queues a settler's equip and unequip of a pistol, which its process carries out",
        },
        [](Context& ctx) {
            return queuedItemSteps(ctx, ctx.state<Settler>());
        });

    REBENCH_PROBE("R12", "r9-camera-states", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlayerCamera::StartAutoVanityMode, Set1stPerson and StartDialogueMode make their state current; the "
                           "original state comes back",
        },
        [](Context& ctx) {
            return cameraSteps(ctx, ctx.state<CameraRun>());
        });

    REBENCH_PROBE("R12", "r9-player-blend-out", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "PlayerCharacter::SetBlendingOutFirstPersonRotationOffset's bit and timer, off a mount and on one, the player's bytes restored",
        },
        blendOutStep);

    REBENCH_PROBE("R12", "r9-lip-phonemes", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "LipSynchAnim::GetPhonemesForTime on lip data of the probe's own: the frames' weights inside the clip, "
                           "zeroes past its end",
        },
        lipStep);

    REBENCH_PROBE("R12", "r9-inventory-alias", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BGSInventoryList::RemoveQuestAlias on a toolbox stack whose original reference is a placed pistol",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, false, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol) {
                return checkInventoryAlias(ctx, a_box, a_pistol);
            });
        });

    REBENCH_PROBE("R12", "r9-material-swap", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BGSModelMaterialSwap::Apply of a game swap on a deep copy of a world shape that uses its original material",
        },
        materialSwapStep);

    REBENCH_PROBE("R12", "r9-fade-node", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BSFadeNode Init, SetRange, GetMeshLODFadeDistances, CheckFadeRadius and OnVisibleCamera on a fade node "
                           "of the probe's own",
        },
        fadeNodeStep);

    REBENCH_PROBE("R12", "r9-render-objects", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "Renderer::SetVertexBuffer and CreateDynamicTriShape on renderer data of the probe's own; "
                           "RenderPassArray::ClearAfter, GetSilhouetteRenderPass, SetPreRegisteredMaterial, "
                           "FindPerPixelLighting_Recurse",
        },
        [](Context& ctx) -> Step {
            auto error = checkRendererData(ctx);
            error = error ? error : checkPasses(ctx);
            error = error ? error : checkPerPixel(ctx);
            return error ? Step::fail(*error) : Step::pass();
        });

    REBENCH_PROBE("R12", "r9-controllers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "NiControllerSequence::Update and NiControllerManager::DeactivateAll on a deep copy of an animated 3D "
                           "(the probe's toolbox, else a reference of the cell)",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, true, [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR&) {
                return checkControllers(ctx, a_box);
            });
        });

    REBENCH_PROBE("R12", "r9-nistream-postprocess", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "NiStream::RegisterPostProcessFunction / UnregisterPostProcessFunction around loads of a node the probe "
                           "saved to memory",
        },
        postProcessStep);
}

// ---- part fntypes
namespace re_bench::probe::r12_fntypes
{
    namespace
    {
        // a toolbox without items, scripts or respawn, and a 10mm pistol
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        // WorkshopNPC, a settler every runtime has
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : std::string("none");
        }

        RE::ObjectRefHandle place(Context& ctx, const RE::TESFormID a_base, const float a_forward, const float a_side, const float a_heading)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            if (!base) {
                return {};
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * a_forward + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_forward - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*base, position, a_heading);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void remove(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        RE::BGSKeyword* firstKeyword()
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<RE::BGSKeyword>();
            return forms.empty() ? nullptr : forms[0];
        }

        class AliasCollector : public RE::TESObjectREFRDef::IAliasFunctor
        {
        public:
            std::uint32_t Visit(RE::BGSRefAlias* a_alias) override
            {
                seen.push_back(a_alias);
                return 1;
            }

            std::vector<RE::BGSRefAlias*> seen;
        };

        class ChildCollector : public RE::TESObjectREFRDef::ILinkedReferenceFunctor
        {
        public:
            std::uint32_t Visit(RE::BGSKeyword* a_keyword, RE::TESObjectREFR* a_child) override
            {
                seen.emplace_back(a_keyword, a_child);
                return 1;
            }

            std::vector<std::pair<RE::BGSKeyword*, RE::TESObjectREFR*>> seen;
        };

        /**
         * SetOcclusionPlaneLinkedRefData puts a block of the game's heap into a new ExtraOcclusionPlaneRefData (read
         * through CL's extra by type), GetOcclusionPlaneLinkedRefData gives it back, and null removes the extra.
         */
        std::optional<std::string> checkOcclusion(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;
            if (list.GetByType<RE::ExtraOcclusionPlaneRefData>()) {
                return "the placed toolbox has occlusion plane data already";
            }
            // the extra owns the block and frees it with the game's heap; its size isn't known, so it is generous
            auto* data = static_cast<RE::OcclusionPlaneLinkedRefData*>(RE::calloc(1, 0x100));
            list.SetOcclusionPlaneLinkedRefData(data);
            const auto* extra = list.GetByType<RE::ExtraOcclusionPlaneRefData>();
            const void* held = extra ? extra->data : nullptr;
            const auto* got = list.GetOcclusionPlaneLinkedRefData();
            list.SetOcclusionPlaneLinkedRefData(nullptr);
            const bool removed = list.GetByType<RE::ExtraOcclusionPlaneRefData>() == nullptr;
            ctx.note("occlusion plane data",
                std::format("set {}, the extra holds {}, Get gives {}, removed by null {}", static_cast<void*>(data), held, static_cast<const void*>(got), removed));
            if (!extra || held != data) {
                return "SetOcclusionPlaneLinkedRefData didn't put the data into ExtraOcclusionPlaneRefData";
            }
            if (got != data) {
                return "GetOcclusionPlaneLinkedRefData doesn't give the data back";
            }
            return removed ? std::nullopt : std::optional<std::string>("SetOcclusionPlaneLinkedRefData(null) left the extra");
        }

        /**
         * After the tested SetLinkedRef links the toolbox to the pistol by a keyword, the pistol's ForEachLinkedRefChild
         * visits the toolbox with that keyword, and every child it visits links back by the tested GetLinkedRef.
         */
        std::optional<std::string> checkChildren(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            const auto keyword = firstKeyword();
            if (!keyword || !a_pistol.extraList) {
                return "no keyword form, or the pistol has no extra list";
            }
            a_box.SetLinkedRef(&a_pistol, keyword);
            ChildCollector children;
            a_pistol.extraList->ForEachLinkedRefChild(children);
            a_box.SetLinkedRef(nullptr, keyword);
            ChildCollector after;
            a_pistol.extraList->ForEachLinkedRefChild(after);
            bool found = false;
            std::string text;
            for (const auto& [linkKeyword, child] : children.seen) {
                text += std::format("{}/{} ", formText(linkKeyword), formText(child));
                found = found || (child == &a_box && linkKeyword == keyword);
                if (child && child != &a_box && (!child->extraList || child->extraList->GetLinkedRef(linkKeyword) != &a_pistol)) {
                    return std::format("child {} doesn't link back to the pistol", formText(child));
                }
            }
            ctx.note("linked-ref children", std::format("{}(box {}, keyword {}); after unlinking {}", text, formText(&a_box), formText(keyword), after.seen.size()));
            return found ? std::nullopt : std::optional<std::string>("ForEachLinkedRefChild didn't visit the linked toolbox");
        }

        /**
         * The player's quest aliases: ExtraAliasInstanceArray::ForEachAlias visits the entries CL's aliasArray maps, in
         * order; ExtraDataList::ForEachAliasInExtraInstanceArray the same as the tested TESObjectREFR::ForEachAlias.
         */
        std::optional<std::string> checkAliases(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (!player.extraList) {
                return "the player has no extra list";
            }
            auto* extra = player.extraList->GetByType<RE::ExtraAliasInstanceArray>();
            if (!extra) {
                return "the player has no ExtraAliasInstanceArray";
            }
            std::vector<RE::BGSRefAlias*> mapped;
            for (const auto& entry : extra->aliasArray) {
                if (entry.alias) {
                    mapped.push_back(entry.alias);
                }
            }
            AliasCollector direct;
            extra->ForEachAlias(direct);
            AliasCollector viaList;
            player.extraList->ForEachAliasInExtraInstanceArray(viaList);
            AliasCollector viaRef;
            player.ForEachAlias(viaRef);
            ctx.note("aliases",
                std::format("mapped {}, ForEachAlias {}, ForEachAliasInExtraInstanceArray {}, TESObjectREFR::ForEachAlias {}",
                    mapped.size(),
                    direct.seen.size(),
                    viaList.seen.size(),
                    viaRef.seen.size()));
            if (mapped.empty()) {
                return "the player holds no alias to compare";
            }
            if (direct.seen != mapped) {
                return "ExtraAliasInstanceArray::ForEachAlias doesn't visit aliasArray's aliases in order";
            }
            return viaList.seen == viaRef.seen ? std::nullopt : std::optional<std::string>("ForEachAliasInExtraInstanceArray and TESObjectREFR::ForEachAlias differ");
        }

        struct Placed
        {
            RE::ObjectRefHandle box;
            RE::ObjectRefHandle pistol;
        };

        Step extraSteps(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                remove(ctx, placed.pistol);
                return a_answer;
            };
            if (ctx.step() == 0) {
                placed.box = place(ctx, TOOLBOX, 150.0f, -60.0f, 0.0f);
                placed.pistol = place(ctx, PISTOL, 150.0f, 60.0f, 0.0f);
                return placed.box && placed.pistol ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            const auto box = placed.box.get();
            const auto pistol = placed.pistol.get();
            if (!box || !pistol || !box->extraList) {
                return finish(Step::fail("the placed references are gone, or the toolbox has no extra list"));
            }
            auto error = checkOcclusion(ctx, *box);
            error = error ? error : checkChildren(ctx, *box, *pistol);
            error = error ? error : checkAliases(ctx);
            return finish(error ? Step::fail(*error) : Step::pass());
        }

        struct Settler
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * GatherDetectionFormulaData(kFormula) gives the inputs the tested CalculateDetectionFormula reports for the same
         * pair; GetUnderWaterLocationOnReference stays near each actor's position.
         */
        std::optional<std::string> checkActors(Context& ctx, RE::Actor& a_settler)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::DetectionData formula{};
            a_settler.CalculateDetectionFormula(player, formula);
            RE::DetectionFormulaData gathered{};
            const bool ok = RE::GatherDetectionFormulaData(&a_settler, &player, &gathered, RE::DETECTION_FORMULA_TYPE::kFormula);
            ctx.note("gathered",
                std::format("{}: light {:.2f} / {:.2f}, distance {:.1f} / {:.1f}, visual range {:.1f} / {:.1f}, perception {:.1f} / {:.1f}",
                    ok,
                    gathered.lightLevel,
                    formula.lightLevel,
                    gathered.targetDistance,
                    formula.targetDistance,
                    gathered.visualDetectionDistance,
                    formula.visualDetectionDistance,
                    gathered.perception,
                    formula.perception));
            if (!ok) {
                return "GatherDetectionFormulaData found nothing to detect by";
            }
            // both read the same actors in one frame; the distance may move by a step's walk
            if (!common::fEqual(gathered.lightLevel, formula.lightLevel) || !common::fEqual(gathered.visualDetectionDistance, formula.visualDetectionDistance) ||
                !common::fEqual(gathered.perception, formula.perception) || std::abs(gathered.targetDistance - formula.targetDistance) > 5.0f) {
                return "GatherDetectionFormulaData's inputs aren't CalculateDetectionFormula's";
            }
            for (RE::Actor* actor : { static_cast<RE::Actor*>(&player), &a_settler }) {
                const RE::NiPoint3A point = actor->GetUnderWaterLocationOnReference();
                const float distance = point.GetDistance(actor->data.location);
                ctx.note(std::format("under-water point {}", formText(actor)), std::format("{:.1f} {:.1f} {:.1f}, {:.1f} from its position", point.x, point.y, point.z, distance));
                // the pose bounds' centre is within the actor's height of its feet
                if (!std::isfinite(distance) || distance > 200.0f) {
                    return std::format("{}'s under-water point is {:.1f} from its position", formText(actor), distance);
                }
            }
            return std::nullopt;
        }

        Step actorSteps(Context& ctx)
        {
            auto& settler = ctx.state<Settler>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, settler.handle);
                return a_answer;
            };
            if (ctx.step() == 0) {
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                settler.handle = place(ctx, SETTLER, 250.0f, 0.0f, player.data.angle.z + std::numbers::pi_v<float>);
                return settler.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = settler.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            if (!process || !process->high || !process->middleHigh || !actor->Get3D()) {
                return ++settler.waited > PLACING_FRAMES ? finish(Step::fail("the settler got no AI")) : Step::next();
            }
            const auto error = checkActors(ctx, *actor);
            return finish(error ? Step::fail(*error) : Step::pass());
        }
    }

    REBENCH_PROBE("R12", "fntypes-extra", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "Occlusion plane data, linked-reference children and quest aliases through ExtraDataList and "
                           "ExtraAliasInstanceArray, on a placed toolbox and pistol and the player",
        },
        [](Context& ctx) -> Step {
            return extraSteps(ctx);
        });

    REBENCH_PROBE("R12", "fntypes-actor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "GatherDetectionFormulaData against CalculateDetectionFormula for a placed settler and the player; "
                           "GetUnderWaterLocationOnReference near both",
        },
        [](Context& ctx) -> Step {
            return actorSteps(ctx);
        });
}

// ---- part r7q
namespace re_bench::probe::r12_r7q
{
    namespace
    {
        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Each ID of one VTABLE entry is a vtable of the class `decorated` names, the first for the part at 0, the others
         * in order. Returns the first problem, or nothing.
         */
        template <class T, std::size_t N>
        std::optional<std::string> checkEntry(const std::string_view decorated, const std::array<T, N>& ids)
        {
            std::int64_t last = -1;
            for (std::size_t i = 0; i < N; ++i) {
                const std::uintptr_t vtable = ids[i].address();
                const auto name = re::rttiName(&vtable);
                const auto offset = baseOffset(vtable);
                if (!name || !offset) {
                    return std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                }
                if (name->decorated != decorated) {
                    return std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                }
                if (*offset <= last || (i == 0 && *offset != 0)) {
                    return std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                }
                last = *offset;
            }
            return std::nullopt;
        }

        Step checkVtableIds(Context& ctx)
        {
            std::optional<std::string> problem;
            int entries = 0;
            const auto check = [&](const std::string_view decorated, const auto& ids) {
                if (!problem) {
                    problem = checkEntry(decorated, ids);
                    ++entries;
                }
            };
            check(".?AVWorkshop_CaravanMenu@@", RE::VTABLE::Workshop_CaravanMenu);
            check(".?AVFXWorkshopCaravanMenu@Workshop_CaravanMenu@@", RE::VTABLE::Workshop_CaravanMenu__FXWorkshopCaravanMenu);
            check(".?AUKeyMask@hknpCompressedMeshShapeInternals@@", RE::VTABLE::hknpCompressedMeshShapeInternals__KeyMask);
            check(".?AULeafCollector@hkcdSimdTree@@", RE::VTABLE::hkcdSimdTree__LeafCollector);
            if (problem) {
                return Step::fail(*problem);
            }
            ctx.note("entries", std::to_string(entries));
            return Step::pass(std::format("{} VTABLE entries are their class's vtables by RTTI", entries));
        }

        /**
         * GetFormTypeName's C++ body against the game's own function for every form type with a factory: the game's
         * takes the type on 1.10.163 and VR, a form of the type on 1.10.984 and later (types without a loaded form are
         * skipped there).
         */
        Step checkFormTypeName(Context& ctx)
        {
            const REL::VariantID gameId(1292628, 2193068, 0x158CE0);
            const auto address = gameId.address();
            if (!address) {
                return Step::fail("no address for the game's GetFormTypeName");
            }
            const bool byForm = REL::Module::IsNG(); // 1.10.984 and 1.11.x
            std::map<std::uint32_t, const RE::TESForm*> sample;
            if (byForm) {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock locker(lock.get());
                if (forms) {
                    for (const auto& [id, form] : *forms) {
                        if (form) {
                            sample.try_emplace(static_cast<std::uint32_t>(std::to_underlying(form->GetFormType())), form);
                        }
                    }
                }
            }
            const auto factories = RE::IFormFactory::GetFormFactories();
            int compared = 0, skipped = 0, withoutFactory = 0;
            for (std::uint32_t type = 0; type < factories.size(); ++type) {
                const auto formType = static_cast<RE::ENUM_FORM_ID>(type);
                const char* ours = RE::TESForm::GetFormTypeName(formType);
                const char* game = nullptr;
                if (byForm) {
                    const auto it = sample.find(type);
                    if (it == sample.end()) {
                        ++skipped;
                        continue;
                    }
                    game = reinterpret_cast<const char* (*)(const RE::TESForm*)>(address)(it->second);
                } else {
                    game = reinterpret_cast<const char* (*)(std::uint8_t)>(address)(static_cast<std::uint8_t>(type));
                }
                if (!factories[type]) {
                    ++withoutFactory;
                }
                if (!ours || !game || std::strcmp(ours, game) != 0) {
                    return Step::fail(std::format("type {}: ours \"{}\", the game's \"{}\"", type, ours ? ours : "(null)", game ? game : "(null)"));
                }
                ++compared;
            }
            ctx.note("compared", std::format("{} types ({} without a factory), {} skipped (no loaded form)", compared, withoutFactory, skipped));
            ctx.note("weapon", RE::TESForm::GetFormTypeName(RE::ENUM_FORM_ID::kWEAP));
            if (compared < 50) {
                return Step::fail(std::format("only {} types compared", compared));
            }
            return Step::pass(std::format("{} form types give the game's own name", compared));
        }

        /**
         * The game's translator: its vtable's slots 02-04 are the functions the Address Library names
         * (BSScaleformTranslator::Translate, Translator::OnWordWrapping and slot 04), so the wrappers' slot numbers
         * hold; GetCaps answers the game's 0, and slot 04 maps the characters it is given back to their places.
         */
        Step checkTranslator(Context& ctx)
        {
            const auto* manager = RE::BSScaleformManager::GetSingleton();
            const auto translatorPtr = manager ? manager->GetTranslator() : RE::Scaleform::Ptr<RE::BSScaleformTranslator>{};
            auto* translator = translatorPtr.get();
            if (!translator) {
                return Step::fail("BSScaleformManager has no translator");
            }
            const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(translator);
            const std::pair<int, REL::VariantID> slots[] = {
                { 2, REL::VariantID(1581081, 2295299, 0x2371600) }, // BSScaleformTranslator::Translate
                { 3, REL::VariantID(917646, 2287941, 0x21B8D00) }, // Translator::OnWordWrapping
                { 4, REL::VariantID(879384, 2287940, 0x21B88F0) }, // Translator slot 04
            };
            for (const auto& [slot, id] : slots) {
                if (vtable[slot] != id.address()) {
                    return Step::fail(std::format("slot {:02X} is {:#x}, the Address Library's function {:#x}", slot, vtable[slot], id.address()));
                }
            }
            const auto caps = translator->GetCaps();
            ctx.note("GetCaps", std::to_string(caps));
            if (caps != 0) {
                return Step::fail(std::format("GetCaps answers {}, the game's body answers 0", caps));
            }

            constexpr std::wstring_view text = L"a(b)";
            wchar_t out[8]{};
            std::uint32_t index[8]{};
            std::uint8_t flags[8]{};
            const bool result = translator->Unk_04(text.data(), text.size(), out, index, flags);
            std::string seen;
            bool taken[8]{};
            for (std::size_t k = 0; k < text.size(); ++k) {
                seen += std::format("{}:{}:{} ", static_cast<char>(out[k]), index[k], flags[k]);
                if (index[k] >= text.size() || taken[index[k]]) {
                    ctx.note("Unk_04", seen);
                    return Step::fail(std::format("Unk_04: the index at {} is {}, not a new place in the text", k, index[k]));
                }
                taken[index[k]] = true;
                const wchar_t source = text[index[k]];
                const wchar_t mirrored = source == L'(' ? L')' : source == L')' ? L'(' : source;
                if (out[k] != source && out[k] != mirrored) {
                    ctx.note("Unk_04", seen);
                    return Step::fail(std::format("Unk_04: character {} is not the text's character {} or its mirror", k, index[k]));
                }
            }
            ctx.note("Unk_04", std::format("{}returns {}", seen, result));
            return Step::pass("the translator's slots 02-04 are the Address Library's functions; GetCaps and slot 04 answer as the game's bodies do");
        }
    }

    REBENCH_PROBE("R12", "r7q-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "The VTABLE entries of Workshop_CaravanMenu (and FXWorkshopCaravanMenu), hknpCompressedMeshShapeInternals::KeyMask and "
                           "hkcdSimdTree::LeafCollector are their class's vtables by RTTI, on every runtime",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });

    REBENCH_PROBE("R12", "r7q-form-type-name", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 30,
            .description = "TESForm::GetFormTypeName's C++ body gives the game's own function's name for every form type (the type on 1.10.163/VR, "
                           "a form of it on 1.10.984+)",
        },
        [](Context& ctx) -> Step {
            return checkFormTypeName(ctx);
        });

    REBENCH_PROBE("R12", "r7q-translator", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "Scaleform::GFx::Translator's wrappers: the game translator's slots 02-04 are the functions the Address Library names, "
                           "GetCaps answers 0 and slot 04 maps the text's characters to their places",
        },
        [](Context& ctx) -> Step {
            return checkTranslator(ctx);
        });

    /**
     * BGSActionData's virtual CreateCopy and DoIt on a TESActionData the engine makes for the player's look action: the
     * object's vtable slots 04 and 05 are what a call through a BGSActionData* reaches (slot 05 the function the Address
     * Library names for TESActionData::DoIt), the copy is a TESActionData of the same reference, action and priority,
     * and DoIt through the base gives an idle or none, as the qualified call does.
     */
    Step checkActionData(Context& ctx)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionLook);
        if (!player || !action) {
            return Step::fail("no player or no look action");
        }
        RE::ScopedActionData data(RE::ActionInput::ACTIONPRIORITY::kTry, player, action);
        RE::BGSActionData* base = data.get();
        const auto* vtable = *reinterpret_cast<const std::uintptr_t* const*>(base);
        static const REL::Relocation<std::uintptr_t> doIt{ REL::RelocationID(390914, 2234273) };
        ctx.note("slot 05", std::format("{:#x}, TESActionData::DoIt {:#x}", vtable[5] - REL::Module::get().base(), doIt.address() - REL::Module::get().base()));
        if (vtable[5] != doIt.address()) {
            return Step::fail("the TESActionData's slot 05 isn't TESActionData::DoIt");
        }
        auto* copy = base->CreateCopy();
        const auto copyName = copy ? re::rttiName(copy) : std::nullopt;
        const bool copyRight = copy && copyName && copyName->name == "TESActionData" && copy->ref.get() == player && copy->action == action &&
                               copy->priority == RE::ActionInput::ACTIONPRIORITY::kTry && copy != base;
        ctx.note("CreateCopy", std::format("{} ({})", static_cast<const void*>(copy), copyName ? copyName->name : std::string("no RTTI")));
        if (copy) {
            // the deleting destructor (slot 00) with 1: the copy is the engine's allocation
            using func_t = void (*)(void*, std::uint32_t);
            (*reinterpret_cast<func_t**>(copy))[0](copy, 1);
        }
        if (!copyRight) {
            return Step::fail("CreateCopy didn't give a TESActionData of the same reference, action and priority");
        }
        const bool done = base->DoIt();
        auto* idle = data->idle;
        ctx.note("DoIt", std::format("{} through BGSActionData*, idle {}", done, idle ? std::format("{:08X}", idle->GetFormID()) : std::string("none")));
        if (idle && idle->GetFormType() != RE::ENUM_FORM_ID::kIDLE) {
            return Step::fail("DoIt through the base left an idle that is no idle");
        }
        if (done && !idle) {
            return Step::fail("DoIt through the base went through without an idle");
        }
        return Step::pass();
    }

    REBENCH_PROBE("R12", "r7q-action-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "BGSActionData's virtual CreateCopy and DoIt through a BGSActionData* to the player's look action the engine makes: "
                           "slot 05 is TESActionData::DoIt, the copy is a TESActionData of the same input",
        },
        [](Context& ctx) -> Step {
            return checkActionData(ctx);
        });
}

// ---- part cls
namespace re_bench::probe::r12_cls
{
    namespace
    {
        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Counts the table's vtables that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (name->decorated != decorated) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkVtableIds(Context& ctx)
        {
            Checked checked;
            checked.entry(".?AVAtmosphere@@", RE::VTABLE::Atmosphere);
            checked.entry(".?AVBGSGamebryoSequenceGenerator@@", RE::VTABLE::BGSGamebryoSequenceGenerator);
            checked.entry(".?AVBGSReferenceGroup@@", RE::VTABLE::BGSReferenceGroup);
            checked.entry(".?AVBGSRetargetOnDeleteExtraData@@", RE::VTABLE::BGSRetargetOnDeleteExtraData);
            checked.entry(".?AVRootFacade@BGSStaticCollection@@", RE::VTABLE::BGSStaticCollection__RootFacade);
            checked.entry(".?AVBGSStoryManagerQuestFinder@@", RE::VTABLE::BGSStoryManagerQuestFinder);
            checked.entry(".?AVBGSSynchronizedAnimationInstance@@", RE::VTABLE::BGSSynchronizedAnimationInstance);
            checked.entry(".?AVBSAlignBoneModifier@@", RE::VTABLE::BSAlignBoneModifier);
            checked.entry(".?AVBSAssignVariablesModifier@@", RE::VTABLE::BSAssignVariablesModifier);
            checked.entry(".?AVBSAudioManagerThread@@", RE::VTABLE::BSAudioManagerThread);
            checked.entry(".?AVBSBoneSwitchGenerator@@", RE::VTABLE::BSBoneSwitchGenerator);
            checked.entry(".?AVBSBoneSwitchGeneratorBoneData@@", RE::VTABLE::BSBoneSwitchGeneratorBoneData);
            checked.entry(".?AVBSTriShapeBuffer@BSClothUtils@@", RE::VTABLE::BSClothUtils__BSTriShapeBuffer);
            checked.entry(".?AVBSDirectAtCapturePoseModifier@@", RE::VTABLE::BSDirectAtCapturePoseModifier);
            checked.entry(".?AVBSDistantObjectInstanceDataBlock@@", RE::VTABLE::BSDistantObjectInstanceDataBlock);
            checked.entry(".?AVBSFaceGenNiNode@@", RE::VTABLE::BSFaceGenNiNode);
            checked.entry(".?AVBSGeometryListCullingProcess@@", RE::VTABLE::BSGeometryListCullingProcess);
            checked.entry(".?AVBSGrassShaderProperty@@", RE::VTABLE::BSGrassShaderProperty);
            checked.entry(".?AVBSIAudioEffectVisitorBase@@", RE::VTABLE::BSIAudioEffectVisitorBase);
            checked.entry(".?AVBSLimbCycleModifier@@", RE::VTABLE::BSLimbCycleModifier);
            checked.entry(".?AVBSLimbIKModifier@@", RE::VTABLE::BSLimbIKModifier);
            checked.entry(".?AVBSLookAtCapturePoseModifier@@", RE::VTABLE::BSLookAtCapturePoseModifier);
            checked.entry(".?AVBSMasterParticleSystem@@", RE::VTABLE::BSMasterParticleSystem);
            checked.entry(".?AVBSMultiBoundOBB@@", RE::VTABLE::BSMultiBoundOBB);
            checked.entry(".?AVBSNiAlphaPropertyTestRefController@@", RE::VTABLE::BSNiAlphaPropertyTestRefController);
            checked.entry(".?AVBSNullImplAudioListener@@", RE::VTABLE::BSNullImplAudioListener);
            checked.entry(".?AVBSRandomAlarmModifier@@", RE::VTABLE::BSRandomAlarmModifier);
            checked.entry(".?AVBSRetargetBodyBlend@@", RE::VTABLE::BSRetargetBodyBlend);
            checked.entry(".?AVBSReverseSpineTwistModifier@@", RE::VTABLE::BSReverseSpineTwistModifier);
            checked.entry(".?AVBSRootTwistModifier@@", RE::VTABLE::BSRootTwistModifier);
            checked.entry(".?AVForEachVisitor@BSShaderProperty@@", RE::VTABLE::BSShaderProperty__ForEachVisitor);
            checked.entry(".?AVBSWaterShaderProperty@@", RE::VTABLE::BSWaterShaderProperty);
            checked.entry(".?AVChainExplosion@@", RE::VTABLE::ChainExplosion);
            checked.entry(".?AVClouds@@", RE::VTABLE::Clouds);
            checked.entry(".?AVDialogueMessageData@DialogueMenuUtils@@", RE::VTABLE::DialogueMenuUtils__DialogueMessageData);
            checked.entry(".?AVDynamicAnimationTaggingGenerator@@", RE::VTABLE::DynamicAnimationTaggingGenerator);
            checked.entry(".?AVFXExamineMenu@ExamineMenu@@", RE::VTABLE::ExamineMenu__FXExamineMenu);
            checked.entry(".?AVExtraAnimGraphPreload@@", RE::VTABLE::ExtraAnimGraphPreload);
            checked.entry(".?AVExtraGhost@@", RE::VTABLE::ExtraGhost);
            checked.entry(".?AVHUDPerkVaultBoy@@", RE::VTABLE::HUDPerkVaultBoy);
            checked.entry(".?AVIOManagerThread@@", RE::VTABLE::IOManagerThread);
            checked.entry(".?AVImageSpaceEffectModMenu@@", RE::VTABLE::ImageSpaceEffectModMenu);
            checked.entry(".?AVInventoryUpdateData@@", RE::VTABLE::InventoryUpdateData);
            checked.entry(".?AVLoadedAreaBound@@", RE::VTABLE::LoadedAreaBound);
            checked.entry(".?AVNiFloatInterpolator@@", RE::VTABLE::NiFloatInterpolator);
            checked.entry(".?AVNiSkinInstance@@", RE::VTABLE::NiSkinInstance);
            checked.entry(".?AVNonActorMagicTarget@@", RE::VTABLE::NonActorMagicTarget);
            checked.entry(".?AVPrecipitation@@", RE::VTABLE::Precipitation);
            checked.entry(".?AVStars@@", RE::VTABLE::Stars);
            checked.entry(".?AVTESRegionDataManager@@", RE::VTABLE::TESRegionDataManager);
            checked.entry(".?AVTESRegionDataObjects@@", RE::VTABLE::TESRegionDataObjects);
            checked.entry(".?AVWorkshopMenuGeometry@@", RE::VTABLE::WorkshopMenuGeometry);
            checked.entry(".?AVhkaQuantizedAnimation@@", RE::VTABLE::hkaQuantizedAnimation);
            checked.entry(".?AVhknpConstraintAtomSolver@@", RE::VTABLE::hknpConstraintAtomSolver);
            checked.entry(".?AUhknpDynamicCompoundShapeData@@", RE::VTABLE::hknpDynamicCompoundShapeData);
            checked.entry(".?AVhknpInternalCommandProcessor@@", RE::VTABLE::hknpInternalCommandProcessor);
            checked.entry(".?AVhknpNullShapeTagCodec@@", RE::VTABLE::hknpNullShapeTagCodec);
            checked.entry(".?AVhknpPostCollideTask@@", RE::VTABLE::hknpPostCollideTask);
            checked.entry(".?AVhknpPostSolveTask@@", RE::VTABLE::hknpPostSolveTask);
            checked.entry(".?AUhknpStaticCompoundShapeData@@", RE::VTABLE::hknpStaticCompoundShapeData);
            checked.entry(".?AVhknpVehicleInstance@@", RE::VTABLE::hknpVehicleInstance);
            checked.entry(".?AVhkpFixedConstraintData@@", RE::VTABLE::hkpFixedConstraintData);
            checked.entry(".?AVhkpHingeConstraintData@@", RE::VTABLE::hkpHingeConstraintData);
            checked.entry(".?AVhkpStiffSpringConstraintData@@", RE::VTABLE::hkpStiffSpringConstraintData);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R12", "cls-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r12's part cls declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}
