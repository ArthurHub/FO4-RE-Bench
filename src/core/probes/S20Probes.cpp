// Slice S20: the payloads of the game's events. What proves a source is the RTTI of the sinks the game registered with it
// (the script event handlers register on every source they listen to) and, for a global event, the source's own class.
// The combat probe checks a payload against the actor that caused it. Every sink is taken off again when its probe ends.

#include "REL/Guarded.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <atomic>
#include <mutex>
#include <numbers>
#include <ranges>

namespace re_bench::probe
{
    namespace
    {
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
         * An event source with the event as the engine's RTTI spells it, and whether one of the game's script event
         * handlers (registered while a world is loaded) must be among its sinks.
         */
        struct SourceEntry
        {
            std::string_view event;
            const void* source;
            bool hasSink;
        };

        /**
         * Every sink the game registered with each source is a BSTEventSink of that source's event; the sources the
         * script event handlers listen to have one.
         */
        Step checkSources(Context& ctx)
        {
            const SourceEntry entries[]{
                { "UBGSOnPlayerCompanionDismiss@@", RE::BGSOnPlayerCompanionDismiss::GetEventSource(), true },
                { "UBGSOnPlayerCreateRobotEvent@@", RE::BGSOnPlayerCreateRobotEvent::GetEventSource(), true },
                { "UBGSOnPlayerEnterVertibirdEvent@@", RE::BGSOnPlayerEnterVertibirdEvent::GetEventSource(), true },
                { "UBGSOnPlayerFallLongDistances@@", RE::BGSOnPlayerFallLongDistances::GetEventSource(), true },
                { "UBGSOnPlayerFireWeaponEvent@@", RE::BGSOnPlayerFireWeaponEvent::GetEventSource(), true },
                { "UBGSOnPlayerHealTeammateEvent@@", RE::BGSOnPlayerHealTeammateEvent::GetEventSource(), true },
                { "UBGSOnPlayerModArmorWeaponEvent@@", RE::BGSOnPlayerModArmorWeaponEvent::GetEventSource(), true },
                { "UBGSOnPlayerModRobotEvent@@", RE::BGSOnPlayerModRobotEvent::GetEventSource(), true },
                { "UBGSOnPlayerSwimmingEvent@@", RE::BGSOnPlayerSwimmingEvent::GetEventSource(), true },
                { "UBGSOnPlayerUseWorkBenchEvent@@", RE::BGSOnPlayerUseWorkBenchEvent::GetEventSource(), true },
                { "UBGSOnSpeechChallengeAvailable@@", RE::BGSOnSpeechChallengeAvailable::GetEventSource(), true },
                { "UBGSRadiationDamageEvent@@", RE::BGSRadiationDamageEvent::GetEventSource(), true },
                { "UHolotapePlayEvent@@", RE::HolotapePlayEvent::GetEventSource(), true },
                { "UTESActiveEffectApplyRemoveEvent@@", RE::TESActiveEffectApplyRemoveEvent::GetEventSource(), true },
                { "UTESActorLocationChangeEvent@@", RE::TESActorLocationChangeEvent::GetEventSource(), true },
                { "UTESBookReadEvent@@", RE::TESBookReadEvent::GetEventSource(), true },
                { "UTESCellReadyToApplyDecalsEvent@@", RE::TESCellReadyToApplyDecalsEvent::GetEventSource(), false },
                { "UTESCombatEvent@@", RE::TESCombatEvent::GetEventSource(), true },
                { "UTESCommandModeCompleteCommandEvent@@", RE::TESCommandModeCompleteCommandEvent::GetEventSource(), true },
                { "UTESCommandModeEnterEvent@@", RE::TESCommandModeEnterEvent::GetEventSource(), true },
                { "UTESCommandModeExitEvent@@", RE::TESCommandModeExitEvent::GetEventSource(), true },
                { "UTESCommandModeGiveCommandEvent@@", RE::TESCommandModeGiveCommandEvent::GetEventSource(), true },
                { "UTESConsciousnessEvent@@", RE::TESConsciousnessEvent::GetEventSource(), true },
                { "UTESDeferredKillEvent@@", RE::TESDeferredKillEvent::GetEventSource(), true },
                { "UTESDestructionStageChangedEvent@@", RE::TESDestructionStageChangedEvent::GetEventSource(), true },
                { "UTESEnterBleedoutEvent@@", RE::TESEnterBleedoutEvent::GetEventSource(), true },
                { "UTESEscortWaitStartEvent@@", RE::TESEscortWaitStartEvent::GetEventSource(), true },
                { "UTESEscortWaitStopEvent@@", RE::TESEscortWaitStopEvent::GetEventSource(), true },
                { "UTESExitFurnitureEvent@@", RE::TESExitFurnitureEvent::GetEventSource(), true },
                { "UTESFormIDRemapEvent@@", RE::TESFormIDRemapEvent::GetEventSource(), true },
                { "UTESGrabReleaseEvent@@", RE::TESGrabReleaseEvent::GetEventSource(), true },
                { "UTESLimbCrippleEvent@@", RE::TESLimbCrippleEvent::GetEventSource(), true },
                { "UTESLockChangedEvent@@", RE::TESLockChangedEvent::GetEventSource(), true },
                { "UTESObjectREFRTranslationEvent@@", RE::TESObjectREFRTranslationEvent::GetEventSource(), true },
                { "UTESOnPCDialogueTargetEvent@@", RE::TESOnPCDialogueTargetEvent::GetEventSource(), true },
                { "UTESOpenCloseEvent@@", RE::TESOpenCloseEvent::GetEventSource(), true },
                { "UTESPackageEvent@@", RE::TESPackageEvent::GetEventSource(), true },
                { "UTESPerkEntryRunEvent@@", RE::TESPerkEntryRunEvent::GetEventSource(), true },
                { "UTESPickNewIdleEvent@@", RE::TESPickNewIdleEvent::GetEventSource(), false },
                { "UTESPickpocketFailedEvent@@", RE::TESPickpocketFailedEvent::GetEventSource(), true },
                { "UTESQuestInitEvent@@", RE::TESQuestInitEvent::GetEventSource(), true },
                { "UTESQuestStageEvent@@", RE::TESQuestStageEvent::GetEventSource(), true },
                { "UTESQuestStageItemDoneEvent@@", RE::TESQuestStageItemDoneEvent::GetEventSource(), false },
                { "UTESQuestStartStopEvent@@", RE::TESQuestStartStopEvent::GetEventSource(), false },
                { "UTESResetEvent@@", RE::TESResetEvent::GetEventSource(), true },
                { "UTESResolveNPCTemplatesEvent@@", RE::TESResolveNPCTemplatesEvent::GetEventSource(), true },
                { "UTESSceneActionEvent@@", RE::TESSceneActionEvent::GetEventSource(), true },
                { "UTESSceneEvent@@", RE::TESSceneEvent::GetEventSource(), true },
                { "UTESScenePhaseEvent@@", RE::TESScenePhaseEvent::GetEventSource(), true },
                { "UTESSellEvent@@", RE::TESSellEvent::GetEventSource(), true },
                { "UTESSleepStartEvent@@", RE::TESSleepStartEvent::GetEventSource(), true },
                { "UTESSleepStopEvent@@", RE::TESSleepStopEvent::GetEventSource(), true },
                { "UTESSpellCastEvent@@", RE::TESSpellCastEvent::GetEventSource(), true },
                { "UTESTopicInfoEvent@@", RE::TESTopicInfoEvent::GetEventSource(), true },
                { "UTESTriggerEnterEvent@@", RE::TESTriggerEnterEvent::GetEventSource(), true },
                { "UTESTriggerLeaveEvent@@", RE::TESTriggerLeaveEvent::GetEventSource(), true },
                { "UTESWaitStartEvent@@", RE::TESWaitStartEvent::GetEventSource(), true },
                { "UTESWaitStopEvent@@", RE::TESWaitStopEvent::GetEventSource(), true },
                { "UTerminalMenuItemRunEvent@@", RE::TerminalMenuItemRunEvent::GetEventSource(), true },
                { "UWorkshopNPCTransferEvent@@", RE::WorkshopNPCTransferEvent::GetEventSource(), true },
                { "UItemDestroyedEvent@Workshop@@", RE::Workshop::ItemDestroyedEvent::GetEventSource(), true },
                { "UItemGrabbedEvent@Workshop@@", RE::Workshop::ItemGrabbedEvent::GetEventSource(), true },
                { "UItemMovedEvent@Workshop@@", RE::Workshop::ItemMovedEvent::GetEventSource(), true },
                { "UItemPlacedEvent@Workshop@@", RE::Workshop::ItemPlacedEvent::GetEventSource(), true },
                { "UItemRepairedEvent@Workshop@@", RE::Workshop::ItemRepairedEvent::GetEventSource(), true },
                { "UPowerOffEvent@Workshop@@", RE::Workshop::PowerOffEvent::GetEventSource(), true },
                { "UPowerOnEvent@Workshop@@", RE::Workshop::PowerOnEvent::GetEventSource(), true },
                { "UWorkshopModeEvent@Workshop@@", RE::Workshop::WorkshopModeEvent::GetEventSource(), true },
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                { "UBGSOnPlayerInWaterShoulderDepthEvent@@", RE::BGSOnPlayerInWaterShoulderDepthEvent::GetEventSource(), true },
#endif
            };
            std::set<const void*> seen;
            std::string unproven;
            std::string wrong;
            std::size_t proven = 0;
            for (const auto& [event, source, hasSink] : entries) {
                if (!source || !seen.insert(source).second) {
                    return Step::fail(std::format("{}: no source, or another event's", event));
                }
                // BSTEventSource: the sinks' array at 08, its size at 18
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
                return Step::fail("wrong or missing sinks:" + wrong);
            }
            return Step::pass(std::format("{} of {} sources have the game's sinks of their event", proven, std::size(entries)));
        }

