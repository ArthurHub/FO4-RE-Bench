// Slice S4, the rest: equipping by the calls a mod uses, the writes to a stack, a container's list, a shot and its casing.
// The probes use a vanilla gun the player has none of, or a container or an NPC they placed, and take it all away again
// when they end, however they end; the player gets back in hand what it held.

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <atomic>
#include <ranges>

namespace re_bench::probe
{
    namespace
    {
        using Item = RE::BGSInventoryItem;
        using Stack = RE::BGSInventoryItem::Stack;

        constexpr auto NONE = static_cast<std::uint32_t>(-1);
        constexpr RE::TESFormID STIMPAK = 0x23736;
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID CONTAINER = 0x1930B;
        // PresetMale13: a face preset without scripts, packages or gear
        constexpr RE::TESFormID NPC = 0x1E73F4;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        RE::PlayerCharacter& getPlayer()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        /**
         * Copies of an object for a probe to add to the player's inventory, which has none of it. Its end removes them all.
         */
        class Given
        {
        public:
            explicit Given(RE::TESBoundObject& object)
                : _object(object)
            {}

            Given(const Given&) = delete;
            Given& operator=(const Given&) = delete;

            ~Given()
            {
                const auto stacks = game::getInventoryStacks(getPlayer(), _object);
                for (const auto& stack : std::views::reverse(stacks)) {
                    game::removeStack(getPlayer(), stack);
                }
            }

        private:
            RE::TESBoundObject& _object;
        };

        /**
         * What the player held when this was made, equipped again at its end. Made before the probe's own weapon, so that
         * one is gone by then.
         */
        class HeldBefore
        {
        public:
            HeldBefore()
            {
                const auto held = game::getHeldWeapon(getPlayer());
                if (!held) {
                    return;
                }
                for (const auto& stack : game::getInventoryStacks(getPlayer(), *held->weapon)) {
                    if (stack.isEquipped()) {
                        _stack.emplace(stack);
                        break;
                    }
                }
            }

            HeldBefore(const HeldBefore&) = delete;
            HeldBefore& operator=(const HeldBefore&) = delete;

            ~HeldBefore()
            {
                if (!_stack) {
                    return;
                }
                for (const auto& stack : game::getInventoryStacks(getPlayer(), *_stack->object)) {
                    if (stack.isSameStack(*_stack) && !stack.isEquipped()) {
                        game::equipStack(getPlayer(), stack);
                        return;
                    }
                }
            }

        private:
            std::optional<game::InventoryStack> _stack;
        };

        /**
         * Counts the player's equip events of one object.
         */
        class EquipEvents final : public RE::BSTEventSink<RE::TESEquipEvent>
        {
        public:
            explicit EquipEvents(const RE::TESFormID object)
                : _object(object)
            {
                RE::TESEquipEvent::GetEventSource()->RegisterSink(this);
            }

            EquipEvents(const EquipEvents&) = delete;
            EquipEvents& operator=(const EquipEvents&) = delete;

