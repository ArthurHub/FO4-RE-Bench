// What menus ask before they show or allow something: menus of the bench's own that were never opened, whose movie is an object with the
// bench's functions, and a settler and workbenches of the bench's own.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSEntryPoint.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/PipboyInventoryUtils.h"
#include "RE/Bethesda/PowerArmor.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/VATSMenuPrivate.h"

#include "core/probes/DCommon.h"
#include "core/probes/R38_people.h"
#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        namespace GFx = RE::Scaleform::GFx;

        /**
         * A function for a movie that keeps what it was called with last. It lives as long as the game: a movie holds on to it.
         */
        class Kept final : public GFx::FunctionHandler
        {
        public:
            struct Argument
            {
                std::string text;
                double number = -1.0;
                bool isFlag = false;
                bool flag = false;
            };

            void Call(const Params& a_params) override
            {
                ++calls;
                arguments.clear();
                for (std::uint32_t i = 0; i < a_params.argCount; ++i) {
                    const auto& value = a_params.args[i];
                    Argument one;
                    if (value.IsString()) {
                        one.text = value.GetString();
                    } else if (value.IsBoolean()) {
                        one.isFlag = true;
                        one.flag = value.GetBoolean();
                    } else if (value.IsUInt()) {
                        one.number = value.GetUInt();
                    } else if (value.IsInt()) {
                        one.number = value.GetInt();
                    } else if (value.IsNumber()) {
                        one.number = value.GetNumber();
                    }
                    arguments.push_back(std::move(one));
                }
            }

            std::uint32_t calls = 0;
            std::vector<Argument> arguments;
        };

        /**
         * An object in the movie of an open menu with one function, which a menu of the bench's own takes for its movie. Null when the
         * movie doesn't call it.
         */
        Kept* makeMovieObject(GFx::Value& a_object, const char* a_function)
        {
            static Kept kept;
            auto* movie = d_common::anyMovie();
            if (!movie) {
                return nullptr;
            }
            GFx::Value function;
            movie->CreateObject(&a_object);
            movie->CreateFunction(&function, &kept);
            if (!a_object.IsObject() || !a_object.SetMember(a_function, function)) {
                return nullptr;
            }
            kept.calls = 0;
            a_object.Invoke(a_function);
            const bool isCalled = kept.calls == 1;
            kept.calls = 0;
            return isCalled ? &kept : nullptr;
        }

        void drop(RE::TESObjectREFR& a_holder, RE::TESBoundObject& a_object, const std::int32_t a_count)
        {
            RE::TESObjectREFR::RemoveItemData data{ &a_object, a_count };
            a_holder.RemoveItem(data);
        }

        /**
         * The name of the lock's level, and the count of the player's bobby pins before and after he gets two more.
         */
        void judgeLock(Checks& a_tally)
        {
            constexpr auto BINDING = "LockpickingMenu::SendLockInfoToMenu";
            constexpr RE::TESFormID BOBBY_PIN = 0xA;
            constexpr std::array LEVELS{ "sLockLevelNameEasy", "sLockLevelNameAverage", "sLockLevelNameHard", "sLockLevelNameVeryHard" };
            // the level of the lock that is picked, 9 for none
            static const REL::Relocation<std::int32_t*> level{ REL::RelocationID(1495416, 2665059) };
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            GFx::Value object;
            auto* kept = makeMovieObject(object, "SetLockInfo");
            if (!kept || !pin) {
                return a_tally.leave({ BINDING }, "no movie calls the bench's function");
            }
            Blank<RE::LockpickingMenu> menu;
            menu->menuObj = object;
            const auto had = player->GetInventoryObjectCount(pin);
            for (std::size_t i = 0; i < LEVELS.size(); ++i) {
                const Swapped<std::int32_t> now(*level, static_cast<std::int32_t>(i));
                kept->calls = 0;
                menu->SendLockInfoToMenu();
                const bool isWhole = kept->calls == 1 && kept->arguments.size() == 2;
                a_tally.check(BINDING, isWhole, "it doesn't call the menu's function with two values");
                if (!isWhole) {
                    break;
                }
                const auto& arguments = kept->arguments;
                const auto* name = RE::GameSettingCollection::GetSingleton()->GetSetting(LEVELS[i]);
                a_tally.check(BINDING, name && !arguments[0].text.empty() && arguments[0].text == name->GetString(), [&] {
                    return std::format("level {} is shown as {}", i, arguments[0].text);
                });
                a_tally.check(BINDING, isNear(static_cast<float>(arguments[1].number), static_cast<float>(had), 0.1F), [&] {
                    return std::format("it shows {} pins of {}", arguments[1].number, had);
                });
            }
            player->AddObjectToContainer(pin, nullptr, 2, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            {
                // without a lock the level is 9, which has no name: the function reads its address and crashes
                const Swapped<std::int32_t> easy(*level, 0);
                menu->SendLockInfoToMenu();
            }
            a_tally.check(BINDING,
                kept->arguments.size() == 2 && isNear(static_cast<float>(kept->arguments[1].number), static_cast<float>(had) + 2.0F, 0.1F),
                "two pins more don't show");
            drop(*player, *pin, 2);
            menu->menuObj = GFx::Value();
        }

        /**
         * Whether the pause menu's function still leaves out saving in survival: a mod that allows it there takes out the jump behind the
         * comparison with the difficulty.
         */
        bool isSurvivalAsked()
        {
            constexpr std::size_t LENGTH = 0x80;
            constexpr std::array<std::uint8_t, 4> COMPARED{ 0x83, 0xF8, 0x06, 0x74 };
            static const REL::Relocation<const std::uint8_t*> code{ REL::VariantID(425422, 2223965, 0xB8ACC0) };
            const auto* begin = code.get();
            return std::search(begin, begin + LENGTH, COMPARED.begin(), COMPARED.end()) != begin + LENGTH;
        }

        /**
         * What the pause menu greys out, while saves, loads and the difficulty are switched one after the other.
         */
        void judgePause(Context& a_ctx, Checks& a_tally)
        {
            constexpr auto BINDING = "PauseMenu::CheckIfSaveLoadPossible";
            constexpr std::uint32_t SURVIVAL = 6;
            static const REL::Relocation<std::uint32_t*> difficulty{ REL::RelocationID(1072874, 1072874) };
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* saves = RE::BGSSaveLoadManager::GetSingleton();
            GFx::Value object;
            auto* kept = makeMovieObject(object, "afterSaveLoadCheck");
            if (!kept) {
                return a_tally.leave({ BINDING }, "no movie calls the bench's function");
            }
            a_ctx.note("saving in survival", isSurvivalAsked() ? "asked for" : "left out: a mod has taken it out of the function");
            Blank<RE::PauseMenu> menu;
            menu->menuObj = object;
            std::array<bool, 2> isGrey{};
            std::array<bool, 2> isFree{};
            std::string wrong;
            const auto ask = [&](const char* a_when) {
                const std::array wanted{ !saves->IsSavingAllowed() || static_cast<std::uint32_t>(player->GetDifficultyLevel()) == SURVIVAL,
                    !saves->IsLoadingAllowed() || !RE::BGSSaveLoadManager::HasSaveGames() };
                kept->calls = 0;
                menu->CheckIfSaveLoadPossible();
                const auto& given = kept->arguments;
                const bool isWhole = kept->calls == 1 && given.size() == 2 && given[0].isFlag && given[1].isFlag;
                if (!isWhole) {
                    wrong += std::format("{}: it doesn't call the menu's function with two flags; ", a_when);
                    return;
                }
                for (std::size_t i = 0; i < wanted.size(); ++i) {
                    (wanted[i] ? isGrey : isFree)[i] = true;
                    if (given[i].flag != wanted[i]) {
                        wrong += std::format("{}: {} is {}; ", a_when, i == 0 ? "saving" : "loading", given[i].flag ? "grey" : "free");
                    }
                }
            };
            ask("as it is");
            {
                const Swapped<bool> none(saves->savingAllowed, false);
                ask("without saves");
            }
            {
                const Swapped<std::uint32_t> busy(saves->saveOperationDelayCounter, 1);
                ask("with a save under way");
            }
            if (isSurvivalAsked()) {
                const Swapped<std::uint32_t> hard(*difficulty, SURVIVAL);
                ask("in survival");
            }
            menu->menuObj = GFx::Value();
            // each flag has to be seen both ways, or it tells nothing
            if (wrong.empty() && (std::ranges::contains(isGrey, false) || std::ranges::contains(isFree, false))) {
                return a_tally.leave({ BINDING }, !isFree[0] ? "the game allows no saves here" : !isFree[1] ? "there is no save to load" : "a flag never changes");
            }
            a_tally.check(BINDING, wrong.empty(), [&] {
                return wrong;
            });
        }

        /**
         * An item's stack of the bench's own, with the slots it is worn in.
         */
        class OwnStack
        {
        public:
            explicit OwnStack(RE::TESBoundObject& a_object)
                : _list(new RE::ExtraDataList())
            {
                constexpr std::size_t EXTRA_AT = 0x18;
                _item->object = &a_object;
                _stack->count = 1;
                at<RE::ExtraDataList*>(&*_stack, EXTRA_AT) = _list;
            }

            OwnStack(const OwnStack&) = delete;
            OwnStack& operator=(const OwnStack&) = delete;

            ~OwnStack()
            {
                r38::destroyList(_list);
            }

            std::uint32_t state(const std::uint16_t a_flags)
            {
                constexpr std::size_t FLAGS_AT = 0x24;
                at<std::uint16_t>(&*_stack, FLAGS_AT) = a_flags;
                return RE::PipboyInventoryUtils::GetEquipState(&*_item, &*_stack);
            }

            RE::BGSInventoryItem& item()
            {
                return *_item;
            }

        private:
            Blank<RE::BGSInventoryItem> _item;
            Blank<RE::BGSInventoryItem::Stack> _stack;
            RE::ExtraDataList* _list;
        };

        /**
         * How the Pip-Boy marks a stack: weapons for one hand and for both, an armor and an aid item, in each of the slots.
         */
        void judgeEquipState(Checks& a_tally)
        {
            constexpr auto BINDING = "PipboyInventoryUtils::GetEquipState";
            const auto needsAll = [](const RE::TESObjectWEAP& a_weapon) {
                return a_weapon.equipSlot && (a_weapon.equipSlot->flags & 1) != 0 && a_weapon.equipSlot->parentSlots.size() > 1;
            };
            auto* twoHands = findForm<RE::TESObjectWEAP>(needsAll);
            auto* oneHand = findForm<RE::TESObjectWEAP>([&](const RE::TESObjectWEAP& a_weapon) {
                return a_weapon.equipSlot && !needsAll(a_weapon);
            });
            auto* armor = findForm<RE::TESObjectARMO>([](const RE::TESObjectARMO&) {
                return true;
            });
            auto* aid = findForm<RE::AlchemyItem>([](const RE::AlchemyItem&) {
                return true;
            });
            if (!twoHands || !oneHand || !armor || !aid) {
                return a_tally.leave({ BINDING }, "no item of each kind");
            }

            struct Case
            {
                RE::TESBoundObject* object;
                std::uint16_t flags;
                std::uint32_t state;
                const char* what;
            };

            const std::array cases{
                Case{ oneHand, 0, 0, "a weapon that isn't worn" },
                Case{ oneHand, 0x38, 0, "a weapon with other flags" },
                Case{ oneHand, 1, 3, "a weapon in the first slot" },
                Case{ oneHand, 2, 2, "a weapon in the second slot" },
                Case{ oneHand, 3, 4, "a weapon in two slots" },
                Case{ twoHands, 1, 4, "a weapon for both hands" },
                Case{ armor, 0, 0, "an armor that isn't worn" },
                Case{ armor, 1, 1, "a worn armor" },
                Case{ armor, 0x11, 5, "an armor to be worn again" },
                Case{ aid, 0, 0, "an aid item" },
                Case{ aid, 4, 1, "an aid item in the third slot" },
            };
            for (const auto& one : cases) {
                OwnStack stack(*one.object);
                const auto state = stack.state(one.flags);
                a_tally.check(BINDING, state == one.state, [&] {
                    return std::format("{} is {}, not {}", one.what, state, one.state);
                });
            }
            OwnStack stack(*armor);
            a_tally.check(BINDING, RE::PipboyInventoryUtils::GetEquipState(&stack.item(), nullptr) == 0, "no stack counts as worn");
        }

        /**
         * A perk that lets the player plant a live explosive, null for none.
         */
        RE::BGSPerk* findPlantingPerk()
        {
            return findForm<RE::BGSPerk>([](const RE::BGSPerk& a_perk) {
                return std::ranges::any_of(a_perk.perkEntries, [](RE::BGSPerkEntry* a_entry) {
                    return d_common::className(a_entry) == "BGSEntryPointPerkEntry" &&
                           static_cast<RE::BGSEntryPointPerkEntry*>(a_entry)->entryPoint == RE::BGSEntryPoint::ENTRY_POINT::kSetCanExplodePants;
                });
            });
        }

        bool mayPlant()
        {
            return RE::PlayerCharacter::GetSingleton()->HasPerkEntries(static_cast<std::uint8_t>(RE::BGSEntryPoint::ENTRY_POINT::kSetCanExplodePants));
        }

        /**
         * A grenade in the pocket of the settler goes off, a gun doesn't, nor anything a menu for something else gives him.
         */
        void judgePlanting(Checks& a_tally, RE::Actor& a_settler)
        {
            constexpr auto BINDING = "ContainerMenu::ShouldPlantExplosiveWeapon";
            const auto isOfType = [](const RE::WEAPON_TYPE a_type) {
                return [a_type](const RE::TESObjectWEAP& a_weapon) {
                    const auto* projectile = a_weapon.weaponData.type == a_type ? a_weapon.GetProjectile(a_weapon.weaponData.ammo, nullptr) : nullptr;
                    return projectile && (projectile->data.explosionType != nullptr) == (a_type == RE::WEAPON_TYPE::kGrenade);
                };
            };
            auto* grenade = findForm<RE::TESObjectWEAP>(isOfType(RE::WEAPON_TYPE::kGrenade));
            auto* gun = findForm<RE::TESObjectWEAP>(isOfType(RE::WEAPON_TYPE::kGun));
            if (!grenade || !gun || !mayPlant() || a_settler.IsInvulnerable()) {
                return a_tally.leave({ BINDING }, "no perk, grenade or victim for it");
            }
            // what the perk itself says about this victim: its conditions may refuse him
            float allowed = 0.0F;
            RE::BGSObjectInstance victim{ &a_settler, nullptr };
            RE::BGSEntryPoint::HandleEntryPoint(RE::BGSEntryPoint::ENTRY_POINT::kSetCanExplodePants,
                static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()),
                &victim,
                &allowed);
            if (allowed < 0.5F) {
                return a_tally.leave({ BINDING }, "the perk doesn't let him plant anything on the settler");
            }
            Blank<RE::ContainerMenu> menu;
            menu->containerRef = a_settler.GetHandle();
            const auto ask = [&](RE::TESObjectWEAP& a_weapon, const RE::ContainerMenuMode a_mode, const bool a_isDone) {
                OwnStack stack(a_weapon);
                menu->menuMode = a_mode;
                menu->plantedExplosiveWeapon = a_isDone;
                return menu->ShouldPlantExplosiveWeapon(stack.item());
            };
            a_tally.answer(BINDING, ask(*grenade, RE::ContainerMenuMode::kPickpocket, false), true);
            a_tally.answer(BINDING, ask(*gun, RE::ContainerMenuMode::kPickpocket, false), false);
            a_tally.answer(BINDING, ask(*grenade, RE::ContainerMenuMode::kTeammate, false), false);
            a_tally.answer(BINDING, ask(*grenade, RE::ContainerMenuMode::kPickpocket, true), false);
            menu->containerRef = {};
            a_tally.answer(BINDING, ask(*grenade, RE::ContainerMenuMode::kPickpocket, false), false);
        }

        /**
         * One entry of the engine's list of what V.A.T.S. may aim at.
         */
        struct Target
        {
            RE::ObjectRefHandle reference; // 00
            std::uint64_t query; // 08
            void* effect; // 10
            float distance; // 18
            bool unk1C; // 1C
        };

        static_assert(sizeof(Target) == 0x20);

        /**
         * Whether an actor is among those whose AI is worked out in full, the ones V.A.T.S. goes over.
         */
        bool isNearby(RE::Actor& a_actor)
        {
            return std::ranges::contains(RE::ProcessLists::GetSingleton()->highActorHandles, a_actor.GetActorHandle());
        }

        bool isTarget(RE::Actor& a_actor)
        {
            return RE::VATSMenuPrivate::IsValidVATSTarget(a_actor.GetActorHandle(), false);
        }

        /**
         * The settler is in the list once with his distance from the camera, and gone from it when he is past its reach.
         */
        void judgeTargets(Checks& a_tally, RE::Actor& a_settler)
        {
            constexpr auto BINDING = "VATSMenuPrivate::CollectPotentialTargets";
            constexpr float REACH = 5000.0F;
            constexpr std::uint64_t ACCUMULATED = 1ULL << 42;
            static const REL::Relocation<RE::BSTArray<Target>*> targets{ REL::VariantID(1168598, 2697132, 0x5ACAD78, 4804507) };
            RE::NiPoint3 camera;
            if (!isNearby(a_settler)) {
                return a_tally.leave({ BINDING }, "the settler's AI isn't worked out in full");
            }
            if (!isTarget(a_settler)) {
                return a_tally.leave({ BINDING }, "V.A.T.S. doesn't take the settler for a target");
            }
            if (!RE::PlayerCamera::GetSingleton()->GetCameraPosition(camera, true)) {
                return a_tally.leave({ BINDING }, "the camera has no place");
            }
            const auto collect = [&](const bool a_onlyDrawn) {
                std::vector<float> distances;
                RE::VATSMenuPrivate::CollectPotentialTargets(a_onlyDrawn);
                for (const auto& target : *targets) {
                    a_tally.check(BINDING, target.distance <= REACH, "something past its reach is listed");
                    if (target.reference == a_settler.GetHandle()) {
                        distances.push_back(target.distance);
                    }
                }
                return distances;
            };
            const auto distance = [&] {
                const auto& feet = a_settler.data.location;
                return std::hypot(feet.x - camera.x, feet.y - camera.y, feet.z - camera.z);
            };
            const auto isListed = [&](const std::vector<float>& a_distances) {
                return a_distances.size() == 1 && isNear(a_distances[0], distance(), 0.5F);
            };
            auto& height = a_settler.data.location.z;
            a_tally.answer(BINDING, isListed(collect(false)), true);
            {
                const Swapped<float> higher(height, height + 1000.0F);
                a_tally.answer(BINDING, isListed(collect(false)), true);
            }
            {
                const Swapped<float> away(height, height + REACH + 1000.0F);
                a_tally.answer(BINDING, !collect(false).empty(), false);
            }
            const auto* body = a_settler.Get3D();
            const bool isDrawn = body && (body->GetFlags() & ACCUMULATED) != 0;
            a_tally.answer(BINDING, !collect(true).empty(), isDrawn);
        }

        /**
         * Whether a frame of power armor stands in the player's cell.
         */
        bool hasFrame()
        {
            auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* keyword = RE::PowerArmor::GetFurnitureKeyword();
            if (!cell || !keyword) {
                return true;
            }
            const RE::BSAutoLock lock{ cell->spinLock };
            return std::ranges::any_of(cell->references, [&](const RE::NiPointer<RE::TESObjectREFR>& a_reference) {
                const auto* base = a_reference ? a_reference->GetObjectReference() : nullptr;
                const auto* furniture = base ? base->As<RE::TESFurniture>() : nullptr;
                return furniture && furniture->HasKeyword(keyword, nullptr);
            });
        }

        RE::TESFurniture* findBench(const RE::WorkbenchData::Type a_type)
        {
            auto* frame = RE::PowerArmor::GetFurnitureKeyword();
            return findForm<RE::TESFurniture>([&](const RE::TESFurniture& a_furniture) {
                return a_furniture.wbData.type == a_type && !a_furniture.HasKeyword(frame, nullptr) && *a_furniture.GetModel() != '\0';
            });
        }

        /**
         * A stove needs nothing, a chair is no workbench, a weapons workbench wants a gun, and a power armor station a frame beside it.
         */
        void judgeBenches(Context& a_ctx, Checks& a_tally, Things& a_things)
        {
            using Type = RE::WorkbenchData::Type;
            constexpr auto BINDING = "UIUtils::HasRequiredInventoryForCraftingMenu";
            constexpr RE::TESFormID PISTOL = 0x4822;
            constexpr float APART = 200.0F;
            const auto place = [&](RE::TESBoundObject* a_base, const float a_side) {
                const auto handle = a_things.place(a_ctx, a_base, ahead(500.0F, a_side));
                return handle ? handle.get() : Reference();
            };
            const auto ask = [](const Reference& a_bench) {
                return RE::UIUtils::HasRequiredInventoryForCraftingMenu(a_bench.get());
            };
            a_tally.answer(BINDING, ask({}), false);
            const auto chair = place(findBench(Type::kNone), -2.0F * APART);
            const auto stove = place(findBench(Type::kAlchemy), -APART);
            const auto weapons = place(findBench(Type::kWeapons), 0.0F);
            if (chair) {
                a_tally.answer(BINDING, ask(chair), false);
            }
            if (stove) {
                a_tally.answer(BINDING, ask(stove), true);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL); pistol && weapons) {
                r38::give(*player, *pistol);
                a_tally.answer(BINDING, ask(weapons), true);
                drop(*player, *pistol, 1);
            }
            const auto station = place(findBench(Type::kPowerArmor), APART);
            auto* frame = findForm<RE::TESFurniture>([](const RE::TESFurniture& a_furniture) {
                return a_furniture.HasKeyword(RE::PowerArmor::GetFurnitureKeyword(), nullptr) && *a_furniture.GetModel() != '\0';
            });
            if (!station || !frame || hasFrame()) {
                return;
            }
            // a frame in a cell beside this one counts too: then the answer says nothing
            const bool hadOne = ask(station);
            if (const auto own = place(frame, 1.5F * APART); own && !hadOne) {
                a_tally.answer(BINDING, hadOne, false);
                a_tally.answer(BINDING, ask(station), true);
            }
        }

        struct MenusState
        {
            RE::ObjectRefHandle settler;
            RE::BGSPerk* perk = nullptr;
            Phase phase;
        };

        Step menusStep(Context& ctx)
        {
            constexpr std::uint32_t PATIENCE = 600;
            constexpr std::uint32_t SETTLE = 30;
            auto& state = ctx.state<MenusState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (state.phase.at == 0) {
                state.settler = d_common::placeSettler(ctx);
                if (auto* perk = mayPlant() ? nullptr : findPlantingPerk()) {
                    state.perk = perk;
                    player->AddPerk(perk);
                }
                return state.phase.to(ctx, 1);
            }
            const auto settler = r38::loadedActor(state.settler);
            const auto waited = state.phase.waited(ctx);
            // a new actor is no target for some frames after his 3D has come
            if ((!settler || !mayPlant() || !isNearby(*settler) || !isTarget(*settler)) && waited < PATIENCE) {
                return Step::next();
            }
            if (waited < SETTLE) {
                return Step::next();
            }
            Checks tally;
            Things things;
            judgeLock(tally);
            judgePause(ctx, tally);
            judgeEquipState(tally);
            judgeBenches(ctx, tally, things);
            if (settler) {
                judgePlanting(tally, *settler);
                judgeTargets(tally, *settler);
            } else {
                tally.leave({ "ContainerMenu::ShouldPlantExplosiveWeapon", "VATSMenuPrivate::CollectPotentialTargets" }, "the settler has no 3D");
            }
            things.removeAll(ctx);
            d_common::removeSettler(ctx, state.settler);
            if (state.perk) {
                player->RemovePerk(state.perk);
            }
            return tally.result(ctx);
        }

        REBENCH_PROBE("R46", "own-menus", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "What menus ask first: the lock's level and pins, what the pause menu greys out, how an item is worn, whether a grenade can be planted, what "
                               "V.A.T.S. may aim at, "
                               "and what a workbench needs, on menus, a settler and workbenches of the bench's own" },
            menusStep);
    }
}