        void runConsole(const std::string& command)
        {
            RE::Console::ExecuteCommand(command.c_str());
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        /**
         * What the sinks of a probe saw, from any thread: one line per event, and named counts.
         */
        struct Log
        {
            std::mutex lock;
            std::vector<std::string> lines;
            std::map<std::string, int> counts;

            void add(const std::string& key, std::string line)
            {
                std::scoped_lock guard(lock);
                ++counts[key];
                if (lines.size() < 24) {
                    lines.push_back(key + ": " + std::move(line));
                }
            }

            int count(const std::string& key)
            {
                std::scoped_lock guard(lock);
                return counts[key];
            }

            void note(Context& ctx)
            {
                std::scoped_lock guard(lock);
                for (std::size_t i = 0; i < lines.size(); ++i) {
                    ctx.note(std::format("event {:02}", i), lines[i]);
                }
            }
        };

        /**
         * Who a reference of an event is, as the probe knows them.
         */
        std::string who(const RE::TESObjectREFR* ref, const RE::TESObjectREFR* mine, std::string_view mineName)
        {
            if (!ref) {
                return "null";
            }
            if (ref == mine) {
                return std::string(mineName);
            }
            if (ref == RE::PlayerCharacter::GetSingleton()) {
                return "player";
            }
            return std::format("{:08X}", ref->GetFormID());
        }

        /**
         * The first form of a type from the game's master whose name holds the text (any case), or the first of it.
         */
        RE::TESBoundObject* findBound(RE::ENUM_FORM_ID type, std::string_view text)
        {
            auto& forms = RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(type)];
            RE::TESBoundObject* first = nullptr;
            for (auto* form : forms) {
                if (!form || form->GetFormID() >= 0x01000000) {
                    continue;
                }
                auto* bound = static_cast<RE::TESBoundObject*>(form);
                std::string name(RE::TESFullName::GetFullName(*form));
                std::ranges::transform(name, name.begin(), [](unsigned char c) {
                    return static_cast<char>(std::tolower(c));
                });
                if (name.empty()) {
                    continue;
                }
                first = first ? first : bound;
                if (name.contains(text)) {
                    return bound;
                }
            }
            return first;
        }