            ~EquipEvents() override
            {
                RE::TESEquipEvent::GetEventSource()->UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent& event, RE::BSTEventSource<RE::TESEquipEvent>*) override
            {
                if (event.actor.get() == RE::PlayerCharacter::GetSingleton() && event.baseObject == _object) {
                    ++(event.equipped ? equipped : unequipped);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            std::atomic<int> equipped = 0;
            std::atomic<int> unequipped = 0;

        private:
            RE::TESFormID _object;
        };

        /**
         * A vanilla gun the player has none of, with a casing and a bullet that flies; null when it has both.
         */
        RE::TESObjectWEAP* findFreshGun()
        {
            // the 10mm pistol and the pipe gun
            for (const RE::TESFormID id : { 0x4822u, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && weapon->weaponData.ammo && getPlayer().GetInventoryObjectCount(weapon) == 0) {
                    return weapon;
                }
            }
            return nullptr;
        }

        /**
         * The gun a probe equips. The members go in the reverse order: the gun, its ammo, then the player's own weapon comes back.
         */
        struct OwnGun
        {
            std::shared_ptr<HeldBefore> before;
            std::shared_ptr<EquipEvents> events;
            std::shared_ptr<Given> ammo;
            std::shared_ptr<Given> given;
            RE::TESObjectWEAP* weapon = nullptr;
            std::uint32_t since = 0; // the frames since it is in hand
        };

        Item* findItem(const RE::TESObjectWEAP& weapon)
        {
            auto& data = getPlayer().inventoryList->data;
            const auto found = std::ranges::find_if(data, [&](const Item& item) {
                return item.object == &weapon;
            });
            return found != data.end() ? &*found : nullptr;
        }

        std::vector<Stack*> getStacks(const Item& item)
        {
            std::vector<Stack*> stacks;
            for (std::uint32_t i = 0; auto* stack = item.GetStackByID(i); ++i) {
                stacks.push_back(stack);
            }
            return stacks;
        }

        RE::BGSObjectInstance getInstance(RE::TESObjectWEAP& weapon)
        {
            const auto* item = findItem(weapon);
            auto* extra = item ? item->GetExtraDataAt(0) : nullptr;
            return { &weapon, extra ? extra->GetInstanceData() : nullptr };
        }

        /**
         * The slot the player's copy of the gun takes. Its random mods may give it another than its record has, and the engine
         * finds an equipped stack by the slot of the copy.
         */
        RE::BGSEquipSlot* getSlot(Context& ctx, RE::TESObjectWEAP& weapon)
        {
            const auto instance = getInstance(weapon);
            const auto* ofRecord = RE::BGSEquipType::GetEquipSlotForForm(&weapon, nullptr);
            auto* slot = RE::BGSEquipType::GetEquipSlotForForm(&weapon, instance.instanceData.get());
            ctx.note("slot", std::format("{:08X}, the record's {:08X}", slot ? slot->GetFormID() : 0, ofRecord ? ofRecord->GetFormID() : 0));
            return slot;
        }

        bool isInHand(const RE::TESObjectWEAP& weapon)
        {
            return getPlayer().GetEquippedItem(RE::BGSEquipIndex{ 0 }).object == &weapon;
        }

        /**
         * Puts copies of a fresh gun into the player's inventory, with ten rounds where it has none of them. Gives what is
         * wrong, nothing when they are there.
         */
        std::string giveGun(Context& ctx, OwnGun& gun, const std::uint32_t count)
        {
            gun.weapon = findFreshGun();
            if (!gun.weapon || !getPlayer().inventoryList) {
                return "no gun the player has none of";
            }
            gun.before = std::make_shared<HeldBefore>();
            gun.events = std::make_shared<EquipEvents>(gun.weapon->GetFormID());
            auto& ammo = *gun.weapon->weaponData.ammo;
            if (getPlayer().GetInventoryObjectCount(&ammo) == 0) {
                gun.ammo = std::make_shared<Given>(ammo);
                game::addToInventory(getPlayer(), ammo, 10);
            }
            gun.given = std::make_shared<Given>(*gun.weapon);
            ctx.note("weapon", std::format("{:08X} {}", gun.weapon->GetFormID(), gun.weapon->GetFullName()));
            return game::addToInventory(getPlayer(), *gun.weapon, count) == count ? "" : "the gun isn't in the inventory";
        }

        /**
         * Unequips the gun, takes it away and answers with the probe's outcome.
         */
        Step finish(OwnGun& gun, Step outcome)
        {
            if (gun.weapon && isInHand(*gun.weapon)) {
                const RE::BGSObjectInstance instance{ gun.weapon, nullptr };
                RE::ActorEquipManager::GetSingleton()->UnequipObject(&getPlayer(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
            }
            // in this order: the gun and its ammo go before the player's own weapon comes back
            gun.given = nullptr;
            gun.ammo = nullptr;
            gun.events = nullptr;
            gun.before = nullptr;
            gun.weapon = nullptr;
            return outcome;
        }

        /**
         * A probe on a gun of its own in the player's hand: check runs each frame from the one the game has equipped it, and
         * answers when it is done.
         */
        template <class Check>
        Step withGun(Context& ctx, OwnGun& gun, Check check)
        {
            if (ctx.step() == 0) {
                if (auto wrong = giveGun(ctx, gun, 1); !wrong.empty()) {
                    return finish(gun, Step::fail(wrong));
                }
                RE::ActorEquipManager::GetSingleton()->EquipObject(&getPlayer(), getInstance(*gun.weapon), 0, 1, nullptr, false, false, false, true, false);
                return Step::next();
            }
            const auto held = game::getHeldWeapon(getPlayer());
            if (!gun.weapon || !held || held->weapon != gun.weapon || !held->equipped || gun.events->equipped == 0) {
                return ctx.step() < 400 ? Step::next() : finish(gun, Step::fail("the gun doesn't get into the player's hand"));
            }
            ++gun.since;
            Step answer = check(*held);
            return answer.outcome == Step::Outcome::Next ? answer : finish(gun, std::move(answer));
        }

        /**
         * The projectile in flight that one weapon fired. FO4-CommonLib doesn't declare their manager: it has three arrays
         * of pointers, at 8, 20 and 38.
         */
        RE::Projectile* findProjectile(const RE::TESObjectWEAP& weapon)
        {
            static const REL::Relocation<std::uintptr_t*> singleton{ REL::RelocationID(338227, 2689132, 338227, 4796418) };
            const auto manager = REL::guarded_read<std::uintptr_t>(singleton.address()).value_or(0);
            if (!manager) {
                return nullptr;
            }
            for (const std::uintptr_t offset : { 0x08, 0x20, 0x38 }) {
                const auto data = REL::guarded_read<std::uintptr_t>(manager + offset).value_or(0);
                const auto size = REL::guarded_read<std::uint32_t>(manager + offset + 0x10).value_or(0);
                for (std::uint32_t i = 0; data && i < size && i < 4096; ++i) {
                    const auto pointer = REL::guarded_read<std::uintptr_t>(data + i * sizeof(void*)).value_or(0);
                    if (!pointer || !className(reinterpret_cast<const void*>(pointer)).ends_with("Projectile")) {
                        continue;
                    }
                    auto* projectile = reinterpret_cast<RE::Projectile*>(pointer);
                    if (projectile->weaponSource.object == &weapon) {
                        return projectile;
                    }
                }
            }
            return nullptr;
        }

        RE::BGSObjectInstanceT<RE::TESObjectWEAP> gunInstance(const game::EquippedWeapon& held)
        {
            return { held.weapon, held.instance.get() };
        }
    }

    // One shot, found among the projectiles in flight, which the probe makes harmless before it gets anywhere
    REBENCH_PROBE("S4", "fire-weapon", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "TESObjectWEAP::Fire with a gun of the probe's own makes a projectile of that gun, its ammo and the player as shooter, which then does no damage",
        },
        [](Context& ctx) -> Step {
            auto& gun = ctx.state<OwnGun>();
            return withGun(ctx, gun, [&](const game::EquippedWeapon& held) -> Step {
                constexpr std::uint32_t SETTLED = 60;
                if (gun.since < SETTLED) {
                    return Step::next();
                }
                auto* ammo = gun.weapon->weaponData.ammo;
                if (gun.since == SETTLED) {
                    if (findProjectile(*gun.weapon)) {
                        return Step::fail("there is a projectile of the gun before the shot");
                    }
                    RE::TESObjectWEAP::Fire(gunInstance(held), &getPlayer(), held.equipIndex, ammo, nullptr);
                }
                auto* projectile = findProjectile(*gun.weapon);
                if (!projectile) {
                    return gun.since < SETTLED + 5 ? Step::next() : Step::fail("no projectile of the gun is in flight");
                }
                projectile->damage = 0.0f;
                const auto shooter = projectile->shooter ? projectile->shooter.get() : RE::NiPointer<RE::TESObjectREFR>();
                ctx.note("projectile", std::format("{}, ammo {:08X}", className(projectile), projectile->ammoSource ? projectile->ammoSource->GetFormID() : 0));
                return shooter.get() == &getPlayer() && projectile->ammoSource == ammo ? Step::pass() : Step::fail("the shot has another shooter or ammo");
            });
        });

    // A casing is a temporary effect, and every one of those takes the next number of the engine's counter
    REBENCH_PROBE("S4", "eject-casing", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "EjectShellCasing with a gun of the probe's own makes a temporary effect, by the engine's own counter of them, and none without a weapon",
        },
        [](Context& ctx) -> Step {
            auto& gun = ctx.state<OwnGun>();
            return withGun(ctx, gun, [&](const game::EquippedWeapon& held) -> Step {
                if (gun.since < 60) {
                    return Step::next();
                }
                static const REL::Relocation<std::uint32_t*> effects{ REL::RelocationID(74013, 2663303) };
                if (!getPlayer().GetCurrentAmmo(held.equipIndex)) {
                    getPlayer().SetCurrentAmmo(held.equipIndex, gun.weapon->weaponData.ammo);
                }
                const auto before = *effects;
                const RE::BGSObjectInstanceT<RE::TESObjectWEAP> nothing{ nullptr, nullptr };
                RE::TESObjectWEAP::EjectShellCasing(getPlayer(), nothing, held.equipIndex);
                const auto without = *effects - before;
                RE::TESObjectWEAP::EjectShellCasing(getPlayer(), gunInstance(held), held.equipIndex);
                const auto with = *effects - before - without;
                ctx.note("effects", std::format("{} without a weapon, {} with the gun", without, with));
                return without == 0 && with == 1 ? Step::pass() : Step::fail("not one effect for one casing");
            });
        });

