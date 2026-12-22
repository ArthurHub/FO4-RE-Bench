// The VR: checked sweep, area sources: event sources and singletons no probe proved yet. A source is proven by the
// RTTI of the sinks the game registered with it, or by an event of what the probe did; a singleton by its RTTI.

#include <atomic>
#include <ranges>

#include "REL/Guarded.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_sources
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : "no object";
        }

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
         * of another module, such as another mod's sink or the probe's own.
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
         * The game's sinks in a source that are BSTEventSink of `event` (as the RTTI spells it), and those that are of
         * another event; -1 for a source with an unreadable sink array.
         */
        std::pair<int, int> gameSinks(const void* source, const std::string_view event)
        {
            // BSTEventSource's sinks are private: the array behind the 8 bytes of its lock
            const auto sinks = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(source) + 0x08).value_or(0);
            const auto count = REL::guarded_read<std::uint32_t>(reinterpret_cast<std::uintptr_t>(source) + 0x18).value_or(0);
            if (count > 1000) {
                return { -1, -1 };
            }
            const auto expected = std::format("?$BSTEventSink@{}@", event);
            int own = 0;
            int other = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* sink = reinterpret_cast<const void*>(REL::guarded_read<std::uintptr_t>(sinks + i * sizeof(void*)).value_or(0));
                const auto names = sink ? baseNames(sink) : std::vector<std::string>{};
                if (names.empty()) {
                    continue;
                }
                const bool fits = std::ranges::any_of(names, [&](const std::string& name) {
                    return name.contains(expected);
                });
                ++(fits ? own : other);
            }
            return { own, other };
        }

        /**
         * An item the probe gives the player, and takes away again when it goes.
         */
        class GivenItem
        {
        public:
            GivenItem(RE::TESBoundObject& a_object, const std::uint32_t count)
                : object(a_object)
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

        /**
         * What the script-event probe counts: each event of what it did, by its payload.
         */
        struct Counts
        {
            std::atomic<int> loaded = 0;
            std::atomic<int> equipped = 0;
            std::atomic<int> applied = 0;
            std::atomic<int> perks = 0;
        };

        /**
         * What the script-event probe made and listens to.
         */
        struct ScriptState
        {
            std::shared_ptr<Counts> counts = std::make_shared<Counts>();
            std::vector<std::shared_ptr<void>> sinks;
            std::shared_ptr<GivenItem> weapon;
            std::shared_ptr<GivenItem> stimpak;
            RE::ObjectRefHandle placed;
            RE::TESFormID placedID = 0;
            RE::BGSPerk* perk = nullptr;
            RE::TESBoundObject* heldObject = nullptr;
            bool stimpakAsked = false;
            std::string sinkNotes;
            std::vector<std::string> bySinks;
        };

        /**
         * Takes everything the probe made away again and answers with its outcome.
         */
        Step finishScript(Context& ctx, ScriptState& state, Step outcome)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            state.sinks.clear();
            state.weapon.reset();
            state.stimpak.reset();
            if (state.perk && player.GetPerkRank(state.perk) != 0) {
                player.RemovePerk(state.perk);
            }
            if (const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            if (state.heldObject) {
                if (const auto stacks = f4cf::game::getInventoryStacks(player, *state.heldObject); !stacks.empty()) {
                    f4cf::game::equipStack(player, stacks.front());
                }
            }
            state.placed = {};
            return outcome;
        }

        /**
         * The first step: the sinks of the game in each source, the probe's own listeners, and what causes each event.
         */
        std::optional<std::string> startScript(Context& ctx, ScriptState& state)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const std::tuple<std::string_view, const void*, std::string_view> sources[]{
                { "TESEquipEvent", RE::TESEquipEvent::GetEventSource(), "UTESEquipEvent@@" },
                { "TESHitEvent", RE::TESHitEvent::GetEventSource(), "VTESHitEvent@@" },
                { "TESMagicEffectApplyEvent", RE::TESMagicEffectApplyEvent::GetEventSource(), "UTESMagicEffectApplyEvent@@" },
                { "TESObjectLoadedEvent", RE::TESObjectLoadedEvent::GetEventSource(), "UTESObjectLoadedEvent@@" },
                { "PerkAdded", RE::PerkAdded::GetEventSource(), "UEvent@PerkAdded@@" },
            };
            for (const auto& [name, source, event] : sources) {
                if (!source) {
                    return std::format("{}::GetEventSource() is null", name);
                }
                const auto [own, other] = gameSinks(source, event);
                state.sinkNotes += std::format("{} {}/{}; ", name, own, other);
                if (own < 0 || other > 0) {
                    return std::format("{}'s source has {} sinks of another event (or an unreadable array)", name, other);
                }
                if (own > 0) {
                    state.bySinks.emplace_back(name);
                }
            }

            // TESObjectLoadedEvent: the game sends one only for a reference that TracksLoadEvents (a scripted base or a
            // quest alias), never for a plain stimpak, so the game's own sender sends one for the placed stimpak below:
            // TESObjectREFR_Events::SendObjectLoaded reaches the source through its own call of GetEventSource
            auto counts = state.counts;
            state.sinks.push_back(listen(RE::TESObjectLoadedEvent::GetEventSource(), [counts, id = &state.placedID](const RE::TESObjectLoadedEvent& event) {
                if (event.loaded && *id != 0 && event.formID == *id) {
                    ++counts->loaded;
                }
            }));
            state.sinks.push_back(listen(RE::TESEquipEvent::GetEventSource(), [counts, object = &state.weapon](const RE::TESEquipEvent& event) {
                if (*object && event.equipped && event.actor.get() == RE::PlayerCharacter::GetSingleton() && event.baseObject == (*object)->object.GetFormID()) {
                    ++counts->equipped;
                }
            }));
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            if (!stimpak) {
                return "there is no stimpak";
            }
            state.sinks.push_back(listen(RE::TESMagicEffectApplyEvent::GetEventSource(), [counts, stimpak](const RE::TESMagicEffectApplyEvent& event) {
                if (event.target.get() != RE::PlayerCharacter::GetSingleton()) {
                    return;
                }
                for (const auto* effect : stimpak->listOfEffects) {
                    if (effect && effect->effectSetting && effect->effectSetting->GetFormID() == event.magicEffectFormID) {
                        ++counts->applied;
                        return;
                    }
                }
            }));
            state.sinks.push_back(listen(RE::PerkAdded::GetEventSource(), [counts, perk = &state.perk](const RE::PerkAdded::Event& event) {
                if (*perk && event.perk == *perk && event.adder == RE::PlayerCharacter::GetSingleton()) {
                    ++counts->perks;
                }
            }));

            const auto& location = player.data.location;
            RE::NiPoint3 position{ location.x + std::sin(player.data.angle.z) * 120.0f, location.y + std::cos(player.data.angle.z) * 120.0f, location.z + 40.0f };
            state.placed = f4cf::game::placeInWorld(*stimpak, position, 0.0f);
            const auto reference = state.placed ? state.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return "the stimpak wasn't placed";
            }
            state.placedID = reference->GetFormID();
            ctx.ownRef(state.placedID);

            // the game's sender: (formID, loaded), stored at the event's 0 and 4
            static REL::Relocation<void (*)(std::uint32_t, bool)> sendObjectLoaded{ REL::RelocationID(1022934, 2201668) };
            sendObjectLoaded(state.placedID, true);

            // a weapon the player has none of, equipped
            for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (weapon && player.GetInventoryObjectCount(weapon) == 0) {
                    state.weapon = std::make_shared<GivenItem>(*weapon, 1);
                    break;
                }
            }
            if (!state.weapon) {
                return "no weapon the player has none of";
            }
            auto* held = player.GetEquippedItem(RE::BGSEquipIndex{ 0 }).object;
            state.heldObject = held ? held->As<RE::TESBoundObject>() : nullptr;
            equipFirst(state.weapon->object);

            // a playable perk the player lacks
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (candidate && candidate->data.playable && !candidate->data.hidden && player.GetPerkRank(candidate) == 0) {
                    state.perk = candidate;
                    break;
                }
            }
            if (!state.perk) {
                return "no playable perk the player lacks";
            }
            player.AddPerk(state.perk);
            return std::nullopt;
        }
    }

    // The script events' sources: the game's sinks in each, and the events of what the probe does
    REBENCH_PROBE("Sweep", "script-event-sources", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "TESEquipEvent, TESHitEvent, TESMagicEffectApplyEvent, TESObjectLoadedEvent and PerkAdded: the game's sinks in each source are its "
                           "event's (RTTI), and a placed stimpak's load sent by the game's sender, an equipped weapon, a used stimpak and an added "
                           "perk come in their events; "
                           "TESInitScriptEventSource::GetSingleton is TESInitScriptEvent's source",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<ScriptState>();
            if (ctx.step() == 0) {
                if (RE::TESInitScriptEventSource::GetSingleton() != static_cast<const void*>(RE::TESInitScriptEvent::GetEventSource())) {
                    return Step::fail("TESInitScriptEventSource::GetSingleton isn't TESInitScriptEvent::GetEventSource");
                }
                if (const auto wrong = startScript(ctx, state)) {
                    return finishScript(ctx, state, Step::fail(*wrong));
                }
                ctx.note("game sinks (own/other)", state.sinkNotes);
                return Step::next();
            }
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto& counts = *state.counts;
            // the stimpak is used once the weapon's equip came, so that the two equips don't meet
            if (!state.stimpakAsked && counts.equipped > 0) {
                state.stimpakAsked = true;
                auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
                if (player.GetInventoryObjectCount(stimpak) == 0) {
                    state.stimpak = std::make_shared<GivenItem>(*stimpak, 1);
                    equipFirst(*stimpak);
                } else {
                    ctx.note("stimpak", "the player has some of his own, so none is used");
                }
            }
            const bool usedStimpak = state.stimpak != nullptr;
            const bool done = counts.loaded > 0 && counts.equipped > 0 && counts.perks > 0 && state.stimpakAsked && (counts.applied > 0 || !usedStimpak);
            if (!done && ctx.frame() < 500) {
                return Step::next();
            }
            ctx.note("events",
                std::format("loaded {}, equipped {}, effects applied {}, perks {}", counts.loaded.load(), counts.equipped.load(), counts.applied.load(), counts.perks.load()));
            ctx.note("proven by the game's sinks", state.bySinks.empty() ? "none" : std::ranges::to<std::string>(state.bySinks | std::views::join_with(std::string_view{ ", " })));
            std::string missing;
            if (counts.loaded == 0) {
                missing += " TESObjectLoadedEvent";
            }
            if (counts.equipped == 0) {
                missing += " TESEquipEvent";
            }
            if (counts.applied == 0 && !std::ranges::contains(state.bySinks, std::string("TESMagicEffectApplyEvent"))) {
                missing += " TESMagicEffectApplyEvent";
            }
            if (counts.perks == 0) {
                missing += " PerkAdded";
            }
            if (!std::ranges::contains(state.bySinks, std::string("TESHitEvent"))) {
                missing += " TESHitEvent (no game sink)";
            }
            return finishScript(ctx, state, missing.empty() ? Step::pass() : Step::fail("not proven:" + missing));
        });

    // Singletons whose class the RTTI names
    REBENCH_PROBE("Sweep", "singletons", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "IOManager::GetSingleton is an IOManager by its RTTI",
        },
        [](Context& ctx) -> Step {
            const auto* io = RE::IOManager::GetSingleton();
            ctx.note("IOManager", className(io));
            return className(io) == "IOManager" ? Step::pass() : Step::fail("IOManager::GetSingleton is a " + className(io));
        });
}