        RE::NiPoint3 inFront(float distance)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * distance;
            position.y += std::cos(player.data.angle.z) * distance;
            return position;
        }

        /**
         * Each global source is a BSTGlobalEvent::EventSource of its event, by RTTI.
         */
        Step checkGlobals(Context& ctx)
        {
            const std::pair<const void*, std::string_view> sources[]{
                { RE::BlockPipboyOpeningEvent::GetEventSource(), "?$EventSource@VBlockPipboyOpeningEvent@@@BSTGlobalEvent@@" },
                { RE::CanDisplayNextHUDObjective::GetEventSource(), "?$EventSource@VCanDisplayNextHUDObjective@@@BSTGlobalEvent@@" },
                { RE::CompanionMenuEnabled::GetEventSource(), "?$EventSource@VCompanionMenuEnabled@@@BSTGlobalEvent@@" },
                { RE::ControlsRemappedEvent::GetEventSource(), "?$EventSource@VControlsRemappedEvent@@@BSTGlobalEvent@@" },
                { RE::DisplayFatigueWarningEvent::GetEventSource(), "?$EventSource@VDisplayFatigueWarningEvent@@@BSTGlobalEvent@@" },
                { RE::HUDQuestVaultBoySwfName::GetEventSource(), "?$EventSource@VHUDQuestVaultBoySwfName@@@BSTGlobalEvent@@" },
                { RE::HUDReinitializedEvent::GetEventSource(), "?$EventSource@UHUDReinitializedEvent@@@BSTGlobalEvent@@" },
                { RE::HUDRolloverIsCrime::GetEventSource(), "?$EventSource@UHUDRolloverIsCrime@@@BSTGlobalEvent@@" },
                { RE::HUDTutorialTextEvent::GetEventSource(), "?$EventSource@VHUDTutorialTextEvent@@@BSTGlobalEvent@@" },
                { RE::HasHUDMessagesEvent::GetEventSource(), "?$EventSource@VHasHUDMessagesEvent@@@BSTGlobalEvent@@" },
                { RE::PickRefStateChangedEvent::GetEventSource(), "?$EventSource@UPickRefStateChangedEvent@@@BSTGlobalEvent@@" },
                { RE::QuickContainerStateRequiresUpdate::GetEventSource(), "?$EventSource@VQuickContainerStateRequiresUpdate@@@BSTGlobalEvent@@" },
                { RE::RolloverSuppressedEvent::GetEventSource(), "?$EventSource@VRolloverSuppressedEvent@@@BSTGlobalEvent@@" },
                { RE::ShowingExperienceEvent::GetEventSource(), "?$EventSource@VShowingExperienceEvent@@@BSTGlobalEvent@@" },
                { RE::ShowingFeaturedItemVaultBoyEvent::GetEventSource(), "?$EventSource@VShowingFeaturedItemVaultBoyEvent@@@BSTGlobalEvent@@" },
                { RE::ShowingLongSubtitleEvent::GetEventSource(), "?$EventSource@VShowingLongSubtitleEvent@@@BSTGlobalEvent@@" },
                { RE::ShowingPerkVaultBoyState::GetEventSource(), "?$EventSource@VShowingPerkVaultBoyState@@@BSTGlobalEvent@@" },
                { RE::ShowingVATSCritAnim::GetEventSource(), "?$EventSource@VShowingVATSCritAnim@@@BSTGlobalEvent@@" },
                { RE::ShowingWideSubtitleEvent::GetEventSource(), "?$EventSource@VShowingWideSubtitleEvent@@@BSTGlobalEvent@@" },
                { RE::CurrentRadsDisplayMagnitude::GetEventSource(), "?$EventSource@UCurrentRadsDisplayMagnitude@@@BSTGlobalEvent@@" },
                { RE::CurrentRadsPercentOfLethal::GetEventSource(), "?$EventSource@UCurrentRadsPercentOfLethal@@@BSTGlobalEvent@@" },
                { RE::ObjectivesInWayOfXP::GetEventSource(), "?$EventSource@VObjectivesInWayOfXP@@@BSTGlobalEvent@@" },
                { RE::HUDCommmandModeEvent::GetEventSource(), "?$EventSource@UHUDCommmandModeEvent@@@BSTGlobalEvent@@" },
                { RE::InventoryUpdateEvent::GetEventSource(), "?$EventSource@VInventoryUpdateEvent@@@BSTGlobalEvent@@" },
                { RE::SaveLoadMessageTypeEvent::GetEventSource(), "?$EventSource@VSaveLoadMessageTypeEvent@@@BSTGlobalEvent@@" },
                { RE::HUDExperienceUpdateEvent::GetEventSource(), "?$EventSource@VHUDExperienceUpdateEvent@@@BSTGlobalEvent@@" },
                { RE::BGSAppPausedEvent::GetEventSource(), "?$EventSource@UBGSAppPausedEvent@@@BSTGlobalEvent@@" },
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
                { RE::PrimaryHUDRolloverIsCrime::GetEventSource(), "?$EventSource@UPrimaryHUDRolloverIsCrime@@@BSTGlobalEvent@@" },
                { RE::SecondaryHUDRolloverIsCrime::GetEventSource(), "?$EventSource@USecondaryHUDRolloverIsCrime@@@BSTGlobalEvent@@" },
                { RE::VATSAllowCriticalEvent::GetEventSource(), "?$EventSource@UVATSAllowCriticalEvent@@@BSTGlobalEvent@@" },
#endif
            };
            std::string wrong;
            std::size_t made = 0;
            for (const auto& [source, name] : sources) {
                // the game's own class, or (GetEventSource made it before the game's first event) the RE:: one of the mod's;
                // the class key (U struct, V class) is the game's, which CL needn't follow
                const auto rtti = re::rttiName(source);
                const auto event = name.substr(15, name.find("@@@") - 15);
                bool fits = false;
                for (const char key : { 'U', 'V' }) {
                    fits |= rtti && (rtti->decorated.contains(std::format("?$EventSource@{}{}@@@BSTGlobalEvent@@", key, event)) ||
                                        rtti->decorated.contains(std::format("?$EventSource@{}{}@RE@@@BSTGlobalEvent@RE@@", key, event)));
                }
                if (rtti && rtti->decorated.contains("@RE@@")) {
                    ++made;
                }
                if (!fits) {
                    wrong += std::format(" {} is {};", name, rtti ? rtti->decorated : "no object");
                }
            }
            ctx.note("made by GetEventSource", std::to_string(made));
            return wrong.empty() ? Step::pass(std::format("{} sources", std::size(sources))) : Step::fail(wrong);
        }
    }

    REBENCH_PROBE("S20", "tes-sources", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "every sink the game has in each new event's source is a BSTEventSink of that event, by RTTI; the script event handlers' sources have theirs",
        },
        checkSources);

    // The sources that are BSTGlobalEvent singletons are of their event's class, by RTTI. GetEventSource makes one the
    // game hasn't made yet, as the game does at its first event.
    REBENCH_PROBE("S20", "global-sources", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "each new global event source is a BSTGlobalEvent::EventSource of its event, by RTTI",
        },
        checkGlobals);

    // A radroach the probe spawns fights the player: TESCombatEvent names both, in combat; TESPackageEvent names the
    // radroach with a package's form ID. The radroach is killed and deleted.
    REBENCH_PROBE("S20", "combat-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "a spawned radroach that detects the player and is set on him sends TESCombatEvent with both actors and the combat state, and TESPackageEvent with a "
                           "package's form ID; knocked "
                           "out and woken by the console, TESConsciousnessEvent names it; the radroach is killed and deleted",
        },
        [](Context& ctx) -> Step {
            struct Seen
            {
                std::mutex lock;
                std::vector<std::string> combat;
                std::vector<std::string> packages;
                std::vector<std::string> conscious;
                bool combatOk = false;
                bool packageOk = false;
            };
            struct State
            {
                RE::ObjectRefHandle handle;
                std::shared_ptr<Seen> seen = std::make_shared<Seen>();
                std::vector<std::shared_ptr<void>> sinks;
                std::uint32_t since = 0;
                std::uint32_t asked = 0;
                std::uint32_t knocked = 0;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto finish = [&](Step outcome) {
                state.sinks.clear();
                if (reference) {
                    if (auto* actor = reference->template As<RE::Actor>()) {
                        actor->KillImpl(&player, 1000.0f, true, false);
                    }
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                std::scoped_lock guard(state.seen->lock);
                ctx.note("combat events", state.seen->combat.empty() ? "none" : state.seen->combat.front());
                for (std::size_t i = 0; i < state.seen->conscious.size() && i < 4; ++i) {
                    ctx.note(std::format("consciousness event {}", i), state.seen->conscious[i]);
                }
                ctx.note("package events", std::format("{}{}", state.seen->packages.size(), state.seen->packages.empty() ? "" : ", first " + state.seen->packages.front()));
                return outcome;
            };
            if (ctx.step() == 0) {
                const auto& bases = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>();
                const auto base = std::ranges::find_if(bases, [](const RE::TESNPC* npc) {
                    const auto* race = npc->GetFormRace();
                    return race && race->formEditorID == std::string_view("RadRoachRace") && !npc->IsUnique() && !npc->IsEssential() && !npc->IsProtected();
                });
                if (base == bases.end()) {
                    return Step::fail("there is no radroach");
                }
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 300.0f;
                position.y += std::cos(player.data.angle.z) * 300.0f;
                position.z += 20.0f;
                // facing the player, so that it can see him
                state.handle = f4cf::game::placeInWorld(**base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto placed = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the radroach wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                const RE::TESObjectREFR* roach = placed.get();
                const RE::TESObjectREFR* self = &player;
                state.sinks.push_back(listen(RE::TESCombatEvent::GetEventSource(), [seen = state.seen, roach, self](const RE::TESCombatEvent& event) {
                    const auto* a = event.actor.get();
                    const auto* b = event.target.get();
                    if (a != roach && b != roach) {
                        return;
                    }
                    std::scoped_lock guard(seen->lock);
                    seen->combat.push_back(std::format("actor is the {}, target is the {}, state {}",
                        a == roach  ? "radroach"
                        : a == self ? "player"
                                    : "other",
                        b == roach  ? "radroach"
                        : b == self ? "player"
                                    : "other",
                        std::to_underlying(event.combatState.get())));
                    seen->combatOk |= ((a == roach && b == self) || (a == self && b == roach)) && event.combatState.get() == RE::ACTOR_COMBAT_STATE::kCombat;
                }));
                state.sinks.push_back(listen(RE::TESPackageEvent::GetEventSource(), [seen = state.seen, roach](const RE::TESPackageEvent& event) {
                    if (event.ref.get() != roach) {
                        return;
                    }
                    const auto* form = RE::TESForm::GetFormByID(event.packageID);
                    std::scoped_lock guard(seen->lock);
                    seen->packages.push_back(std::format("{:08X} type {}", event.packageID, event.type.underlying()));
                    seen->packageOk |= form && form->GetFormType() == RE::ENUM_FORM_ID::kPACK;
                }));
                state.sinks.push_back(listen(RE::TESConsciousnessEvent::GetEventSource(), [seen = state.seen, roach](const RE::TESConsciousnessEvent& event) {
                    if (event.ref.get() == roach) {
                        std::scoped_lock guard(seen->lock);
                        seen->conscious.push_back(std::format("ref is the radroach, unconscious {}", event.unconscious));
                    }
                }));
                return Step::next();
            }
            auto* roach = reference ? reference->template As<RE::Actor>() : nullptr;
            if (!roach) {
                return finish(Step::fail("the radroach is gone"));
            }
            if (!state.since) {
                if (!roach->Get3D() || !roach->currentProcess || !roach->currentProcess->middleHigh) {
                    return ctx.frame() < 600 ? Step::next() : finish(Step::fail("the radroach's 3D or its AI process never came up"));
                }
                state.since = ctx.frame();
            }
            bool ok = false;
            {
                std::scoped_lock guard(state.seen->lock);
                ok = state.seen->combatOk && state.seen->packageOk;
            }
            if (!ok) {
                // the engine refuses while the radroach is still getting up, so it is asked again each second or so; one that
                // is in combat with the player already ignores the call. A controller whose group hasn't detected its target
                // starts by searching for it (kSearching), so the radroach is made to detect the player first
                constexpr std::uint32_t AGAIN = 90;
                constexpr std::uint32_t WAIT = 1200;
                if (const auto waited = ctx.frame() - state.since; waited < WAIT) {
                    if (waited % AGAIN == 0) {
                        roach->ForceDetect(&player, true, 30.0f);
                        const bool answer = roach->StartCombat(&player);
                        ctx.note("StartCombat asked", std::format("{} times, the last answer {}", ++state.asked, answer));
                    }
                    return Step::next();
                }
                return finish(Step::fail(std::format("no combat event with both actors in combat, or no package event with a package's form ID; life state {}, in combat {}",
                    static_cast<std::uint32_t>(roach->lifeState),
                    roach->IsInCombat())));
            }
            // knocked out by the console, then woken: TESConsciousnessEvent names the radroach each time
            if (!state.knocked) {
                runConsole(std::format("{:08X}.setunconscious 1", roach->GetFormID()));
                state.knocked = ctx.frame();
                return Step::next();
            }
            if (ctx.frame() - state.knocked == 60) {
                runConsole(std::format("{:08X}.setunconscious 0", roach->GetFormID()));
            }
            if (ctx.frame() - state.knocked < 120) {
                return Step::next();
            }
            std::size_t conscious = 0;
            {
                std::scoped_lock guard(state.seen->lock);
                conscious = state.seen->conscious.size();
            }
            return finish(conscious > 0 ? Step::pass() : Step::fail("no TESConsciousnessEvent for the radroach"));
        });

    // A door the probe places is locked and unlocked by the console, then opened and closed by the player: the lock
    // events name the door; the open/close events name the door and the player, with the flag; the door is deleted.
    REBENCH_PROBE("S20", "door-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "a placed door locked, unlocked, opened and closed: TESLockChangedEvent names it, TESOpenCloseEvent names it and the player; each field is noted; the "
                           "door is deleted",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::ObjectRefHandle handle;
                std::shared_ptr<Log> log = std::make_shared<Log>();
                std::vector<std::shared_ptr<void>> sinks;
                std::uint32_t since = 0;
                int phase = 0;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto door = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            const auto finish = [&](Step outcome) {
                state.sinks.clear();
                state.log->note(ctx);
                if (door) {
                    ctx.destroyRef(door->GetFormID(), [&] {
                        f4cf::game::deleteReference(*door);
                    });
                }
                return outcome;
            };
            if (ctx.step() == 0) {
                auto* base = findBound(RE::ENUM_FORM_ID::kDOOR, "door");
                if (!base) {
                    return Step::fail("there is no door");
                }
                state.handle = f4cf::game::placeInWorld(*base, inFront(250.0f), player.data.angle.z);
                const auto placed = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the door wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                ctx.note("door", std::format("{:08X} of {:08X} {}", placed->GetFormID(), base->GetFormID(), RE::TESFullName::GetFullName(*base)));
                const RE::TESObjectREFR* mine = placed.get();
                state.sinks.push_back(listen(RE::TESLockChangedEvent::GetEventSource(), [log = state.log, mine](const RE::TESLockChangedEvent& event) {
                    if (event.ref.get() == mine) {
                        log->add("lock", "ref is the door");
                    }
                }));
                state.sinks.push_back(listen(RE::TESOpenCloseEvent::GetEventSource(), [log = state.log, mine](const RE::TESOpenCloseEvent& event) {
                    if (event.ref.get() == mine || event.activeRef.get() == mine) {
                        log->add("openclose",
                            std::format("ref {}, activeRef {}, opened {}", who(event.ref.get(), mine, "door"), who(event.activeRef.get(), mine, "door"), event.opened));
                        if (event.ref.get() == mine && event.activeRef.get() == RE::PlayerCharacter::GetSingleton()) {
                            log->add("openclose-door-player", "");
                        } else if (event.activeRef.get() == mine && event.ref.get() == RE::PlayerCharacter::GetSingleton()) {
                            log->add("openclose-player-door", "");
                        }
                    }
                }));
                state.sinks.push_back(listen(RE::TESObjectREFRTranslationEvent::GetEventSource(), [log = state.log, mine](const RE::TESObjectREFRTranslationEvent& event) {
                    if (event.ref.get() == mine) {
                        log->add("translation", std::format("ref is the door, eventType {}", event.eventType));
                    }
                }));
                return Step::next();
            }
            if (!door) {
                return finish(Step::fail("the door is gone"));
            }
            const auto id = door->GetFormID();
            const auto waited = ctx.frame() - state.since;
            switch (state.phase) {
            case 0:
                if (!door->Get3D()) {
                    return ctx.frame() < 300 ? Step::next() : finish(Step::fail("the door's 3D never loaded"));
                }
                runConsole(std::format("{:08X}.lock 25", id));
                break;
            case 1:
                runConsole(std::format("{:08X}.unlock", id));
                break;
            case 2:
            case 3:
                if (waited < 120) {
                    return Step::next();
                }
                door->ActivateRef(&player, nullptr, 1, false, false, false);
                break;
            default:
                if (waited < 120) {
                    return Step::next();
                }
                ctx.note("locks", std::to_string(state.log->count("lock")));
                if (state.log->count("lock") < 2 || state.log->count("openclose") < 1) {
                    return finish(Step::fail("no two lock events for the door, or no open/close event for it"));
                }
                return finish(Step::pass(std::format("{} open/close events", state.log->count("openclose"))));
            }
            ++state.phase;
            state.since = ctx.frame();
            return Step::next();
        });

    // The player picks up a book the probe places: TESBookReadEvent comes with its fields noted (and BooksRead as the
    // independent sign of a read); the book is removed from the inventory again.
    REBENCH_PROBE("S20", "book-read", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 600,
            .description =
                "the player picks up a placed magazine or book: TESBookReadEvent's fields are noted against the book and the player; any book menu is closed and the book removed",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::ObjectRefHandle handle;
                RE::TESBoundObject* base = nullptr;
                std::shared_ptr<Log> log = std::make_shared<Log>();
                std::vector<std::shared_ptr<void>> sinks;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto finish = [&](Step outcome) {
                state.sinks.clear();
                state.log->note(ctx);
                RE::UIMessageQueue::GetSingleton()->AddMessage("BookMenu", RE::UI_MESSAGE_TYPE::kHide);
                RE::UIMessageQueue::GetSingleton()->AddMessage("ExamineMenu", RE::UI_MESSAGE_TYPE::kHide);
                if (state.base) {
                    for (const auto& stack : std::views::reverse(f4cf::game::getInventoryStacks(player, *state.base))) {
                        f4cf::game::removeStack(player, stack);
                    }
                }
                if (const auto book = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>(); book && book->GetParentCell()) {
                    ctx.destroyRef(book->GetFormID(), [&] {
                        f4cf::game::deleteReference(*book);
                    });
                }
                return outcome;
            };
            if (ctx.step() == 0) {
                state.base = findBound(RE::ENUM_FORM_ID::kBOOK, "magazine");
                if (!state.base) {
                    return Step::fail("there is no book");
                }
                auto position = inFront(80.0f);
                position.z += 40.0f;
                state.handle = f4cf::game::placeInWorld(*state.base, position, 0.0f);
                const auto placed = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the book wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                ctx.note("book", std::format("{:08X} of {:08X} {}", placed->GetFormID(), state.base->GetFormID(), RE::TESFullName::GetFullName(*state.base)));
                const RE::TESObjectREFR* mine = placed.get();
                const auto baseID = state.base->GetFormID();
                state.sinks.push_back(listen(RE::TESBookReadEvent::GetEventSource(), [log = state.log, mine](const RE::TESBookReadEvent& event) {
                    log->add("bookread", std::format("ref {}, owner {:08X}, unique ID {}", who(event.ref.get(), mine, "the book"), event.ownerID, event.uniqueID));
                    // a book read in the world names its reference; one the pick-up put in the player's inventory first (a
                    // magazine) names the player as its unique ID's owner, with that ID
                    const bool owned = event.ownerID == RE::PlayerCharacter::GetSingleton()->GetFormID() && event.uniqueID != 0;
                    if ((event.ref.get() == mine && event.ownerID == 0 && event.uniqueID == 0) || owned) {
                        log->add("bookread-ref", "");
                    }
                }));
                state.sinks.push_back(listen<RE::InventoryUpdateEvent>(RE::InventoryUpdateEvent::GetEventSource(), [log = state.log](const RE::InventoryUpdateEvent& event) {
                    if (event.optionalValue.has_value()) {
                        const auto handle = *event.optionalValue;
                        log->add("inventoryupdate", handle.get().get() == RE::PlayerCharacter::GetSingleton() ? "the player's handle" : "another handle");
                    }
                }));
                state.sinks.push_back(listen(RE::BooksRead::GetEventSource(), [log = state.log, baseID](const RE::BooksRead::Event& event) {
                    log->add("booksread", event.book && event.book->GetFormID() == baseID ? "the book" : "another book");
                }));
                return Step::next();
            }
            const auto book = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (ctx.step() == 1) {
                if (!book || !book->Get3D()) {
                    return ctx.frame() < 300 ? Step::next() : finish(Step::fail("the book's 3D never loaded"));
                }
                book->ActivateRef(&player, nullptr, 1, false, false, false);
                return Step::next();
            }
            // on 1.11.240 a magazine picked up opens ExamineMenu, which pauses the game: the probe closes it
            if (RE::UI::GetSingleton()->GetMenuOpen("ExamineMenu")) {
                RE::UIMessageQueue::GetSingleton()->AddMessage("ExamineMenu", RE::UI_MESSAGE_TYPE::kHide);
                ctx.note("closed ExamineMenu at step", std::to_string(ctx.step()));
            }
            if (state.log->count("bookread") == 0) {
                // an activation can come to nothing (once in a run on VR): the player tries again while the book lies there
                if (ctx.step() % 60 == 0 && book && book->GetParentCell() && book->Get3D()) {
                    ctx.note("activated again at step", std::to_string(ctx.step()));
                    book->ActivateRef(&player, nullptr, 1, false, false, false);
                }
                return ctx.step() < 200 ? Step::next()
                                        : finish(Step::fail(std::format("no TESBookReadEvent after the pick-up; the book is {}",
                                              book && book->GetParentCell() ? "still in the world" : "gone from the world")));
            }
            return finish(state.log->count("bookread-ref") ? Step::pass() : Step::fail("TESBookReadEvent names neither the book's reference alone nor the player as its owner"));
        });

    // A quest of the master that isn't running and has no aliases is started and stopped by the console: the quest
    // events carry its form ID, each noted with the other fields.
    REBENCH_PROBE("S20", "quest-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "STARTS AND STOPS A QUEST: startquest/stopquest on a quest without aliases; TESQuestStartStopEvent, TESQuestInitEvent, TESQuestStageEvent and "
                           "TESQuestStageItemDoneEvent are noted; one carries the quest's form ID",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::TESQuest* quest = nullptr;
                std::shared_ptr<Log> log = std::make_shared<Log>();
                std::vector<std::shared_ptr<void>> sinks;
                std::uint32_t since = 0;
                bool stopped = false;
            };
            auto& state = ctx.state<State>();
            const auto finish = [&](Step outcome) {
                state.sinks.clear();
                state.log->note(ctx);
                return outcome;
            };
            if (ctx.step() == 0) {
                for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                    if (quest && quest->GetFormID() < 0x01000000 && quest->aliases.empty() && quest->eventID == 0xFFFFFFFF && !quest->GetActive() && quest->GetFormID() != 0) {
                        state.quest = quest;
                        break;
                    }
                }
                if (!state.quest) {
                    return Step::fail("no quest without aliases that isn't running and that the console starts (no story event)");
                }
                const auto id = state.quest->GetFormID();
                ctx.note("quest", std::format("{:08X}", id));
                const auto mark = [id](std::uint32_t value) {
                    return value == id ? std::string(" (the quest)") : std::string();
                };
                state.sinks.push_back(listen(RE::TESQuestStartStopEvent::GetEventSource(), [log = state.log, mark, id](const RE::TESQuestStartStopEvent& event) {
                    log->add(event.formID == id ? "startstop-quest" : "startstop",
                        std::format("formID {:08X}{}, started {}, failed {}", event.formID, mark(event.formID), event.started, event.failed));
                }));
                state.sinks.push_back(listen(RE::TESQuestInitEvent::GetEventSource(), [log = state.log, mark](const RE::TESQuestInitEvent& event) {
                    log->add("init", std::format("formID {:08X}{}", event.formID, mark(event.formID)));
                }));
                state.sinks.push_back(listen(RE::TESQuestStageEvent::GetEventSource(), [log = state.log, mark](const RE::TESQuestStageEvent& event) {
                    log->add("stage", std::format("formID {:08X}{}, stage {}, 0E {}", event.formID, mark(event.formID), event.stage, event.item));
                }));
                state.sinks.push_back(listen(RE::TESQuestStageItemDoneEvent::GetEventSource(), [log = state.log, mark](const RE::TESQuestStageItemDoneEvent& event) {
                    log->add("stageitemdone", std::format("formID {:08X}{}, stage {}, 06 {}", event.formID, mark(event.formID), event.stage, event.item));
                }));
                runConsole(std::format("startquest {:08X}", id));
                state.since = ctx.frame();
                return Step::next();
            }
            const auto waited = ctx.frame() - state.since;
            if (waited < 180) {
                return Step::next();
            }
            if (!state.stopped) {
                ctx.note("running after startquest", state.quest->GetActive() ? "yes" : "no");
                runConsole(std::format("stopquest {:08X}", state.quest->GetFormID()));
                state.stopped = true;
                state.since = ctx.frame();
                return Step::next();
            }
            return finish(state.log->count("startstop-quest") ? Step::pass(std::format("{} start/stop events of the quest", state.log->count("startstop-quest")))
                                                              : Step::fail("no TESQuestStartStopEvent with the quest's form ID"));
        });

    // The player goes to Sanctuary and back to qasmoke: TESActorLocationChangeEvent names the player and the location
    // the player is in after the move; the cells ready for decals are cells
    REBENCH_PROBE("S20", "cell-events", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "CHANGES CELLS: coc SanctuaryExt, then coc qasmoke. TESActorLocationChangeEvent of the player is noted against the player's location after each move; "
                           "TESCellReadyToApplyDecalsEvent's cells are TESObjectCELLs",
        },
        [](Context& ctx) -> Step {
            struct Moves
            {
                std::mutex lock;
                std::vector<std::pair<const RE::BGSLocation*, const RE::BGSLocation*>> player;
                std::atomic<int> cells = 0;
                std::atomic<int> wrongCells = 0;
            };
            struct State
            {
                std::shared_ptr<Moves> moves = std::make_shared<Moves>();
                std::vector<std::shared_ptr<void>> sinks;
                int phase = 0;
                int settled = 0;
                const RE::BGSLocation* there = nullptr;
            };
            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                state.sinks.push_back(listen(RE::TESActorLocationChangeEvent::GetEventSource(), [moves = state.moves](const RE::TESActorLocationChangeEvent& event) {
                    if (event.ref.get() == RE::PlayerCharacter::GetSingleton()) {
                        std::scoped_lock guard(moves->lock);
                        moves->player.emplace_back(event.oldLoc, event.newLoc);
                    }
                }));
                state.sinks.push_back(listen(RE::TESCellReadyToApplyDecalsEvent::GetEventSource(), [moves = state.moves](const RE::TESCellReadyToApplyDecalsEvent& event) {
                    ++moves->cells;
                    const auto rtti = re::rttiName(event.cell);
                    if (!rtti || rtti->name != "TESObjectCELL") {
                        ++moves->wrongCells;
                    }
                }));
                runConsole("coc SanctuaryExt");
                return Step::next();
            }
            state.settled = isInWorld() && ctx.step() > 30 ? state.settled + 1 : 0;
            if (state.settled < 90) {
                return ctx.step() < 11000 ? Step::next() : Step::fail("the player never settled in a cell");
            }
            if (state.phase == 0) {
                state.there = RE::PlayerCharacter::GetSingleton()->GetCurrentLocation();
                state.phase = 1;
                state.settled = 0;
                runConsole("coc qasmoke");
                return Step::next();
            }
            state.sinks.clear();
            const auto name = [](const RE::BGSLocation* location) {
                return location ? std::format("{:08X}", location->GetFormID()) : std::string("null");
            };
            std::scoped_lock guard(state.moves->lock);
            bool toThere = false;
            for (std::size_t i = 0; i < state.moves->player.size() && i < 8; ++i) {
                const auto& [a, b] = state.moves->player[i];
                ctx.note(std::format("player move {}", i), std::format("old {}, new {}", name(a), name(b)));
                if (state.there && (a == state.there || b == state.there)) {
                    ctx.note("Sanctuary's location is at", b == state.there ? "newLoc" : "oldLoc");
                    toThere = true;
                }
            }
            ctx.note("Sanctuary's location", name(state.there));
            ctx.note("cells ready for decals", std::format("{}, {} not cells", state.moves->cells.load(), state.moves->wrongCells.load()));
            if (state.moves->wrongCells > 0) {
                return Step::fail("a cell of TESCellReadyToApplyDecalsEvent isn't a TESObjectCELL");
            }
            return toThere ? Step::pass() : Step::fail("no location change of the player with Sanctuary's location in it");
        });

    // The console gives the player 25 experience points: HUDExperienceUpdateEvent's value has the player's level and
    // the 25 points added
    REBENCH_PROBE("S20", "xp-event", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "player.modav experience 25: HUDExperienceUpdateEvent carries the player's level and 25 points added; each field is noted",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                std::shared_ptr<Log> log = std::make_shared<Log>();
                std::vector<std::shared_ptr<void>> sinks;
                std::uint32_t level = 0;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                state.level = player.GetLevel();
                state.sinks.push_back(listen<RE::HUDExperienceUpdateEvent>(RE::HUDExperienceUpdateEvent::GetEventSource(),
                    [log = state.log, level = state.level](const RE::HUDExperienceUpdateEvent& event) {
                        if (!event.optionalValue.has_value()) {
                            log->add("xp", "no value");
                            return;
                        }
                        const auto& value = *event.optionalValue;
                        log->add("xp",
                            std::format("level {}, initial {}, added {}, synced {}",
                                value.playerLevel,
                                value.initialExperiencePoints,
                                value.experiencePointsAdded,
                                value.syncedXP));
                        if (value.playerLevel == level && std::abs(value.experiencePointsAdded - 25.0f) < 0.01f) {
                            log->add("xp-ok", "");
                        }
                    }));
                runConsole("player.modav experience 25");
                return Step::next();
            }
            if (!state.log->count("xp-ok") && ctx.step() < 240) {
                return Step::next();
            }
            state.sinks.clear();
            state.log->note(ctx);
            ctx.note("player's level", std::to_string(state.level));
            return state.log->count("xp-ok") ? Step::pass() : Step::fail("no HUDExperienceUpdateEvent with the player's level and 25 points added");
        });
}