    namespace
    {
        struct Attached : OwnGun
        {
            std::string nodeName;
            RE::NiAVObject* cleared = nullptr;
            std::uint32_t clearedAt = 0;
        };

        /**
         * GetFireNode against the node the game keeps for the equipped gun, then that node cleared and asked for again.
         */
        Step checkFireNode(Context& ctx, Attached& gun, const game::EquippedWeapon& held)
        {
            constexpr std::uint32_t WAIT = 300;
            auto& data = *held.equipped;
            if (gun.clearedAt != 0) {
                if (!data.fireNode) {
                    if (gun.since < gun.clearedAt + 60) {
                        return Step::next();
                    }
                    data.fireNode = gun.cleared;
                    return Step::fail("the game doesn't find the node again");
                }
                ctx.note("found again after", std::format("{} frames", gun.since - gun.clearedAt));
                return data.fireNode->name.c_str() == gun.nodeName ? Step::pass() : Step::fail("the game found another node");
            }
            auto* node = data.fireNode;
            if (!node || !node->parent) {
                return gun.since < WAIT ? Step::next() : Step::fail("the equipped gun has no fire node");
            }
            gun.nodeName = node->name.c_str();
            RE::NiAVObject* root = node->parent;
            ctx.note("node", std::format("{} '{}' in '{}'", className(node), gun.nodeName, root->name.c_str()));
            // the fragmentation grenade's record alone: nobody has one
            auto* grenade = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0xE56C2);
            if (!grenade || !grenade->IsThrownWeapon()) {
                return Step::fail("there is no grenade");
            }
            if (gun.weapon->GetFireNode(root, nullptr, true) != node || gun.weapon->GetFireNode(node, root, false) != node) {
                return Step::fail("GetFireNode doesn't find the gun's node");
            }
            if (grenade->GetFireNode(node, nullptr, true) != node || grenade->GetFireNode(node, root, true) != root) {
                return Step::fail("GetFireNode doesn't give a grenade's root");
            }
            gun.cleared = node;
            gun.clearedAt = gun.since;
            data.fireNode = nullptr;
            RE::TaskQueueInterface::GetSingleton()->QueueAttachWeapon(&getPlayer(), gunInstance(held), held.equipIndex);
            return Step::next();
        }
    }

