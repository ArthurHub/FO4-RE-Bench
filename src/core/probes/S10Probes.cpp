// Slice S10: the game events. What proves a source is the RTTI of the sinks the game registered with it, and the events a
// probe causes. Every sink is taken off again when its probe ends, however it ends.

#include "REL/Guarded.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <atomic>
#include <mutex>
#include <ranges>

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;

        /**
         * A sink that hands each event to a function, registered for as long as it lives. The function may be called on
         * any thread.
         */
        template <class Event>
        class Listener final : public RE::BSTEventSink<Event>
        {
        public:
            Listener(RE::BSTEventSource<Event>& source, std::function<void(const Event&)> handler)
                : _source(source),
                  _handler(std::move(handler))
            {
                _source.RegisterSink(this);
            }

            Listener(const Listener&) = delete;
            Listener& operator=(const Listener&) = delete;

            ~Listener() override
            {
                _source.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& event, RE::BSTEventSource<Event>*) override
            {
                _handler(event);
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            RE::BSTEventSource<Event>& _source;
            std::function<void(const Event&)> _handler;
        };

        template <class Event, class Handler>
        std::shared_ptr<void> listen(RE::BSTEventSource<Event>* source, Handler handler)
        {
            return std::make_shared<Listener<Event>>(*source, std::move(handler));
        }

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

        std::string readString(std::uintptr_t address)
        {
            std::string text;
            for (auto c = REL::guarded_read<char>(address); c && *c && text.size() < 300; c = REL::guarded_read<char>(++address)) {
                text += *c;
            }
            return text;
        }

        /**
         * The decorated names of an object's class and all its bases, from the RTTI of the game's exe. Empty for an object
         * of another module, such as another mod's sink.
         */
        std::vector<std::string> baseNames(const void* object)
        {
            const auto image = REL::Module::get().base();
            const auto vtable = REL::guarded_read<std::uintptr_t>(object);
            const auto locator = vtable ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto itself = locator ? REL::guarded_read<std::uint32_t>(*locator + 0x14) : std::nullopt;
            if (!itself || *locator - *itself != image) {
                return {};
            }
            const auto read = [&](const std::uintptr_t rva) {
                return REL::guarded_read<std::uint32_t>(image + rva).value_or(0);
            };
            const auto hierarchy = read(*locator - image + 0x10);
            const auto count = std::min(read(hierarchy + 0x08), 200u);
            const auto bases = read(hierarchy + 0x0C);
            std::vector<std::string> names;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto descriptor = read(read(bases + i * sizeof(std::uint32_t)));
                names.push_back(readString(image + descriptor + 0x10));
            }
            return names;
        }

        /**
         * An event source with the event as the engine's RTTI spells it, and whether a sink of the game is there in any
         * loaded world.
         */
        struct SourceEntry
        {
            std::string_view event;
            const void* source;
            bool hasSink;
        };

        /**
         * Every sink the game registered with each source is a BSTEventSink of that source's event.
         */
        Step checkSources(Context& ctx)
        {
            const SourceEntry entries[]{
                { "UEvent@ActorItemEquipped@@", RE::ActorItemEquipped::GetEventSource(), true },
                { "UEvent@ActorKill@@", RE::ActorKill::GetEventSource(), true },
                { "UEvent@BGSInventoryItemEvent@@", RE::BGSInventoryItemEvent::GetEventSource(), false },
                { "UEvent@Bleedout@@", RE::Bleedout::GetEventSource(), false },
                { "UEvent@BobbleheadCollected@@", RE::BobbleheadCollected::GetEventSource(), true },
                { "UEvent@BooksRead@@", RE::BooksRead::GetEventSource(), true },
                { "UEvent@CustomMarkerUpdate@@", RE::CustomMarkerUpdate::GetEventSource(), false },
                { "UEvent@FatmanDeaths@@", RE::FatmanDeaths::GetEventSource(), true },
                { "UEvent@HolotapeStateChanged@@", RE::HolotapeStateChanged::GetEventSource(), false },
                { "UEvent@HourPassed@@", RE::HourPassed::GetEventSource(), false },
                { "UEvent@LevelIncrease@@", RE::LevelIncrease::GetEventSource(), true },
                { "UEvent@LoadingStatusChanged@@", RE::LoadingStatusChanged::GetEventSource(), false },
                { "UEvent@LocalMapCameraUpdate@@", RE::LocalMapCameraUpdate::GetEventSource(), false },
                { "UEvent@LocationMarkerArrayUpdate@@", RE::LocationMarkerArrayUpdate::GetEventSource(), false },
                { "UEvent@PerkAdded@@", RE::PerkAdded::GetEventSource(), false },
                { "UEvent@PlayerActiveEffectChanged@@", RE::PlayerActiveEffectChanged::GetEventSource(), false },
                { "UEvent@PlayerAddicted@@", RE::PlayerAddicted::GetEventSource(), true },
                { "UEvent@PlayerCharacterQuestEvent@@", RE::PlayerCharacterQuestEvent::GetEventSource(), false },
                { "UEvent@PlayerDifficultySettingChanged@@", RE::PlayerDifficultySettingChanged::GetEventSource(), true },
                { "UEvent@PlayerInDialogueChanged@@", RE::PlayerInDialogueChanged::GetEventSource(), false },
                { "UEvent@PlayerLifeStateChanged@@", RE::PlayerLifeStateChanged::GetEventSource(), false },
                { "UItemHarvested@TESHarvestEvent@@", RE::TESHarvestEvent::ItemHarvested::GetEventSource(), true },
                { "UEvent@TESQuestEvent@@", RE::TESQuestEvent::GetEventSource(), false },
                { "UEvent@TravelMarkerStateChange@@", RE::TravelMarkerStateChange::GetEventSource(), true },
                { "UModeChange@VATSEvents@@", RE::VATSEvents::ModeChange::GetEventSource(), false },
                { "UBuildableAreaEvent@Workshop@@", RE::Workshop::BuildableAreaEvent::GetEventSource(), false },
                { "UPlacementStatusEvent@Workshop@@", RE::Workshop::PlacementStatusEvent::GetEventSource(), false },
                { "UTESCellAttachDetachEvent@@", RE::TESCellAttachDetachEvent::GetEventSource(), true },
                { "UTESCellFullyLoadedEvent@@", RE::TESCellFullyLoadedEvent::GetEventSource(), true },
                { "UTESInitScriptEvent@@", RE::TESInitScriptEvent::GetEventSource(), true },
                { "UTESLoadGameEvent@@", RE::TESLoadGameEvent::GetEventSource(), true },
                { "UTESLocationClearedEvent@@", RE::TESLocationClearedEvent::GetEventSource(), true },
                { "UTESTrackedStatsEvent@@", RE::TESTrackedStatsEvent::GetEventSource(), false },
            };
            std::set<const void*> seen;
            std::string unproven;
            std::string wrong;
            std::size_t proven = 0;
            for (const auto& [event, source, hasSink] : entries) {
                if (!source || !seen.insert(source).second) {
                    return Step::fail(std::format("{}: no source, or another event's", event));
                }
                // BSTEventSource's sinks are private: the array behind the 8 bytes of its lock
                const auto sinks = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(source) + 0x08).value_or(0);
                const auto count = REL::guarded_read<std::uint32_t>(reinterpret_cast<std::uintptr_t>(source) + 0x18).value_or(0);
                if (count > 1000) {
                    return Step::fail(std::format("{}: {} sinks", event, count));
                }
                const auto expected = std::format("?$BSTEventSink@{}@", event);
                std::size_t own = 0;
                for (std::uint32_t i = 0; i < count; ++i) {
                    const auto* sink = reinterpret_cast<const void*>(REL::guarded_read<std::uintptr_t>(sinks + i * sizeof(void*)).value_or(0));
                    const auto names = sink ? baseNames(sink) : std::vector<std::string>{};
                    if (names.empty()) {
                        continue;
                    }
                    ++own;
                    const bool fits = std::ranges::any_of(names, [&](const std::string& name) {
                        return name.contains(expected);
                    });
                    if (!fits) {
                        wrong += std::format(" {}: a sink is {}", event, names.front());
                    }
                }
                proven += own > 0;
                if (own == 0) {
                    (hasSink ? wrong : unproven) += std::format(" {}", event);
                }
            }
            ctx.note("no sink of the game's now", unproven.empty() ? "none" : unproven);
            if (!wrong.empty()) {
                return Step::fail("wrong sinks, or none:" + wrong);
            }
            return Step::pass(std::format("{} of {} sources proven by their sinks", proven, std::size(entries)));
        }

        /**
         * A probe's item for the player. Its end takes every copy away.
         */
        class GivenItem
        {
        public:
            GivenItem(RE::TESBoundObject& object, const std::uint32_t count)
                : object(object)
            {
                f4cf::game::addToInventory(*RE::PlayerCharacter::GetSingleton(), object, count);
            }

            GivenItem(const GivenItem&) = delete;
            GivenItem& operator=(const GivenItem&) = delete;

            ~GivenItem()
            {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                const auto stacks = f4cf::game::getInventoryStacks(player, object);
                for (const auto& stack : std::views::reverse(stacks)) {
                    f4cf::game::removeStack(player, stack);
                }
            }

            RE::TESBoundObject& object;
        };

        /**
         * Equips the first stack the player has of the object, or uses it up when it is an aid item.
         */
        void equipFirst(RE::TESBoundObject& object)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& data = player.inventoryList->data;
            const auto item = std::ranges::find_if(data, [&](const RE::BGSInventoryItem& entry) {
                return entry.object == &object;
            });
            auto* extra = item != data.end() ? item->GetExtraDataAt(0) : nullptr;
            const RE::BGSObjectInstance instance{ &object, extra ? extra->GetInstanceData() : nullptr };
            RE::ActorEquipManager::GetSingleton()->EquipObject(&player, instance, 0, 1, nullptr, false, false, false, true, false);
        }

        void runConsole(const std::string& command)
        {
            RE::Console::ExecuteCommand(command.c_str());
        }

        /**
         * The player's active effects of a_spell that aren't dispelled.
         */
        std::vector<const RE::ActiveEffect*> playerEffectsOf(const RE::MagicItem* a_spell)
        {
            std::vector<const RE::ActiveEffect*> found;
            auto* list = static_cast<RE::MagicTarget*>(RE::PlayerCharacter::GetSingleton())->GetActiveEffectList();
            if (!list) {
                return found;
            }
            for (const auto& pointer : list->data) {
                const auto* effect = pointer.get();
                if (effect && effect->spell == a_spell && !effect->flags.any(RE::ActiveEffect::Flags::kDispelled)) {
                    found.push_back(effect);
                }
            }
            return found;
        }

        /**
         * a_effects' count and the first one's elapsed time, duration, flags and caster handle.
         */
        std::string effectsText(const std::vector<const RE::ActiveEffect*>& a_effects)
        {
            if (a_effects.empty()) {
                return "none";
            }
            const auto& first = *a_effects.front();
            return std::format("{}; the first {:.1f} of {:.1f} s, flags {:#x}, caster {:#x}",
                a_effects.size(),
                first.elapsedSeconds,
                first.duration,
                first.flags.underlying(),
                first.caster.native_handle());
        }

        /**
         * The classes of the menus open now, by RTTI.
         */
        std::string openMenus()
        {
            std::string names;
            if (const auto* ui = RE::UI::GetSingleton()) {
                for (const auto& menu : ui->GetMember(&RE::UI::menuStack)) {
                    const auto name = re::rttiName(menu.get());
                    names += (names.empty() ? "" : ", ") + (name ? name->name : std::string("?"));
                }
            }
            return names.empty() ? "none" : names;
        }

        // frames EquipObject gets to use the stimpak (flat's special idle used it after ~80), then DrinkPotion
        constexpr std::uint32_t USE_FRAMES = 180;
        constexpr std::uint32_t DRINK_FRAMES = 120;

        /**
         * What holds a stimpak's use back after EquipObject: UseObject (PlayAnimOnActivateKeyword_DO) parks it as the
         * Pip-Boy manager's item for the close while the Pip-Boy is up, opening, closing or lowered, else hands it to a
         * special idle (FindSpecialIdletoPlay, kActionActivate) that uses it when it plays.
         */
        std::string deferral(RE::AlchemyItem& a_stimpak)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto* pipboy = RE::PipboyManager::GetSingleton();
            const RE::TESBoundObject* parked = pipboy ? pipboy->itemAnimOnClose : nullptr;
            return std::format("stimpaks left {}; the Pip-Boy's item for its close {}, opening {}, closing {}, lowering {}; sit state {}, weapon drawn {}",
                player.GetInventoryObjectCount(&a_stimpak),
                parked == &a_stimpak ? std::string("the stimpak")
                : parked             ? std::format("{:08X}", parked->GetFormID())
                                     : std::string("none"),
                pipboy && pipboy->pipboyOpening,
                pipboy && pipboy->pipboyClosing,
                pipboy ? std::to_underlying(pipboy->loweringReason.get()) : -1,
                std::to_underlying(player.DoGetSitSleepState()),
                player.GetWeaponMagicDrawn());
        }
    }

    REBENCH_PROBE("S10", "event-sources", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "every sink the game has in each event's source is a BSTEventSink of that event, by RTTI",
        },
        checkSources);

    // The sources that are BSTGlobalEvent singletons are of their event's class, and the player's update comes each frame
    REBENCH_PROBE("S10", "global-sources", Safety::Safe,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "the global event sources are of their event's class, by RTTI; PlayerUpdateEvent and HourPassed come with the frames while the game runs",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t FRAMES = 20;
            struct State
            {
                std::shared_ptr<std::atomic<std::uint32_t>> updates = std::make_shared<std::atomic<std::uint32_t>>(0);
                std::shared_ptr<std::atomic<std::uint32_t>> clock = std::make_shared<std::atomic<std::uint32_t>>(0);
                std::vector<std::shared_ptr<void>> sinks;
            };
            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                const std::pair<const void*, std::string_view> sources[]{
                    { RE::HUDNotificationEvent::GetEventSource(), "?$EventSource@UHUDNotificationEvent@@@BSTGlobalEvent@@" },
                    { RE::HUDSubtitleDisplayEvent::GetEventSource(), "?$EventSource@VHUDSubtitleDisplayEvent@@@BSTGlobalEvent@@" },
                    { RE::PlayerCrosshairModeEvent::GetEventSource(), "?$EventSource@VPlayerCrosshairModeEvent@@@BSTGlobalEvent@@" },
                    { RE::PlayerUpdateEvent::GetEventSource(), "?$EventSource@UPlayerUpdateEvent@@@BSTGlobalEvent@@" },
                };
                for (const auto& [source, name] : sources) {
                    const auto rtti = re::rttiName(source);
                    if (!rtti || !rtti->decorated.contains(name)) {
                        return Step::fail(std::format("{} is {}", name, rtti ? rtti->decorated : "no object"));
                    }
                }
                state.sinks.push_back(listen<RE::PlayerUpdateEvent>(RE::PlayerUpdateEvent::GetEventSource(), [count = state.updates](const auto&) {
                    ++*count;
                }));
                state.sinks.push_back(listen(RE::HourPassed::GetEventSource(), [count = state.clock](const RE::HourPassed::Event&) {
                    ++*count;
                }));
                return Step::next();
            }
            if (ctx.frame() < FRAMES) {
                return Step::next();
            }
            state.sinks.clear();
            const auto updates = state.updates->load();
            const auto clock = state.clock->load();
            ctx.note("in 20 frames", std::format("{} player updates, {} clock events", updates, clock));
            if (updates < FRAMES / 2 || clock < FRAMES / 2) {
                return Step::fail(std::format("{} player updates and {} clock events in {} frames: is the game paused?", updates, clock, FRAMES));
            }
            return Step::pass(std::format("{} player updates", updates));
        });

    // The player equips a weapon and uses a stimpak: ActorItemEquipped, then PlayerActiveEffectChanged
    REBENCH_PROBE("S10", "equip-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "a weapon the probe gives the player and equips comes in ActorItemEquipped, a stimpak's effect in PlayerActiveEffectChanged; both are taken away "
                           "again. Stimpak effects still on the player from before are waited out first; a use flat's UseObject defers (the Pip-Boy's "
                           "close, a special idle) and never runs is noted and replaced by Actor::DrinkPotion",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                std::shared_ptr<GivenItem> weapon;
                std::shared_ptr<GivenItem> stimpak;
                std::shared_ptr<std::atomic<int>> equipped = std::make_shared<std::atomic<int>>(0);
                std::shared_ptr<std::atomic<int>> others = std::make_shared<std::atomic<int>>(0);
                std::shared_ptr<std::atomic<int>> effects = std::make_shared<std::atomic<int>>(0);
                std::vector<std::shared_ptr<void>> sinks;
                RE::TESBoundObject* heldObject = nullptr;
                std::uint32_t waitFrom = 0;
                std::uint32_t usedAt = 0;
                std::uint32_t drankAt = 0;
                RE::TESBoundObject* parkedBefore = nullptr;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto finish = [&](Step outcome) {
                state.sinks.clear();
                state.weapon.reset();
                state.stimpak.reset();
                if (state.heldObject) {
                    if (const auto stacks = f4cf::game::getInventoryStacks(player, *state.heldObject); !stacks.empty()) {
                        f4cf::game::equipStack(player, stacks.front());
                    }
                }
                return outcome;
            };
            if (ctx.step() == 0) {
                // the 10mm pistol, the laser gun and the pipe gun
                for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                    auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                    if (weapon && player.GetInventoryObjectCount(weapon) == 0) {
                        state.weapon = std::make_shared<GivenItem>(*weapon, 1);
                        break;
                    }
                }
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                if (!state.weapon || !stimpak) {
                    return Step::fail("no weapon the player has none of, or no stimpak");
                }
                auto* held = player.GetEquippedItem(RE::BGSEquipIndex{ 0 }).object;
                state.heldObject = held ? held->As<RE::TESBoundObject>() : nullptr;
                state.sinks.push_back(listen(RE::ActorItemEquipped::GetEventSource(),
                    [count = state.equipped, others = state.others, object = &state.weapon->object](const RE::ActorItemEquipped::Event& event) {
                        ++(event.item == object && event.equipper == RE::PlayerCharacter::GetSingleton() ? *count : *others);
                    }));
                state.sinks.push_back(listen(RE::PlayerActiveEffectChanged::GetEventSource(), [count = state.effects, stimpak](const RE::PlayerActiveEffectChanged::Event& event) {
                    if (event.status == RE::PlayerActiveEffectChanged::kAdded && event.effect && event.effect->spell == stimpak) {
                        ++*count;
                    }
                }));
                equipFirst(state.weapon->object);
                return Step::next();
            }
            if (!state.weapon) {
                return Step::fail("the probe's state is gone");
            }
            if (!state.stimpak) {
                if (*state.equipped == 0) {
                    return ctx.frame() < 240 ? Step::next() : finish(Step::fail(std::format("no ActorItemEquipped for the weapon, {} others", state.others->load())));
                }
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                if (player.GetInventoryObjectCount(stimpak) != 0) {
                    ctx.note("stimpak", "the player has some of his own, so it isn't used");
                    return finish(Step::pass("the weapon's event came"));
                }
                // stimpak effects still on the player (another probe's cast) can keep a new use from adding its own
                if (const auto before = playerEffectsOf(stimpak); !before.empty()) {
                    if (state.waitFrom == 0) {
                        state.waitFrom = ctx.frame();
                        ctx.note("the player's stimpak effects from before", effectsText(before));
                    }
                    if (ctx.frame() < state.waitFrom + 600) {
                        return Step::next();
                    }
                    return finish(Step::fail(std::format("set up: the player still has stimpak effects from before after 600 frames: {}", effectsText(before))));
                }
                if (state.waitFrom != 0) {
                    ctx.note("they ended after", std::format("{} frames", ctx.frame() - state.waitFrom));
                }
                state.stimpak = std::make_shared<GivenItem>(*stimpak, 1);
                const auto* pipboy = RE::PipboyManager::GetSingleton();
                state.parkedBefore = pipboy ? pipboy->itemAnimOnClose : nullptr;
                equipFirst(*stimpak);
                state.usedAt = ctx.frame();
                return Step::next();
            }
            if (*state.effects == 0) {
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                if (state.drankAt == 0) {
                    if (ctx.frame() < state.usedAt + USE_FRAMES) {
                        return Step::next();
                    }
                    ctx.note("after EquipObject", deferral(*stimpak));
                    // a stimpak UseObject parked for the Pip-Boy's close is taken out again
                    if (auto* pipboy = RE::PipboyManager::GetSingleton(); pipboy && pipboy->itemAnimOnClose == stimpak && state.parkedBefore != stimpak) {
                        pipboy->itemAnimOnClose = state.parkedBefore;
                    }
                    if (player.GetInventoryObjectCount(stimpak) == 0) {
                        ctx.note("after the use", std::format("its effects on the player {}; menus open: {}", effectsText(playerEffectsOf(stimpak)), openMenus()));
                        return finish(Step::fail("the stimpak was used, but no event came for its effect"));
                    }
                    // the deferred use never ran: Actor::DrinkPotion, the drink a use ends in (QuickRelease on the player)
                    player.DrinkPotion(stimpak, 0);
                    state.drankAt = ctx.frame();
                    return Step::next();
                }
                if (ctx.frame() < state.drankAt + DRINK_FRAMES) {
                    return Step::next();
                }
                ctx.note("after DrinkPotion",
                    std::format("stimpaks left {}; its effects on the player {}; menus open: {}",
                        player.GetInventoryObjectCount(stimpak),
                        effectsText(playerEffectsOf(stimpak)),
                        openMenus()));
                return finish(Step::fail("the weapon's event came, but none for the stimpak's effect, also after DrinkPotion"));
            }
            ctx.note("events", std::format("{} of the weapon, {} of other items, {} effects added", state.equipped->load(), state.others->load(), state.effects->load()));
            if (state.drankAt != 0) {
                ctx.note("the stimpak's effect", std::format("after Actor::DrinkPotion: EquipObject had left the stimpak unused for {} frames", state.drankAt - state.usedAt));
                return finish(Step::pass("both events came with the right payload (the stimpak drunk through DrinkPotion: EquipObject deferred its use)"));
            }
            return finish(Step::pass("both events came with the right payload"));
        });

    // The events a call sends before it returns: a placed reference's script set-up, a quest, the difficulty and a stat
    REBENCH_PROBE("S10", "direct-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "an object the probe places comes in TESInitScriptEvent, a quest given the state it has in TESQuestEvent, the difficulty set to what it is in "
                           "PlayerDifficultySettingChanged and a stat in TESTrackedStatsEvent",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            std::vector<std::shared_ptr<void>> sinks;

            // a reference placed
            std::vector<const RE::TESObjectREFR*> initialized;
            sinks.push_back(listen(RE::TESInitScriptEvent::GetEventSource(), [&](const RE::TESInitScriptEvent& event) {
                initialized.push_back(event.hObjectInitialized);
            }));
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            const auto handle = stimpak ? f4cf::game::placeInWorld(*stimpak, player.data.location, 0.0f) : RE::ObjectRefHandle{};
            sinks.clear();
            const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the stimpak wasn't placed");
            }
            const bool isInitialized = std::ranges::contains(initialized, reference.get());
            ctx.ownRef(reference->GetFormID());
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
            if (!isInitialized) {
                return Step::fail(std::format("no TESInitScriptEvent for the placed object, {} others", initialized.size()));
            }

            // a quest whose active bit is written again as it is
            constexpr std::uint16_t ACTIVE = 0x800;
            using setActive_t = void (*)(RE::TESQuest*, bool);
            static REL::Relocation<setActive_t> setActive{ REL::RelocationID(1567562, 2207734) };
            const auto& quests = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>();
            if (quests.empty()) {
                return Step::fail("there is no quest");
            }
            auto* quest = quests.front();
            int questEvents = 0;
            sinks.push_back(listen(RE::TESQuestEvent::GetEventSource(), [&](const RE::TESQuestEvent::Event& event) {
                questEvents += event.quest == quest && event.changeType == RE::TESQuestEvent::kUpdateQuestActiveStatus;
            }));
            setActive(quest, (quest->data.flags & ACTIVE) != 0);
            sinks.clear();
            if (questEvents != 1) {
                return Step::fail(std::format("{} quest events of quest {:08X}", questEvents, quest->GetFormID()));
            }

            // the difficulty set to the one it is
            const auto difficulty = std::to_underlying(player.GetDifficultyLevel());
            std::vector<std::pair<std::uint32_t, std::uint32_t>> changes;
            sinks.push_back(listen(RE::PlayerDifficultySettingChanged::GetEventSource(), [&](const RE::PlayerDifficultySettingChanged::Event& event) {
                changes.emplace_back(event.oldDifficulty, event.newDifficulty);
            }));
            player.SetDifficultyLevel(player.GetDifficultyLevel(), true, false);
            sinks.clear();
            if (changes.size() != 1 || std::cmp_not_equal(changes[0].first, difficulty) || std::cmp_not_equal(changes[0].second, difficulty)) {
                return Step::fail(std::format("{} difficulty events, the first from {} to {}, not {}",
                    changes.size(),
                    changes.empty() ? 0 : changes[0].first,
                    changes.empty() ? 0 : changes[0].second,
                    difficulty));
            }

            // a stat sent again as it is
            using sendStat_t = void (*)(const RE::BSFixedString&);
            static REL::Relocation<sendStat_t> sendStat{ REL::RelocationID(265652, 2194722) };
            const RE::BSFixedString stat{ "Locations Discovered" };
            std::int32_t value = -1;
            if (!RE::MiscStatManager::QueryStat(stat, value)) {
                return Step::fail("there is no stat Locations Discovered");
            }
            std::vector<std::pair<std::string, std::int32_t>> stats;
            sinks.push_back(listen(RE::TESTrackedStatsEvent::GetEventSource(), [&](const RE::TESTrackedStatsEvent& event) {
                stats.emplace_back(event.stat.c_str(), event.value);
            }));
            sendStat(stat);
            sinks.clear();
            if (stats.size() != 1 || stats[0].first != stat.c_str() || stats[0].second != value) {
                return Step::fail(
                    std::format("{} stat events, the first {} {}, not {}", stats.size(), stats.empty() ? "" : stats[0].first, stats.empty() ? 0 : stats[0].second, value));
            }
            ctx.note("values", std::format("quest {:08X}, difficulty {}, stat {}", quest->GetFormID(), difficulty, value));
            return Step::pass("four events, each with its payload");
        });

    REBENCH_PROBE("S10", "perk-event", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "a perk the player lacks and the probe adds comes in PerkAdded with the player and the perk; it is removed again",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::BGSPerk* perk = nullptr;
                std::shared_ptr<std::atomic<int>> rank = std::make_shared<std::atomic<int>>(-1);
                std::shared_ptr<void> sink;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                for (auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                    if (perk->data.playable && !perk->data.hidden && player.GetPerkRank(perk) == 0) {
                        state.perk = perk;
                        break;
                    }
                }
                if (!state.perk) {
                    return Step::fail("no perk the player lacks");
                }
                ctx.note("perk", std::format("{:08X} {}", state.perk->GetFormID(), state.perk->GetFullName()));
                state.sink = listen(RE::PerkAdded::GetEventSource(), [rank = state.rank, perk = state.perk](const RE::PerkAdded::Event& event) {
                    if (event.perk == perk && event.adder == RE::PlayerCharacter::GetSingleton()) {
                        *rank = event.rank;
                    }
                });
                player.AddPerk(state.perk);
                return Step::next();
            }
            const bool isLate = ctx.frame() > 240;
            if (*state.rank < 0 && !isLate) {
                return Step::next();
            }
            state.sink.reset();
            player.RemovePerk(state.perk);
            if (*state.rank < 0) {
                return Step::fail("no PerkAdded for the perk");
            }
            return Step::pass(std::format("added with rank {}", state.rank->load()));
        });

    // The player kills a radroach the probe spawned
    REBENCH_PROBE("S10", "actor-kill", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "a radroach the probe spawns and has the player kill comes in ActorKill as the victim, with the player as the killer; the body is deleted",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::ObjectRefHandle handle;
                std::shared_ptr<std::atomic<const RE::Actor*>> killer = std::make_shared<std::atomic<const RE::Actor*>>(nullptr);
                std::shared_ptr<void> sink;
                bool isKilled = false;
                std::uint32_t since = 0;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto finish = [&](Step outcome) {
                state.sink.reset();
                if (reference) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return outcome;
            };
            if (ctx.step() == 0) {
                const auto& bases = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>();
                const auto base = std::ranges::find_if(bases, [](const RE::TESNPC* npc) {
                    const auto* race = npc->GetFormRace();
                    return race && race->formEditorID == "RadRoachRace"sv && !npc->IsUnique() && !npc->IsEssential() && !npc->IsProtected();
                });
                if (base == bases.end()) {
                    return Step::fail("there is no radroach");
                }
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 200.0f;
                position.y += std::cos(player.data.angle.z) * 200.0f;
                position.z += 20.0f;
                state.handle = f4cf::game::placeInWorld(**base, position, 0.0f);
                const auto placed = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the radroach wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                ctx.note("victim", std::format("{:08X} of {:08X}", placed->GetFormID(), (*base)->GetFormID()));
                return Step::next();
            }
            RE::TESObjectREFR* spawned = reference.get();
            auto* victim = spawned ? spawned->As<RE::Actor>() : nullptr;
            if (!victim) {
                return Step::fail("the radroach is gone");
            }
            if (!state.isKilled) {
                if (!victim->Get3D() || !victim->currentProcess) {
                    return ctx.frame() < 600 ? Step::next() : finish(Step::fail("the radroach's 3D never loaded"));
                }
                state.sink = listen(RE::ActorKill::GetEventSource(), [killer = state.killer, victim](const RE::ActorKill::Event& event) {
                    if (event.victim == victim) {
                        *killer = event.killer;
                    }
                });
                victim->KillImpl(&player, 1000.0f, true, false);
                state.isKilled = true;
                state.since = ctx.frame();
                return Step::next();
            }
            if (!state.killer->load()) {
                return ctx.frame() - state.since < 120 ? Step::next() : finish(Step::fail("no ActorKill for the radroach, or one without a killer"));
            }
            if (state.killer->load() != &player) {
                return finish(Step::fail("the killer is " + className(state.killer->load())));
            }
            return finish(Step::pass("the player killed it"));
        });

    namespace
    {
        /**
         * What came while the player changed cells. The loader's threads write it too.
         */
        struct CellChangeEvents
        {
            std::atomic<int> loadingShown = 0;
            std::atomic<int> loadingHidden = 0;
            std::atomic<int> attached = 0;
            std::atomic<int> detached = 0;
            std::atomic<int> cells = 0;
            std::atomic<int> opened = 0;
            std::atomic<int> wrong = 0;
            std::mutex lock;
            std::string archive;
            std::string firstWrong;

            void setWrong(std::string what)
            {
                if (++wrong == 1) {
                    const std::scoped_lock guard(lock);
                    firstWrong = std::move(what);
                }
            }
        };

        /**
         * Takes a file opened in an archive, as long as it lives.
         */
        class ArchiveListener final : public RE::BSTEventSink<RE::BSResource::Archive2::StreamOpenedEvent>
        {
        public:
            explicit ArchiveListener(std::shared_ptr<CellChangeEvents> events)
                : _events(std::move(events))
            {
                RE::BSResource::RegisterArchiveStreamOpenedEventSink(this);
            }

            ArchiveListener(const ArchiveListener&) = delete;
            ArchiveListener& operator=(const ArchiveListener&) = delete;

            ~ArchiveListener() override
            {
                RE::BSResource::UnregisterArchiveStreamOpenedEventSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::BSResource::Archive2::StreamOpenedEvent& event,
                RE::BSTEventSource<RE::BSResource::Archive2::StreamOpenedEvent>*) override
            {
                if (event.streamName.empty() || event.sourceName.empty() || event.sizeInArchive == 0) {
                    _events->setWrong("a stream without a name, an archive or a size");
                }
                if (++_events->opened == 1) {
                    const std::scoped_lock guard(_events->lock);
                    _events->archive = std::format("{} of {}, {} bytes at {}", event.streamName.c_str(), event.sourceName.c_str(), event.sizeInArchive, event.startOffset);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            std::shared_ptr<CellChangeEvents> _events;
        };

        std::vector<std::shared_ptr<void>> listenToCellChange(const std::shared_ptr<CellChangeEvents>& events)
        {
            std::vector<std::shared_ptr<void>> sinks;
            sinks.push_back(listen(RE::LoadingStatusChanged::GetEventSource(), [events](const RE::LoadingStatusChanged::Event& event) {
                ++(event.isLoading ? events->loadingShown : events->loadingHidden);
            }));
            sinks.push_back(listen(RE::TESCellAttachDetachEvent::GetEventSource(), [events](const RE::TESCellAttachDetachEvent& event) {
                const auto count = ++(event.attached ? events->attached : events->detached);
                if (count <= 20 && (!event.reference || !event.reference->IsReference())) {
                    events->setWrong("an attached reference is " + className(event.reference.get()));
                }
            }));
            sinks.push_back(listen(RE::TESCellFullyLoadedEvent::GetEventSource(), [events](const RE::TESCellFullyLoadedEvent& event) {
                ++events->cells;
                if (className(event.cell) != "TESObjectCELL") {
                    events->setWrong("a loaded cell is " + className(event.cell));
                }
            }));
            sinks.push_back(std::make_shared<ArchiveListener>(events));
            return sinks;
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }
    }

    // The player goes to Sanctuary and back to qasmoke
    REBENCH_PROBE("S10", "cell-change", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "CHANGES CELLS: coc SanctuaryExt, then coc qasmoke, where it ends. The loading screen, the references attached and detached, and the cells "
                           "loaded come in their events; a sink for files opened in archives is taken and given back",
        },
        [](Context& ctx) -> Step {
            enum class Phase : std::uint8_t
            {
                There,
                Back,
            };
            struct State
            {
                std::shared_ptr<CellChangeEvents> events = std::make_shared<CellChangeEvents>();
                std::vector<std::shared_ptr<void>> sinks;
                Phase phase = Phase::There;
                int settled = 0;
            };
            constexpr int SETTLING_FRAMES = 60;
            auto& state = ctx.state<State>();
            auto& events = *state.events;
            if (ctx.step() == 0) {
                state.sinks = listenToCellChange(state.events);
                runConsole("coc SanctuaryExt");
                return Step::next();
            }
            // the loading menu has been there and is gone
            const int loads = state.phase == Phase::There ? 1 : 2;
            const bool isThere = events.loadingShown >= loads && events.loadingHidden >= loads && isInWorld();
            state.settled = isThere ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                return Step::next();
            }
            if (state.phase == Phase::There) {
                state.phase = Phase::Back;
                state.settled = 0;
                runConsole("coc qasmoke");
                return Step::next();
            }
            state.sinks.clear();
            ctx.note("loading menu", std::format("{} shown, {} hidden", events.loadingShown.load(), events.loadingHidden.load()));
            ctx.note("references", std::format("{} attached, {} detached", events.attached.load(), events.detached.load()));
            ctx.note("cells loaded", std::to_string(events.cells));
            ctx.note("files opened", std::to_string(events.opened));
            const std::scoped_lock guard(events.lock);
            ctx.note("first file", events.archive);
            if (events.wrong > 0) {
                return Step::fail(std::format("{} wrong payloads, the first: {}", events.wrong.load(), events.firstWrong));
            }
            // no code of the game's sends the archive event, so none is expected
            if (events.attached == 0 || events.detached == 0 || events.cells == 0) {
                return Step::fail("an event didn't come, see the notes");
            }
            return Step::pass(std::format("{} cells, {} files", events.cells.load(), events.opened.load()));
        });

    // The probe saves the game under a name of its own, loads that save and deletes it
    REBENCH_PROBE("S10", "load-game", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own, loaded by the console, comes in TESLoadGameEvent and LoadingStatusChanged; the save is deleted",
        },
        [](Context& ctx) -> Step {
            enum class Phase : std::uint8_t
            {
                Saving,
                Loading,
            };
            struct State
            {
                std::string name;
                std::shared_ptr<std::atomic<int>> loads = std::make_shared<std::atomic<int>>(0);
                std::shared_ptr<CellChangeEvents> events = std::make_shared<CellChangeEvents>();
                std::vector<std::shared_ptr<void>> sinks;
                Phase phase = Phase::Saving;
                int settled = 0;
            };
            constexpr int SETTLING_FRAMES = 60;
            constexpr std::uint32_t SAVING_FRAMES = 1800;
            auto& state = ctx.state<State>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (ctx.step() == 0) {
                state.name = ctx.makeSaveName();
                runConsole(std::format("save \"{}\"", state.name));
                return Step::next();
            }
            if (state.phase == Phase::Saving) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < SETTLING_FRAMES) {
                    return ctx.frame() < SAVING_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                state.sinks = listenToCellChange(state.events);
                state.sinks.push_back(listen(RE::TESLoadGameEvent::GetEventSource(), [loads = state.loads](const RE::TESLoadGameEvent&) {
                    ++*loads;
                }));
                state.phase = Phase::Loading;
                state.settled = 0;
                runConsole(std::format("load \"{}\"", state.name));
                return Step::next();
            }
            const bool isLoaded = *state.loads > 0 && state.events->loadingHidden > 0 && isInWorld();
            state.settled = isLoaded ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                return Step::next();
            }
            state.sinks.clear();
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            ctx.note("events",
                std::format("{} loads, loading menu {} shown and {} hidden, {} cells",
                    state.loads->load(),
                    state.events->loadingShown.load(),
                    state.events->loadingHidden.load(),
                    state.events->cells.load()));
            if (*state.loads != 1) {
                return Step::fail(std::format("{} TESLoadGameEvents for one load", state.loads->load()));
            }
            return Step::pass("the load came in its events");
        });
}
