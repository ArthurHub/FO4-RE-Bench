// Round 25 (R25), events: the named members of what the game sends, each event judged while it is sent, for the session. The
// sinks are registered by the first run; a later run says what they heard, so run it before and after the scenes that send
// events.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/Workshop.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r25_events
{
    namespace
    {
        using namespace d_common;
        using enum RE::ENUM_FORM_ID;

        /**
         * What one sink heard, whatever the event: how many held, how many said nothing of the named member, and why the first
         * that didn't hold is wrong.
         */
        struct Heard
        {
            std::string name;
            std::mutex lock;
            std::uint32_t held = 0;
            std::uint32_t blank = 0;
            std::uint32_t broken = 0;
            std::string sample;
            std::string wrong;
        };

        std::vector<std::unique_ptr<Heard>>& heard()
        {
            static std::vector<std::unique_ptr<Heard>> all;
            return all;
        }

        // A judge's answer for an event whose member of interest is empty, as events may leave it: it proves nothing.
        constexpr std::string_view BLANK = "-";

        /**
         * Why an event isn't what its members say, nothing, or BLANK; and in a_sample what it said.
         */
        template <class Event>
        using Judge = std::string (*)(const Event&, std::string& a_sample);

        template <class Event>
        class Sink final : public RE::BSTEventSink<Event>
        {
        public:
            Sink(Heard& a_heard, const Judge<Event> a_judge)
                : _heard(a_heard),
                  _judge(a_judge)
            {}

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                const std::scoped_lock lock(_heard.lock);
                std::string sample;
                const auto wrong = _judge(a_event, sample);
                if (wrong == BLANK) {
                    ++_heard.blank;
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (wrong.empty()) {
                    ++_heard.held;
                } else if (++_heard.broken == 1) {
                    _heard.wrong = wrong + ": " + sample;
                }
                _heard.sample = std::move(sample);
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            Heard& _heard;
            Judge<Event> _judge;
        };

        /**
         * Hears an event from now on: the sink stays for the session, which is as long as the game sends events.
         */
        template <class Event>
        void hear(const std::string_view a_name, const Judge<Event> a_judge)
        {
            auto& own = *heard().emplace_back(std::make_unique<Heard>());
            own.name = a_name;
            static Sink<Event> sink(own, a_judge);
            Event::GetEventSource()->RegisterSink(&sink);
        }

        std::string say(const RE::TESObjectREFR* a_reference)
        {
            const auto* base = a_reference ? a_reference->GetObjectReference() : nullptr;
            return a_reference ? std::format("{} {:08X} ({})", className(a_reference), a_reference->GetFormID(), base ? className(base) : "no base") : "none";
        }

        bool isActor(const RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            return a_reference && a_reference->IsActor();
        }

        bool isBase(const RE::NiPointer<RE::TESObjectREFR>& a_reference, const std::initializer_list<RE::ENUM_FORM_ID> a_types)
        {
            const auto* base = a_reference ? a_reference->GetObjectReference() : nullptr;
            return base && std::ranges::any_of(a_types, [&](const auto a_type) {
                return base->Is(a_type);
            });
        }

        bool isForm(const std::uint32_t a_id, const std::initializer_list<RE::ENUM_FORM_ID> a_types)
        {
            const auto* form = RE::TESForm::GetFormByID(a_id);
            return form && std::ranges::any_of(a_types, [&](const auto a_type) {
                return form->Is(a_type);
            });
        }

        /**
         * What a trigger's event names: the trigger is no actor, and whoever is in it is a reference.
         */
        template <class Event>
        std::string judgeTrigger(const Event& a_event, std::string& a_sample)
        {
            a_sample = std::format("{} by {}", say(a_event.triggerRef.get()), say(a_event.actionRef.get()));
            return a_event.triggerRef && !isActor(a_event.triggerRef) && a_event.actionRef ? "" : "the trigger is an actor, or one of the two is missing";
        }

        /**
         * A quest stage an event tells the game to set: one the quest has, or 0xFFFF for none.
         */
        std::string judgeStage(const RE::TESQuest* a_quest, const std::uint16_t a_stage)
        {
            if (!a_quest || a_stage == 0xFFFF) {
                return a_quest ? std::string(BLANK) : "no quest";
            }
            const bool has = std::ranges::any_of(a_quest->stages, [&](const auto* a_own) {
                return a_own && a_own->data.index == a_stage;
            });
            return has ? "" : "its quest has no such stage";
        }

        template <class Event>
        std::string judgeScene(const Event& a_event, std::string& a_sample)
        {
            const auto* form = RE::TESForm::GetFormByID(a_event.sceneID);
            const auto* scene = form && form->Is(kSCEN) ? static_cast<const RE::BGSScene*>(form) : nullptr;
            const auto* quest = scene ? scene->parentQuest : nullptr;
            a_sample = std::format("scene {:08X}, stage {}", a_event.sceneID, a_event.questStageID);
            return judgeStage(quest, a_event.questStageID);
        }

        template <class Event>
        std::string judgeCommand(const Event& a_event, std::string& a_sample)
        {
            a_sample = std::format("{} to {}, command {}", say(a_event.sourceRef.get()), say(a_event.targetRef.get()), a_event.commandType);
            return a_event.sourceRef && a_event.commandType >= 0 && a_event.commandType < 32 ? "" : "nobody is commanded, or the command is none";
        }

        template <class Event>
        std::string judgeWorkshop(const Event& a_event, std::string& a_sample)
        {
            a_sample = std::format("{} at {}", say(a_event.item.get()), say(a_event.workshop.get()));
            // a workbench in a cell that was never loaded has no data yet, but is in the engine's list
            const bool isWorkshop = a_event.workshop && std::ranges::any_of(*RE::Workshop::QAllWorkshopsArray(), [&](const auto& each) {
                return each.get() == a_event.workshop;
            });
            return a_event.item && a_event.item != a_event.workshop && isWorkshop ? "" : "the workshop isn't one, or there is no item";
        }

        void hearActors()
        {
            hear<RE::TESExitFurnitureEvent>("TESExitFurnitureEvent", [](const RE::TESExitFurnitureEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{} left by {}", say(e.furnitureRef.get()), say(e.actionRef.get()));
                return !isActor(e.furnitureRef) && isActor(e.actionRef) ? "" : "the furniture is an actor, or its user is none";
            });
            hear<RE::TESDeferredKillEvent>("TESDeferredKillEvent", [](const RE::TESDeferredKillEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{} by {}", say(e.dyingActorRef.get()), say(e.killerActorRef.get()));
                return isActor(e.dyingActorRef) && (!e.killerActorRef || isActor(e.killerActorRef)) ? "" : "one of them is no actor";
            });
            hear<RE::TESLimbCrippleEvent>("TESLimbCrippleEvent", [](const RE::TESLimbCrippleEvent& e, std::string& a_sample) -> std::string {
                const float value = e.actorValue && e.ref ? e.ref->GetActorValue(*e.actorValue) : -1.0F;
                a_sample = std::format("{} at {}, crippled {}, partial {}", e.actorValue ? e.actorValue->GetFormEditorID() : "nothing", value, e.crippled, e.partial);
                if (!isActor(e.ref) || className(e.actorValue) != "ActorValueInfo") {
                    return "no actor or no actor value";
                }
                if (!e.crippled && !e.partial) {
                    return std::string(BLANK);
                }
                return value < 100.0F ? "" : "it is crippled at full condition";
            });
            hear<RE::TESSpellCastEvent>("TESSpellCastEvent", [](const RE::TESSpellCastEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{:08X} by {}", e.spellFormID, say(e.ref.get()));
                return isForm(e.spellFormID, { kSPEL, kENCH, kALCH }) ? "" : "its form ID is no spell's";
            });
            hear<RE::TESCommandModeGiveCommandEvent>("TESCommandModeGiveCommandEvent", &judgeCommand<RE::TESCommandModeGiveCommandEvent>);
            hear<RE::TESCommandModeCompleteCommandEvent>("TESCommandModeCompleteCommandEvent", &judgeCommand<RE::TESCommandModeCompleteCommandEvent>);
            hear<RE::TESResolveNPCTemplatesEvent>("TESResolveNPCTemplatesEvent", [](const RE::TESResolveNPCTemplatesEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{:08X}", e.npcFormID);
                return isForm(e.npcFormID, { kNPC_ }) ? "" : "its form ID is no NPC's";
            });
        }

        void hearObjects()
        {
            hear<RE::TESTriggerEvent>("TESTriggerEvent", &judgeTrigger<RE::TESTriggerEvent>);
            hear<RE::TESTriggerEnterEvent>("TESTriggerEnterEvent", &judgeTrigger<RE::TESTriggerEnterEvent>);
            hear<RE::TESTriggerLeaveEvent>("TESTriggerLeaveEvent", &judgeTrigger<RE::TESTriggerLeaveEvent>);
            hear<RE::TESOpenCloseEvent>("TESOpenCloseEvent", [](const RE::TESOpenCloseEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{} {} by {}", say(e.ref.get()), e.opened ? "opened" : "closed", say(e.activeRef.get()));
                return e.ref && !isActor(e.ref) ? "" : "what opened is an actor or nothing";
            });
            hear<RE::TESGrabReleaseEvent>("TESGrabReleaseEvent", [](const RE::TESGrabReleaseEvent& e, std::string& a_sample) -> std::string {
                // each object's own grabs and releases take turns: two hands or a mod can hold two at once
                static std::map<std::uint32_t, bool> held;
                static std::string order;
                const auto id = e.ref ? e.ref->GetFormID() : 0;
                const bool turned = e.grabbed != std::exchange(held[id], e.grabbed);
                order += std::format("{} {:08X}, ", e.grabbed ? "grab" : "release", id);
                a_sample = std::format("{} grabbed {} (all: {})", say(e.ref.get()), e.grabbed, order);
                return e.ref && turned ? "" : "the same twice in a row for one object, or of nothing";
            });
            hear<RE::TESSellEvent>("TESSellEvent", [](const RE::TESSellEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{:08X} ({}) by {}", e.itemFormID, e.itemUniqueID, say(e.ref.get()));
                const auto* form = RE::TESForm::GetFormByID(e.itemFormID);
                return e.ref && form && form->IsBoundObject() ? "" : "its form ID is no object's";
            });
            hear<RE::HolotapePlayEvent>("HolotapePlayEvent", [](const RE::HolotapePlayEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{:08X} ({}), {} on {}", e.holotapeFormID, e.holotapeUniqueID, say(e.holotapeRef.get()), say(e.terminalRef.get()));
                return isForm(e.holotapeFormID, { kNOTE }) || isBase(e.holotapeRef, { kNOTE }) ? "" : "no holotape";
            });
            hear<RE::TESObjectREFRTranslationEvent>("TESObjectREFRTranslationEvent", [](const RE::TESObjectREFRTranslationEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{} type {}", say(e.ref.get()), e.eventType);
                return e.ref && e.eventType <= 2 ? "" : "of nothing, or no such type";
            });
            hear<RE::Workshop::ItemGrabbedEvent>("Workshop::ItemGrabbedEvent", &judgeWorkshop<RE::Workshop::ItemGrabbedEvent>);
            hear<RE::Workshop::ItemRepairedEvent>("Workshop::ItemRepairedEvent", &judgeWorkshop<RE::Workshop::ItemRepairedEvent>);
        }

        void hearQuests()
        {
            hear<RE::TESSceneEvent>("TESSceneEvent", &judgeScene<RE::TESSceneEvent>);
            hear<RE::TESScenePhaseEvent>("TESScenePhaseEvent", &judgeScene<RE::TESScenePhaseEvent>);
            hear<RE::TESSceneActionEvent>("TESSceneActionEvent", &judgeScene<RE::TESSceneActionEvent>);
            hear<RE::TESTopicInfoEvent>("TESTopicInfoEvent", [](const RE::TESTopicInfoEvent& e, std::string& a_sample) -> std::string {
                const auto* form = RE::TESForm::GetFormByID(e.topicInfoID);
                const auto* info = form && form->Is(kINFO) ? static_cast<const RE::TESTopicInfo*>(form) : nullptr;
                const auto* quest = info && info->parentTopic ? info->parentTopic->ownerQuest : nullptr;
                a_sample = std::format("info {:08X}, stage {}", e.topicInfoID, e.questStageID);
                return judgeStage(quest, e.questStageID);
            });
            hear<RE::TESQuestStartStopEvent>("TESQuestStartStopEvent", [](const RE::TESQuestStartStopEvent& e, std::string& a_sample) -> std::string {
                a_sample = std::format("{:08X} started {}, failed {}", e.formID, e.started, e.failed);
                return isForm(e.formID, { kQUST }) && !(e.started && e.failed) ? "" : "its form ID is no quest's, or it failed as it started";
            });
        }

        Step events(Context& ctx)
        {
            const bool isFirst = heard().empty();
            if (isFirst) {
                hearActors();
                hearObjects();
                hearQuests();
                return Step::skip(std::format("{} sinks listen from now on: run it again after the scenes", heard().size()));
            }
            std::string wrong;
            std::uint32_t seen = 0;
            for (const auto& own : heard()) {
                const std::scoped_lock lock(own->lock);
                ctx.note(own->name,
                    own->broken  ? std::format("WRONG: {} of {}: {}", own->broken, own->held + own->broken, own->wrong)
                    : own->held  ? std::format("ok: {} events, last: {}", own->held, own->sample)
                    : own->blank ? std::format("not judged: {} events, none with the member set", own->blank)
                                 : "none sent");
                seen += own->held > 0 && own->broken == 0 ? 1 : 0;
                if (own->broken) {
                    wrong += std::format("{}: {}; ", own->name, own->wrong);
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} events heard, each as its members say", seen, heard().size())) : Step::skip("none of the events was sent yet");
        }
    }

    REBENCH_PROBE("R25", "names-events", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "sinks on 22 of the game's events, which judge the named members of each event while it is sent: the first run registers them, a later one says what they "
                "heard",
        },
        events);
}
