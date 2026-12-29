// Functions that work on data the probe makes itself: lists, records' numbers, handles, locks; and the player's camera.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSLock.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/CombatFormulas.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/GamePlayFormulas.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Havok/hknpBSWorld.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiObject.h"

#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        constexpr RE::TESFormID PISTOL = 0x4822;

        // ------------------------------------------------------------------------------------------------------------- lists

        /**
         * A node of the probe's own with one reference is taken and has two; one with three references is refused and keeps them.
         */
        void judgeGarbage(Tally& a_tally)
        {
            constexpr std::string_view NAME = "NiObjectGarbage::Add";
            RE::NiPointer<RE::NiRefObject> alone(new RE::NiNode(0));
            const std::uint32_t aloneBefore = alone->refCount;
            const bool taken = RE::NiObjectGarbage::Add(alone);
            a_tally.answer(NAME, taken, true);
            a_tally.check(NAME, alone && alone->refCount == aloneBefore + 1, [&] {
                return std::format("{} references before, {} after", aloneBefore, alone ? alone->refCount : 0);
            });
            RE::NiPointer<RE::NiRefObject> shared(new RE::NiNode(0));
            const std::array others{ shared, shared };
            const std::uint32_t sharedBefore = shared->refCount;
            a_tally.answer(NAME, RE::NiObjectGarbage::Add(shared), false);
            a_tally.check(NAME, others[0] == shared && shared->refCount == sharedBefore, [&] {
                return std::format("{} references before, {} after", sharedBefore, shared->refCount);
            });
        }

        /**
         * The same object twice is one entry with the sum, another object an entry of its own. A new weapon gives its list of ammunition.
         */
        void judgeCalcedObjects(Tally& a_tally)
        {
            constexpr std::string_view NAME = "TESLeveledList::AddCalcedObject";
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            constexpr RE::TESFormID CAPS = 0xF;
            auto* caps = RE::TESForm::GetFormByID<RE::TESObjectMISC>(CAPS);
            if (!pistol || !caps) {
                return;
            }
            RE::BSScrapArray<RE::CALCED_OBJECT> objects;
            RE::ContainerItemExtra extra;
            r38::Blank<RE::INSTANCE_FILTER> filter;
            const RE::TESLeveledList* ammo = pistol->weaponData.npcAddAmmoList;
            const auto add = [&](RE::TESBoundObject* a_object, const std::int32_t a_count, const RE::TESLeveledList* a_wanted) {
                const auto* result = RE::TESLeveledList::AddCalcedObject(objects, a_object, a_count, &extra, &*filter, nullptr);
                a_tally.check(NAME, result == a_wanted, [&] {
                    return std::format("gives {}, not {}", static_cast<const void*>(result), static_cast<const void*>(a_wanted));
                });
            };
            const auto holds = [&](const std::size_t a_size, const std::size_t a_index, const RE::TESBoundObject* a_object, const std::int32_t a_count) {
                const bool held =
                    objects.size() == a_size && objects[static_cast<std::uint32_t>(a_index)].object == a_object && objects[static_cast<std::uint32_t>(a_index)].count == a_count;
                a_tally.check(NAME, held, [&] {
                    return std::format("{} entries, entry {} has {}", objects.size(), a_index, objects.size() > a_index ? objects[static_cast<std::uint32_t>(a_index)].count : -1);
                });
            };
            add(pistol, 3, ammo);
            holds(1, 0, pistol, 3);
            add(pistol, 2, nullptr);
            holds(1, 0, pistol, 5);
            add(caps, 7, nullptr);
            holds(2, 1, caps, 7);
        }

        /**
         * A list of the probe's own with two extras has none after it, and takes new ones. The binding is private, so it is called by its ID.
         */
        void judgeExtraList(Tally& a_tally)
        {
            constexpr std::string_view NAME = "BaseExtraList::RemoveAll";
            static const REL::Relocation<void (*)(RE::BaseExtraList*, bool)> removeAll{ REL::RelocationID(787543, 2190077) };
            auto* list = new RE::ExtraDataList();
            const auto add = [&] {
                list->AddExtra(r38::makeExtra<RE::ExtraDismemberedLimbs>());
                list->AddExtra(r38::makeExtra<RE::ExtraTeleportName>());
            };
            const auto has = [&] {
                return list->HasType(RE::EXTRA_DATA_TYPE::kDismemberedLimbs) || list->HasType(RE::ExtraTeleportName::TYPE);
            };
            for (int i = 0; i < 2; ++i) {
                add();
                const bool hadBefore = has();
                {
                    const RE::BSAutoWriteLock lock{ list->extraRWLock };
                    removeAll(&list->extraData, true);
                }
                a_tally.check(NAME, hadBefore && !has(), [&] {
                    return std::format("round {}: {} before, {} after", i, hadBefore ? "extras" : "nothing", has() ? "extras" : "nothing");
                });
            }
            r38::destroyList(list);
        }

        /**
         * The limb's bit is set among those the 3D shows and in no other place; no limb sets nothing. The reference is zeroed memory with an
         * extra list, which is all the function reads.
         */
        void judgeLimbs(Tally& a_tally)
        {
            constexpr std::string_view NAME = "TESObjectREFR::SetDismembermentAppliedTo3D";
            using LIMB_ENUM = RE::BGSBodyPartDefs::LIMB_ENUM;
            auto* list = new RE::ExtraDataList();
            auto* limbs = r38::makeExtra<RE::ExtraDismemberedLimbs>();
            list->AddExtra(limbs);
            r38::Blank<RE::TESObjectREFR> reference;
            at<RE::ExtraDataList*>(&*reference, offsetof(RE::TESObjectREFR, extraList)) = list;
            std::uint16_t wanted = 0;
            for (const std::int32_t limb : { 3, -1, 9 }) {
                wanted = static_cast<std::uint16_t>(limb < 0 ? wanted : wanted | (1U << limb));
                reference->SetDismembermentAppliedTo3D(static_cast<LIMB_ENUM>(limb));
                a_tally.check(NAME, limbs->appliedTo3D == wanted && limbs->limbs == 0, [&] {
                    return std::format("limb {}: {:X}, not {:X}, and {:X} among the lost ones", limb, limbs->appliedTo3D, wanted, limbs->limbs);
                });
            }
            at<RE::ExtraDataList*>(&*reference, offsetof(RE::TESObjectREFR, extraList)) = nullptr;
            r38::destroyList(list);
        }

        /**
         * Four queued attacks of the probe's own on two targets are two targets; without attacks there are none.
         */
        void judgeQueuedTargets(Tally& a_tally)
        {
            constexpr std::string_view NAME = "VATS::GetQueuedTargetCountUnique";
            auto* vats = RE::VATS::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!vats || !vats->commands.empty()) {
                return;
            }
            a_tally.check(NAME, vats->GetQueuedTargetCountUnique() == 0, [&] {
                return std::format("{} with no attack", vats->GetQueuedTargetCountUnique());
            });
            // references of the probe's own keep the list from freeing them
            static std::array<r38::Blank<RE::VATSCommand>, 4> commands;
            const auto target = player->GetHandle();
            const std::array targets{ target, RE::ObjectRefHandle(), target, RE::ObjectRefHandle() };
            for (std::size_t i = 0; i < commands.size(); ++i) {
                at<std::uint32_t>(&*commands[i], 0) = 1000;
                commands[i]->target = targets[i];
                vats->commands.push_back(RE::BSTSmartPointer<RE::VATSCommand>(&*commands[i]));
            }
            const auto several = vats->GetQueuedTargetCountUnique();
            vats->commands.clear();
            a_tally.check(NAME, several == 2, [&] {
                return std::format("{} for four attacks on two targets", several);
            });
        }

        // ----------------------------------------------------------------------------------------------------- a weapon's numbers

        /**
         * In VATS the points follow the weapon's own cost: twice the cost is twice the points. Out of it they are the cost times a setting, and
         * nothing is asked of a player in god mode.
         */
        void judgeActionPoints(Tally& a_tally, RE::TESObjectWEAP& a_weapon)
        {
            constexpr std::string_view NAME = "GetWeaponAttackActionPoints";
            const auto pointsAt = [&](const float a_cost, const bool a_vats = true) {
                const Swapped<float> cost(a_weapon.weaponData.attackActionPointCost, a_cost);
                return RE::GetWeaponAttackActionPoints(RE::BGSObjectInstanceT<RE::TESObjectWEAP>(&a_weapon, nullptr), a_vats, false);
            };
            if (RE::PlayerCharacter::GetSingleton()->IsGodMode()) {
                a_tally.check(NAME, isNear(pointsAt(20.0F), 0.0F), [] {
                    return std::string("an attack costs points in god mode");
                });
                return;
            }
            const float once = pointsAt(20.0F);
            const float twice = pointsAt(40.0F);
            a_tally.check(NAME, once > 0.0F && isNear(twice, once * 2.0F, 0.1F), [&] {
                return std::format("{} for a cost of 20, {} for 40", once, twice);
            });
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting("fActionPointsRunAndGunMult") : nullptr;
            const float running = pointsAt(20.0F, false);
            a_tally.check(NAME, setting && isNear(running, 20.0F * setting->GetFloat(), 0.1F), [&] {
                return std::format("{} out of VATS for a cost of 20, the setting is {}", running, setting ? setting->GetFloat() : -1.0F);
            });
        }

        /**
         * Without anybody to change it, the stagger is the weapon's own size, no more than 4; what isn't a weapon has none.
         */
        void judgeStagger(Tally& a_tally, RE::TESObjectWEAP& a_weapon)
        {
            constexpr std::string_view NAME = "CombatFormulas::CalcAttackStagger";
            auto& own = at<std::int32_t>(&a_weapon.weaponData.staggerValue, 0);
            for (const std::int32_t size : { 0, 1, 3, 4, 7 }) {
                const Swapped<std::int32_t> swapped(own, size);
                const auto stagger = RE::CombatFormulas::CalcAttackStagger(nullptr, nullptr, RE::BGSObjectInstance(&a_weapon, nullptr));
                a_tally.check(NAME, stagger == static_cast<std::uint32_t>(size > 4 ? 4 : size), [&] {
                    return std::format("{} for a weapon of size {}", stagger, size);
                });
            }
        }

        // ------------------------------------------------------------------------------------------------------- places and locks

        /**
         * A location gets a new place and forgets its triangle, but not the navmesh it knows.
         */
        void judgePathingLocation(Tally& a_tally)
        {
            r38::Blank<RE::BSPathingLocation> location;
            constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;
            location->triangle = 7;
            const auto* known = reinterpret_cast<const RE::BSNavmeshInfo*>(&location);
            location->navMesh = known;
            const RE::NiPoint3 place{ 12.0F, -34.0F, 56.0F };
            const RE::BSTSmartPointer<RE::BSPathingCell> none;
            location->SetupData(place, none);
            a_tally.check("BSPathingLocation::SetupData",
                isNear(location->location, place) && location->triangle == NO_TRIANGLE && location->navMesh == known && !location->cell,
                [&] {
                    return std::format("{}, triangle {:X}, navmesh {}", text(location->location), location->triangle, static_cast<const void*>(location->navMesh));
                });
        }

        /**
         * The world's lock counts one reader more after the mark and as many as before after its end.
         */
        void judgeWorldLock(Tally& a_tally)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            auto* physics = world ? world->worldNP.get() : nullptr;
            if (!physics) {
                return;
            }
            constexpr std::size_t COUNT_AT = 4;
            const auto readers = [&] {
                return static_cast<std::uint32_t>(at<volatile std::uint32_t>(&physics->worldLock, COUNT_AT));
            };
            physics->MarkForRead();
            const auto during = readers();
            physics->UnmarkForRead();
            const auto after = readers();
            a_tally.check("hknpBSWorld::UnmarkForRead", during >= 1 && after == during - 1, [&] {
                return std::format("{} readers while it is marked, {} after", during, after);
            });
        }

        /**
         * The box lies around the player; the companion app's has the same middle and a size of its own.
         */
        void judgeMapArea(Tally& a_tally)
        {
            constexpr std::string_view NAME = "nsPipboy_LocalMap::GetLoadedAreaExtents";
            const auto* player = RE::PlayerCharacter::GetSingleton();
            // the map of a world may be turned, and the box with it
            if (!player->GetInterior()) {
                return;
            }
            const auto& place = player->data.location;
            for (const bool companion : { false, true }) {
                RE::NiPoint3 low;
                RE::NiPoint3 high;
                RE::nsPipboy_LocalMap::GetLoadedAreaExtents(low, high, companion);
                const float width = high.x - low.x;
                a_tally.check(NAME,
                    width > 100.0F && isNear(high.y - low.y, width, 1.0F) && isNear((high.x + low.x) / 2.0F, place.x, 1.0F) && isNear((high.y + low.y) / 2.0F, place.y, 1.0F),
                    [&] {
                        return std::format("{} to {}, the player at {}", text(low), text(high), text(place));
                    });
            }
        }

        /**
         * An exterior cell of the main plugin by its editor ID is in the Commonwealth, and two of them have different places in its grid; a
         * name nobody has is in no world.
         */
        void judgeCellByName(Tally& a_tally)
        {
            constexpr std::string_view NAME = "TESDataHandler::GetExtCellDataFromFileByEditorID";
            constexpr RE::TESFormID COMMONWEALTH = 0x3C;
            constexpr std::int32_t MOST = 64;

            struct Found
            {
                const RE::TESWorldSpace* world;
                std::int32_t x = 0;
                std::int32_t y = 0;
            };

            const auto find = [](const char* a_name) {
                Found found{};
                found.world = RE::TESDataHandler::GetSingleton()->GetExtCellDataFromFileByEditorID(a_name, found.x, found.y);
                return found;
            };
            a_tally.answer(NAME, find("REBenchNoSuchCellExt").world != nullptr, false);
            const auto sanctuary = find("SanctuaryExt");
            const auto diamond = find("DiamondCityExt");
            for (const auto& one : { sanctuary, diamond }) {
                if (one.world) {
                    a_tally.answer(NAME, true, one.world->GetFormID() == COMMONWEALTH && std::abs(one.x) <= MOST && std::abs(one.y) <= MOST);
                }
            }
            // Sanctuary lies in the map's north-west, Diamond City to its south-east
            if (sanctuary.world && diamond.world) {
                a_tally.check(NAME, sanctuary.x < diamond.x && sanctuary.y > diamond.y, [&] {
                    return std::format("Sanctuary at ({}, {}), Diamond City at ({}, {})", sanctuary.x, sanctuary.y, diamond.x, diamond.y);
                });
            }
        }

        /**
         * The gradient's bit is set, and nothing is recolored for a background without a color type of its own.
         */
        void judgeGradient(Tally& a_tally)
        {
            constexpr std::size_t FLAGS_AT = 0x8C;
            constexpr std::uint32_t GRADIENT = 4;
            constexpr std::uint32_t OTHER = 0x10;
            constexpr std::uint32_t NO_COLOR = 4;
            r38::Blank<RE::BSGFxShaderFXTarget> target;
            at<std::uint32_t>(&target->backgroundColorType, 0) = NO_COLOR;
            auto& flags = at<std::uint32_t>(&*target, FLAGS_AT);
            flags = OTHER;
            target->EnableVerticalGradient();
            a_tally.check("BSGFxShaderFXTarget::EnableVerticalGradient", flags == (OTHER | GRADIENT), [&] {
                return std::format("the flags are {:X}", flags);
            });
        }

        // ------------------------------------------------------------------------------------------------------------ the camera

        /**
         * A heading nobody has becomes the one of the actor the camera follows, plus what the first and third person states add of their own.
         * The third person's may leave the actor's out; other states set nothing.
         */
        void judgeCameraHeading(Tally& a_tally)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto target = camera->cameraTarget.get();
            const auto* state = camera->currentState.get();
            if (!target || !state) {
                return;
            }
            constexpr std::size_t FIRST_AT = 0x60;
            constexpr std::size_t THIRD_AT = 0xC0;
            const bool isFirst = state == camera->cameraStates[RE::CameraStates::kFirstPerson].get();
            const bool isThird = std::to_underlying(*state->id) >= RE::CameraStates::k3rdPerson;
            const bool isVRs = REL::Module::IsVR() && state == camera->cameraStates[RE::CameraStates::k3rdPerson - 1].get();
            if (!isFirst && !isThird && !isVRs) {
                return;
            }
            const float own = isFirst ? at<float>(state, FIRST_AT) : isThird ? at<float>(state, THIRD_AT) : 0.0F;
            constexpr float ODD = 123.0F;
            const float before = camera->heading;
            camera->heading = ODD;
            camera->UpdateCameraHeading();
            const float after = camera->heading;
            camera->heading = before;
            constexpr float TURN = 6.2831853F;
            const float apart = std::remainder(after - target->GetHeading() - own, TURN);
            const bool isOwn = isThird && (isNear(after, own) || isNear(after, 0.0F));
            a_tally.check("PlayerCamera::UpdateCameraHeading", !isNear(after, ODD, 1.0F) && (isOwn || isNear(apart, 0.0F, 0.02F)), [&] {
                return std::format("{} after it, the target heads {} and the state adds {}", after, target->GetHeading(), own);
            });
        }