    // The node shots leave from: GetFireNode finds it, and attaching the weapon puts it into the equipped weapon's data
    REBENCH_PROBE("S4", "fire-node", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "GetFireNode finds the node the game keeps for a gun of the probe's own, gives a grenade's root where asked, and QueueAttachWeapon has the game find "
                           "the node again after the probe cleared it",
        },
        [](Context& ctx) -> Step {
            auto& gun = ctx.state<Attached>();
            return withGun(ctx, gun, [&](const game::EquippedWeapon& held) {
                return checkFireNode(ctx, gun, held);
            });
        });

    // No more than that the call runs: what it does needs an attack under way, which takes a trigger
    REBENCH_PROBE("S4", "magazine-empty", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "OnMagazineEmpty, for one weapon and for all, leaves a gun that isn't firing as it is. It shows that the call runs, not that it ends an attack",
        },
        [](Context& ctx) -> Step {
            auto& gun = ctx.state<OwnGun>();
            return withGun(ctx, gun, [&](const game::EquippedWeapon& held) -> Step {
                if (gun.since < 60) {
                    return Step::next();
                }
                const auto before = std::to_underlying(held.equipped->attackState);
                getPlayer().OnMagazineEmpty(held.equipIndex);
                getPlayer().OnMagazineEmpty(RE::BGSEquipIndex{ NONE });
                const auto after = std::to_underlying(held.equipped->attackState);
                ctx.note("attack state", std::format("{}, then {}", before, after));
                return before == after && isInHand(*gun.weapon) ? Step::pass() : Step::fail("the gun's attack state changes");
            });
        });

    namespace
    {
        /**
         * The inventory handle the game keeps for an item of the player, as it does for an equipped one.
         */
        std::optional<std::uint32_t> findHandle(const Item& item)
        {
            const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            for (const auto& agent : inventory->agentArray) {
                if (agent.refCount != 0 && agent.itemOwner.get().get() == &getPlayer() && inventory->RequestInventoryItem(agent.handleID) == &item) {
                    return agent.handleID;
                }
            }
            return std::nullopt;
        }

        /**
         * Adds a copy to a stack that nobody holds, splits one off it and has the handle's merge join equal stacks again, once.
         * Gives what is wrong, nothing when all is right.
         */
        std::string mergeByHandle(Context& ctx, Item& item, const std::uint32_t handle)
        {
            auto* inventory = RE::BGSInventoryInterface::GetSingleton();
            const RE::BSAutoWriteLock lock{ getPlayer().inventoryList->rwLock };
            const auto stacks = getStacks(item);
            const auto rest = std::ranges::find_if(stacks, [](const Stack* stack) {
                return !stack->IsEquipped();
            });
            if (rest == stacks.end()) {
                return std::format("{} stacks of 3 copies, all marked as equipped", stacks.size());
            }
            Item::CheckExtraDataFunctor byList{ (*rest)->extra.get() };
            Item::ModCountFunctor more{ 1 };
            more.shouldSplitStacks = false;
            item.FindAndWriteStackData(byList, more, true, RE::ObjectRefHandle());
            Item::ModCountFunctor nothing{ 0 };
            item.FindAndWriteStackData(byList, nothing, true, RE::ObjectRefHandle());
            const auto split = getStacks(item).size();
            const bool first = inventory->ForceMergeStacks(handle);
            const auto merged = getStacks(item).size();
            const bool second = inventory->ForceMergeStacks(handle);
            ctx.note("stacks", std::format("{}, {} split, {} merged, answers {} and {}", stacks.size(), split, merged, first, second));
            return split == stacks.size() + 1 && merged < split && first && !second && item.GetCount() == 4
                       ? ""
                       : "ForceMergeStacks doesn't join the two equal stacks, or says otherwise";
        }
    }

    // The way back into the hand, two stacks joined by the handle, and out of the hand as the Pip-Boy does it
    REBENCH_PROBE("S4", "restore-and-toggle", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "RestoreLastOneHandItem equips a gun of the probe's own, ForceMergeStacks joins two equal stacks of it once, and ToggleEquipItem takes it off, as the "
                           "equip events say",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t WAIT = 400;
            auto& gun = ctx.state<OwnGun>();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            if (ctx.step() == 0) {
                if (auto wrong = giveGun(ctx, gun, 3); !wrong.empty()) {
                    return finish(gun, Step::fail(wrong));
                }
                manager->RestoreLastOneHandItem(&getPlayer(), getInstance(*gun.weapon), getSlot(ctx, *gun.weapon));
                return Step::next();
            }
            if (!gun.weapon) {
                return Step::fail("the probe's state is gone");
            }
            if (gun.since != 0) {
                if (isInHand(*gun.weapon) || gun.events->unequipped == 0) {
                    return ctx.step() < gun.since + WAIT ? Step::next() : finish(gun, Step::fail("ToggleEquipItem doesn't take it off"));
                }
                const auto* item = findItem(*gun.weapon);
                const bool isOff = item && item->GetCount() == 4 && item->GetEquippedStackID() == NONE;
                return finish(gun, isOff ? Step::pass() : Step::fail("a copy is gone, or still marked as equipped"));
            }
            if (!isInHand(*gun.weapon) || gun.events->equipped == 0) {
                return ctx.step() < WAIT ? Step::next() : finish(gun, Step::fail("RestoreLastOneHandItem doesn't equip it"));
            }
            ctx.note("in hand after", std::format("{} frames", ctx.frame()));
            auto* item = findItem(*gun.weapon);
            const auto handle = item ? findHandle(*item) : std::nullopt;
            if (!handle) {
                return finish(gun, Step::fail("the equipped gun has no inventory handle"));
            }
            if (auto wrong = mergeByHandle(ctx, *item, *handle); !wrong.empty()) {
                return finish(gun, Step::fail(wrong));
            }
            gun.since = ctx.step();
            const bool isToggled = manager->ToggleEquipItem(&getPlayer(), *handle, item->GetEquippedStackID(), nullptr, true, false);
            return isToggled ? Step::next() : finish(gun, Step::fail("ToggleEquipItem is refused"));
        });

    // The actor's own part of unequipping, without the manager around it
    REBENCH_PROBE("S4", "actor-unequip", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "Actor::UnequipObject takes the equipped mark off the stack of a gun of the probe's own in the player's hand",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t SETTLED = 60;
            constexpr std::uint32_t WAIT = 300;
            auto& gun = ctx.state<OwnGun>();
            // once it is asked for, withGun would wait for the gun to come back
            if (gun.weapon && gun.since > SETTLED) {
                const auto* item = findItem(*gun.weapon);
                const bool isMarked = item && item->GetEquippedStackID() != NONE;
                const bool inHand = isInHand(*gun.weapon);
                if (item && !isMarked) {
                    // the process may keep it in hand: that is the manager's part
                    ctx.note("GetEquippedItem", inHand ? "still gives it" : "gives another");
                    return finish(gun, Step::pass(std::format("{} events", gun.events->unequipped.load())));
                }
                if (++gun.since < SETTLED + WAIT) {
                    return Step::next();
                }
                return finish(gun, Step::fail(std::format("{}, marked {}, in hand {}", item ? "carried" : "gone", isMarked, inHand)));
            }
            return withGun(ctx, gun, [&](const game::EquippedWeapon&) -> Step {
                if (gun.since == SETTLED) {
                    RE::ObjectEquipParams params;
                    params.equipSlot = getSlot(ctx, *gun.weapon);
                    params.playEquipSounds = false;
                    params.applyNow = true;
                    getPlayer().UnequipObject(gun.weapon, params);
                    ++gun.since;
                }
                return Step::next();
            });
        });

    namespace
    {
        /**
         * The health of a stack's extra data, below 0 without one.
         */
        float healthOf(const Stack& stack)
        {
            const auto* health = stack.extra ? stack.extra->GetByType<RE::ExtraHealth>() : nullptr;
            return health ? health->health : -1.0f;
        }

        /**
         * One copy of three split off with a health of its own, then the two left written in place. Gives what is wrong,
         * nothing when all is right.
         */
        std::string writeStacks(Context& ctx, const RE::TESObjectWEAP& weapon)
        {
            const RE::BSAutoWriteLock lock{ getPlayer().inventoryList->rwLock };
            auto* item = findItem(weapon);
            if (!item || getStacks(*item).size() != 1) {
                return "3 copies aren't one stack";
            }
            auto* whole = getStacks(*item)[0];
            Item::SetHealthFunctor half{ 0.5f };
            item->WriteStackData(RE::BSTSmartPointer<Stack>(whole), half);
            const auto stacks = getStacks(*item);
            if (stacks.size() != 2 || whole->count != 2 || healthOf(*whole) >= 0.0f) {
                return std::format("{} stacks after a write to one copy, {} copies in the first", stacks.size(), whole->count);
            }
            const auto* other = stacks[0] == whole ? stacks[1] : stacks[0];
            if (other->count != 1 || !common::fEqual(healthOf(*other), 0.5f, 0.001f)) {
                return "the copy that was split off hasn't the health";
            }
            Item::SetHealthFunctor quarter{ 0.25f };
            quarter.shouldSplitStacks = false;
            item->WriteStackData(RE::BSTSmartPointer<Stack>(whole), quarter);
            ctx.note("health", std::format("{:.2f} on one copy, {:.2f} on two in place", healthOf(*other), healthOf(*whole)));
            const bool isInPlace = getStacks(*item).size() == 2 && whole->count == 2 && common::fEqual(healthOf(*whole), 0.25f, 0.001f);
            return isInPlace ? "" : "a functor that doesn't split writes elsewhere";
        }

        /**
         * One copy of three marked as equipped, and the mark taken off again before the copies go, so that nobody unequips
         * what nobody wore. Gives what is wrong, nothing when all is right.
         */
        std::string markEquipped(Context& ctx, RE::TESObjectWEAP& weapon)
        {
            auto& list = *getPlayer().inventoryList;
            // the stack of two, by its own extra data; the call takes the list's lock itself
            const auto* before = findItem(weapon);
            const auto stacksBefore = before ? getStacks(*before) : std::vector<Stack*>{};
            const auto two = std::ranges::find_if(stacksBefore, [](const Stack* stack) {
                return stack->count == 2 && stack->extra;
            });
            if (two == stacksBefore.end()) {
                return "there is no stack of two";
            }
            list.EquipItem(&weapon, 1, (*two)->extra.get(), RE::BGSEquipIndex{ 0 }, true);

            const RE::BSAutoWriteLock lock{ list.rwLock };
            auto* item = findItem(weapon);
            if (!item) {
                return "the item is gone after EquipItem";
            }
            std::uint32_t equipped = 0;
            bool isLocked = false;
            for (const auto* stack : getStacks(*item)) {
                if (stack->IsEquipped()) {
                    equipped += stack->count;
                    isLocked = stack->flags.all(Stack::Flag::kEquipStateLocked);
                    ctx.note("equipped stack", std::format("{} copies, flags {:#x}", stack->count, stack->flags.underlying()));
                }
            }
            const auto count = item->GetCount();
            Item::FindEquippedStackFunctor marked;
            Item::ClearEquipFlagsFunctor clear;
            clear.shouldSplitStacks = false;
            item->FindAndWriteStackData(marked, clear, true, RE::ObjectRefHandle());
            if (equipped != 1 || !isLocked || count != 3) {
                return std::format("EquipItem marks {} of {} copies, locked {}", equipped, count, isLocked);
            }
            return item->GetEquippedStackID() == NONE ? "" : "the mark doesn't come off again";
        }
    }

    // The two calls the equip and the menu code write a stack with, on copies that nobody wears
    REBENCH_PROBE("S4", "stack-writes", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "WriteStackData splits one copy of three off and gives it a health, or writes the stack in place; BGSInventoryList::EquipItem marks one copy as "
                           "equipped and locked",
        },
        [](Context& ctx) -> Step {
            auto* weapon = findFreshGun();
            auto* list = getPlayer().inventoryList;
            if (!weapon || !list) {
                return Step::fail("no gun the player has none of");
            }
            const Given given(*weapon);
            list->AddItem(weapon, 3, new RE::ExtraDataList());
            if (auto wrong = writeStacks(ctx, *weapon); !wrong.empty()) {
                return Step::fail(wrong);
            }
            auto wrong = markEquipped(ctx, *weapon);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        });

    namespace
    {
        /**
         * Places an object behind the player and hands it to the probe; null where that fails.
         */
        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID id)
        {
            auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(id);
            if (!object) {
                return nullptr;
            }
            const auto& player = getPlayer();
            const auto position = player.data.location - RE::NiPoint3(std::sin(player.data.angle.z) * 150.0f, std::cos(player.data.angle.z) * 150.0f, -10.0f);
            const auto handle = game::placeInWorld(*object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        /**
         * Counts the events of a list that say it was cleared.
         */
        class ClearEvents final : public RE::BSTEventSink<RE::BGSInventoryListEvent::Event>
        {
        public:
            explicit ClearEvents(RE::BGSInventoryList& list)
                : _list(list)
            {
                _list.RegisterSink(this);
            }

            ClearEvents(const ClearEvents&) = delete;
            ClearEvents& operator=(const ClearEvents&) = delete;

            ~ClearEvents() override
            {
                _list.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::BGSInventoryListEvent::Event& event, RE::BSTEventSource<RE::BGSInventoryListEvent::Event>*) override
            {
                count += event.changeType.get() == RE::BGSInventoryListEvent::Type::kClear ? 1 : 0;
                return RE::BSEventNotifyControl::kContinue;
            }

            int count = 0;

        private:
            RE::BGSInventoryList& _list;
        };

        /**
         * Fills a placed container with two kinds of items and clears its list. Gives what is wrong, nothing when all is right.
         */
        std::string clearContainer(Context& ctx, RE::TESObjectREFR& container)
        {
            auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            if (!weapon || !stimpak) {
                return "nothing to put in";
            }
            const auto added = game::addToInventory(container, *weapon, 3) + game::addToInventory(container, *stimpak, 2);
            auto* list = container.inventoryList;
            const auto* own = getPlayer().inventoryList;
            if (!list || list == own || added != 5 || container.GetInventoryObjectCount(weapon) < 3 || container.GetInventoryObjectCount(stimpak) < 2) {
                return std::format("{} items of {} kinds in the container", added, list ? list->data.size() : 0);
            }
            const auto ownSize = own ? own->data.size() : 0;
            const ClearEvents events(*list);
            list->Clear();
            ctx.note("after", std::format("{} kinds, {} events", list->data.size(), events.count));
            if (!list->data.empty() || container.GetInventoryObjectCount(weapon) != 0 || container.GetInventoryObjectCount(stimpak) != 0) {
                return "the container still has items";
            }
            if (own && own->data.size() != ownSize) {
                return "the player's inventory changed";
            }
            return events.count == 1 ? "" : "not one event that it was cleared";
        }
    }

    // Clear on the list of a container that the probe placed and filled, never on the player's
    REBENCH_PROBE("S4", "clear-container", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSInventoryList::Clear empties a placed container that had two kinds of items, sends one event for it, and leaves the player's list alone",
        },
        [](Context& ctx) -> Step {
            const auto container = place(ctx, CONTAINER);
            if (!container) {
                return Step::fail("the container wasn't placed");
            }
            auto wrong = clearContainer(ctx, *container);
            remove(ctx, container);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        });

    namespace
    {
        /**
         * Keeps the container events about one container.
         */
        class ContainerEvents final : public RE::BSTEventSink<RE::TESContainerChangedEvent>
        {
        public:
            explicit ContainerEvents(const RE::TESFormID container)
                : _container(container)
            {
                RE::TESContainerChangedEvent::GetEventSource()->RegisterSink(this);
            }

            ContainerEvents(const ContainerEvents&) = delete;
            ContainerEvents& operator=(const ContainerEvents&) = delete;

            ~ContainerEvents() override
            {
                RE::TESContainerChangedEvent::GetEventSource()->UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
            {
                if (event.oldContainerFormID == _container) {
                    events.push_back(event);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            std::vector<RE::TESContainerChangedEvent> events;

        private:
            RE::TESFormID _container;
        };

        /**
         * Sends the event that two stimpaks left a container and lie there as a reference. Gives what is wrong, nothing when
         * the sink got the six values.
         */
        std::string sendContainerEvent(Context& ctx, const RE::TESFormID container, const RE::TESFormID item)
        {
            constexpr std::uint16_t UNIQUE_ID = 0x1234;
            const ContainerEvents sink(container);
            RE::TESContainerChangedEvent::Send(container, 0, STIMPAK, 2, item, UNIQUE_ID);
            if (sink.events.size() != 1) {
                return std::format("{} events", sink.events.size());
            }
            const auto& event = sink.events[0];
            ctx.note("event",
                std::format("{:08X} to {:08X}, {} of {:08X}, reference {:08X}, unique ID {:X}",
                    event.oldContainerFormID,
                    event.newContainerFormID,
                    event.itemCount,
                    event.baseObjectFormID,
                    event.referenceFormID,
                    event.uniqueID));
            const bool isRight =
                event.newContainerFormID == 0 && event.baseObjectFormID == STIMPAK && event.itemCount == 2 && event.referenceFormID == item && event.uniqueID == UNIQUE_ID;
            return isRight ? "" : "the event has other values";
        }
    }

    // An event about things that are there, so that another mod's sink gets a plausible one
    REBENCH_PROBE("S4", "container-event", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a sink of the probe's own gets the six values that TESContainerChangedEvent::Send was given, about a container and a stimpak the probe placed",
        },
        [](Context& ctx) -> Step {
            const auto container = place(ctx, CONTAINER);
            const auto item = place(ctx, STIMPAK);
            auto wrong = container && item ? sendContainerEvent(ctx, container->GetFormID(), item->GetFormID()) : "the container or the stimpak wasn't placed";
            remove(ctx, container);
            remove(ctx, item);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        });

    // An entry that stays until the game ends: on a vanilla list that is empty on purpose, for a level nobody reaches
    REBENCH_PROBE("S4", "script-leveled", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "AddScriptAddedLeveledObject puts an entry into an empty vanilla list beside its own ones. The entry stays until the game ends, for level 32767, so no "
                           "actor gets it",
        },
        [](Context& ctx) -> Step {
            // LLE_Raider_Weapons_Backup_EmptyOnPurpose_PossiblyObsolete
            auto* list = RE::TESForm::GetFormByID<RE::TESLevItem>(0x55C5A);
            auto* stimpak = RE::TESForm::GetFormByID(STIMPAK);
            if (!list || !stimpak) {
                return Step::fail("the leveled list or the stimpak isn't there");
            }
            constexpr std::uint16_t LEVEL = 32767;
            const auto before = list->scriptListCount;
            const auto base = list->baseListCount;
            if (before > 200) {
                return Step::fail("the list is full of the probe's entries: restart the game");
            }
            const auto count = static_cast<std::uint16_t>(before + 3); // tells it from the entries of earlier runs
            list->AddScriptAddedLeveledObject(list, LEVEL, count, stimpak);
            ctx.note("entries", std::format("{} by scripts, then {}; {} in all, then {}", before, list->scriptListCount, base, list->baseListCount));
            if (list->scriptListCount != before + 1 || list->baseListCount != base + 1 || !list->scriptAddedLists) {
                return Step::fail("the list hasn't one entry more");
            }
            for (std::uint32_t i = 0; i < list->scriptListCount; ++i) {
                const auto* entry = list->scriptAddedLists[i];
                if (entry && entry->form == stimpak && entry->count == count && entry->level == LEVEL && entry->chanceNone == 0) {
                    return Step::pass();
                }
            }
            return Step::fail("the list has no such entry");
        });

    namespace
    {
        struct User
        {
            RE::ObjectRefHandle handle;
        };

        /**
         * Has the NPC use a pistol and a stimpak of the probe's. Gives what is wrong, nothing when all is right.
         */
        std::string useObjects(Context& ctx, RE::Actor& actor)
        {
            auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            if (!weapon || !stimpak) {
                return "nothing to use";
            }
            auto* manager = RE::ActorEquipManager::GetSingleton();
            game::addToInventory(actor, *weapon, 1);
            game::addToInventory(actor, *stimpak, 1);
            RE::ObjectEquipParams params;
            const RE::BGSObjectInstanceT<RE::TESBoundObject> pistolInstance{ weapon, nullptr };
            const RE::BGSObjectInstanceT<RE::TESBoundObject> stimpakInstance{ stimpak, nullptr };
            const bool usesWeapon = manager->UseObject(&actor, pistolInstance, params);
            const bool usesStimpak = manager->UseObject(&actor, stimpakInstance, params);
            ctx.note("answers", std::format("pistol {}, stimpak {}", usesWeapon, usesStimpak));
            if (usesWeapon || actor.GetInventoryObjectCount(weapon) != 1 || actor.GetEquippedItem(RE::BGSEquipIndex{ 0 }).object == weapon) {
                return "it uses, equips or takes a pistol";
            }
            return usesStimpak ? "" : "the NPC doesn't use the stimpak";
        }
    }

    // UseObject is for items with an animation of their use, which a keyword of the game's default objects says
    REBENCH_PROBE("S4", "use-object", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "UseObject has a placed NPC use the stimpak the probe gave it, and answers false for a pistol, which it leaves alone",
        },
        [](Context& ctx) -> Step {
            auto& user = ctx.state<User>();
            if (ctx.step() == 0) {
                const auto placed = place(ctx, NPC);
                if (!placed) {
                    return Step::fail("the NPC wasn't placed");
                }
                user.handle = RE::ObjectRefHandle{ placed.get() };
                return Step::next();
            }
            const auto reference = user.handle ? user.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const bool isLoaded = actor && actor->currentProcess && actor->currentProcess->middleHigh && actor->Get3D();
            // its animations need some frames more than its 3D
            if (ctx.step() < 120 || (!isLoaded && ctx.step() < 500)) {
                return Step::next();
            }
            auto wrong = isLoaded ? useObjects(ctx, *actor) : "the NPC doesn't load";
            remove(ctx, reference);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        });
}
