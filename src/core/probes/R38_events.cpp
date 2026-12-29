// Probes of the functions that send an event: a sink of the probe's own takes each field, and every argument has a value of its own.

#include <cstdint>
#include <format>
#include <string>
#include <tuple>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_events
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::placeSettler;
        using d_common::removeSettler;
        using Reference = RE::NiPointer<RE::TESObjectREFR>;

        // form IDs nothing has, so that no script's handler finds a form to act on
        constexpr RE::TESFormID NO_FORM = 0x00FFFFF1;
        constexpr RE::TESFormID NO_FORM_EITHER = 0x00FFFFF3;

        struct Hit
        {
            const void* target;
            const void* cause;
            std::string material;
            RE::TESFormID source;
            RE::TESFormID projectile;
            bool usesHitData;
            std::uint32_t aggressorHandle;
            std::uint32_t targetHandle;
            float damage;
            const void* weapon;
        };

        /**
         * Both senders of a hit. An address of another sender leaves the sink empty; two arguments in the wrong order show in the fields,
         * as no two arguments have the same value.
         */
        void judgeHits(Tally& a_tally, const Reference& a_target, const Reference& a_cause, RE::TESObjectWEAP& a_weapon)
        {
            const std::string binding = "TESObjectREFR_Events::SendHit";
            Sink<RE::TESHitEvent, Hit> sink(RE::TESHitEvent::GetEventSource(), [](const RE::TESHitEvent& a_event) {
                return Hit{ a_event.target.get(),
                    a_event.cause.get(),
                    a_event.material.c_str(),
                    a_event.sourceFormID,
                    a_event.projectileFormID,
                    a_event.usesHitData,
                    a_event.hitData.aggressor.native_handle(),
                    a_event.hitData.target.native_handle(),
                    a_event.hitData.healthDamage,
                    a_event.hitData.weapon.object };
            });
            const RE::BSFixedString material("REBenchHit");
            RE::TESObjectREFR_Events::SendHit(a_target, a_cause, NO_FORM, NO_FORM_EITHER, material);
            auto events = sink.events();
            // no event: the address is another function's; an actor or a form ID in the other's place: the order is wrong
            a_tally.check(binding,
                events.size() == 1 && events[0].target == a_target.get() && events[0].cause == a_cause.get() && events[0].source == NO_FORM &&
                    events[0].projectile == NO_FORM_EITHER && events[0].material == "REBenchHit" && !events[0].usesHitData,
                [&] {
                    return events.empty()
                               ? "no event"
                               : std::format("{} events, source {:X}, projectile {:X}, material {}", events.size(), events[0].source, events[0].projectile, events[0].material);
                });

            auto* aggressor = a_cause->As<RE::Actor>();
            auto* target = a_target->As<RE::Actor>();
            RE::ScopedHitData hit;
            hit->InitializeHitData(aggressor, target, { &a_weapon, nullptr }, RE::BGSEquipIndex{ 0 }, false);
            hit->healthDamage = 12.75F;
            RE::TESObjectREFR_Events::SendHit(*hit);
            events = sink.events();
            // the event of the other sender has usesHitData false and none of the hit; a copy at another offset has another damage
            a_tally.check(binding,
                events.size() == 2 && events[1].usesHitData && events[1].aggressorHandle == hit->aggressor.native_handle() &&
                    events[1].targetHandle == hit->target.native_handle() && events[1].aggressorHandle != events[1].targetHandle && fEqual(events[1].damage, 12.75F) &&
                    events[1].weapon == &a_weapon,
                [&] {
                    return events.size() < 2 ? "no event" : std::format("{} events, with hit data {}, damage {}", events.size(), events[1].usesHitData, events[1].damage);
                });
        }

        /**
         * The senders for a book, a command and a line of dialogue, each to a sink of its own event.
         */
        void judgeOthers(Tally& a_tally, Reference& a_one, Reference& a_other)
        {
            {
                using Kept = std::tuple<const void*, std::uint32_t, std::uint16_t>;
                Sink<RE::TESBookReadEvent, Kept> sink(RE::TESBookReadEvent::GetEventSource(), [](const RE::TESBookReadEvent& a_event) {
                    return Kept{ a_event.ref.get(), a_event.ownerID, a_event.uniqueID };
                });
                RE::TESObjectREFR_Events::SendBookRead(a_one, 0x1234, NO_FORM);
                const auto events = sink.events();
                // the unique ID has 16 bits and the owner 32: swapped, neither would be the one given
                a_tally.check("TESObjectREFR_Events::SendBookRead", events.size() == 1 && events[0] == Kept{ a_one.get(), NO_FORM, std::uint16_t{ 0x1234 } }, [&] {
                    return events.empty() ? "no event" : std::format("owner {:X}, unique ID {:X}", std::get<1>(events[0]), std::get<2>(events[0]));
                });
            }
            {
                using Kept = std::tuple<const void*, const void*, std::int32_t>;
                Sink<RE::TESCommandModeGiveCommandEvent, Kept> sink(RE::TESCommandModeGiveCommandEvent::GetEventSource(), [](const RE::TESCommandModeGiveCommandEvent& a_event) {
                    return Kept{ a_event.sourceRef.get(), a_event.targetRef.get(), a_event.commandType };
                });
                RE::TESObjectREFR_Events::SendCommandModeGiveCommand(a_one, a_other, 11);
                const auto events = sink.events();
                // the two references are different ones, so an order the other way round shows
                a_tally.check("TESObjectREFR_Events::SendCommandModeGiveCommand", events.size() == 1 && events[0] == Kept{ a_one.get(), a_other.get(), 11 }, [&] {
                    return events.empty()
                               ? "no event"
                               : std::format("command {}, source is the {}", std::get<2>(events[0]), std::get<0>(events[0]) == a_other.get() ? "target" : "one given or another");
                });
            }
            {
                using Kept = std::tuple<const void*, const void*, std::uint32_t, RE::TopicInfoEventType, std::uint16_t>;
                Sink<RE::TESTopicInfoEvent, Kept> sink(RE::TESTopicInfoEvent::GetEventSource(), [](const RE::TESTopicInfoEvent& a_event) {
                    return Kept{ a_event.ref.get(), a_event.callback.get(), a_event.topicInfoID, a_event.type.get(), a_event.questStageID };
                });
                RE::BSTSmartPointer<RE::REFREventCallbacks::IEventCallback> none;
                RE::TESObjectREFR_Events::SendTopicInfo(NO_FORM, a_one, RE::TopicInfoEventType::kEnd, 0x4321, none);
                const auto events = sink.events();
                // the type is the one that isn't 0, and the stage has bits in both its bytes
                a_tally.check("TESObjectREFR_Events::SendTopicInfo",
                    events.size() == 1 && events[0] == Kept{ a_one.get(), nullptr, NO_FORM, RE::TopicInfoEventType::kEnd, std::uint16_t{ 0x4321 } },
                    [&] {
                        return events.empty() ? "no event"
                                              : std::format("info {:X}, type {}, stage {:X}",
                                                    std::get<2>(events[0]),
                                                    static_cast<std::uint32_t>(std::get<3>(events[0])),
                                                    std::get<4>(events[0]));
                    });
            }
        }

        struct Run
        {
            Phase phase;
            RE::ObjectRefHandle settler;
        };

        REBENCH_PROBE("R38", "events-sent", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "the functions that send a hit, a read book, a command and a line of dialogue, with a settler of the probe's own: each field of the event "
                               "a sink gets is the argument it is named after",
            },
            [](Context& ctx) -> Step {
                auto& run = ctx.state<Run>();
                if (run.phase.at == 0) {
                    run.settler = placeSettler(ctx);
                    return run.settler ? run.phase.to(ctx, 1) : Step::fail("no settler was placed");
                }
                auto settler = run.settler ? run.settler.get() : Reference();
                const auto end = [&](Step a_step) {
                    removeSettler(ctx, run.settler);
                    return a_step;
                };
                if (!settler || !settler->Get3D()) {
                    return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
                }
                auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
                if (!pistol) {
                    return end(Step::fail("no 10mm pistol"));
                }
                Reference player(RE::PlayerCharacter::GetSingleton());
                Tally tally;
                judgeHits(tally, settler, player, *pistol);
                judgeOthers(tally, settler, player);
                return end(tally.result(ctx));
            });
    }
}