#ifndef ENABLE_FALLOUT_VR
        /**
         * Third person, then first person, by the state the camera is in. On VR both leave the headset's own state alone.
         */
        void judgeCameraStates(Tally& a_tally)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto& first = camera->cameraStates[RE::CameraStates::kFirstPerson];
            const auto& third = camera->cameraStates[RE::CameraStates::k3rdPerson];
            if (RE::PlayerCharacter::GetSingleton()->IsOnMount() || (camera->currentState != first && camera->currentState != third)) {
                return;
            }
            const bool startsInFirst = camera->currentState == first;
            const auto force = [&](const bool a_first) {
                a_first ? camera->Force1stPerson() : camera->Force3rdPerson();
                a_tally.check(a_first ? "PlayerCamera::Force1stPerson" : "PlayerCamera::Force3rdPerson", camera->currentState == (a_first ? first : third), [&] {
                    return std::format("the state is {}", className(camera->currentState.get()));
                });
            };
            force(!startsInFirst);
            force(startsInFirst);
        }
#endif

        Step judgeData(Context& a_ctx)
        {
            Tally tally;
            judgeGarbage(tally);
            judgeCalcedObjects(tally);
            judgeExtraList(tally);
            judgeLimbs(tally);
            judgeQueuedTargets(tally);
            if (auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                judgeActionPoints(tally, *weapon);
                judgeStagger(tally, *weapon);
            }
            judgePathingLocation(tally);
            judgeWorldLock(tally);
            judgeMapArea(tally);
            judgeCellByName(tally);
            judgeGradient(tally);
            return tally.result(a_ctx);
        }

        Step judgeCamera(Context& a_ctx)
        {
            Tally tally;
            judgeCameraHeading(tally);
#ifndef ENABLE_FALLOUT_VR
            judgeCameraStates(tally);
#endif
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R40", "data-calls", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "lists, extras, a weapon's numbers, a lock and places the probe makes itself, before and after a call",
            },
            judgeData);

        REBENCH_PROBE("R40", "data-camera", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the camera's heading against its target's, and on flat its two states",
            },
            judgeCamera);
    }
}
