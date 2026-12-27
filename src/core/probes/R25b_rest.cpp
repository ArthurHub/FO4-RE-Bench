// Round 25b (R25b), the classes' second file: the events' sources, what MagicTarget::AddTarget takes, render passes, a decal
// of the scene, a light with shadows, and the arena that takes its pages from the heap. Where the game sends an event only in
// a scene no probe can make (a trap's hit, a holotape's program), the probe calls the game's own sender.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BGSStoryEventManager.h"
#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSTObjectArena.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/SendHUDMessage.h"
#include "RE/Bethesda/ShadowSceneNode.h"

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r25b_rest
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::Heard;

        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID MED_X = 0x33779;
        constexpr RE::TESFormID SETTLER = 0x20593;

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.001F)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        // ------------------------------------------------------------------------------------------- events

        using HolotapeSender = void(RE::NiPointer<RE::TESObjectREFR>&, RE::NiPointer<RE::TESObjectREFR>&, RE::TESFormID, std::uint16_t, const char*, float);
        using TrapHitSender = void(RE::TESTrapHitEvent::EventType, RE::NiPointer<RE::TESObjectREFR>&, RE::NiPointer<RE::TESObjectREFR>&, const RE::hkVector4f&,
            const RE::hkVector4f&, std::uint32_t, bool, std::uint32_t);

        /**
         * HolotapeChatterEvent, TESTrapHitEvent and LocationCleared::Event from the game's own senders, each with arguments of
         * the probe's own.
         */
        void sentEvents(Checks& a_checks)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::NiPointer<RE::TESObjectREFR> self{ player };
            RE::NiPointer<RE::TESObjectREFR> none;
            {
                const Heard<RE::HolotapeChatterEvent> heard(RE::HolotapeChatterEvent::GetEventSource());
                static const REL::Relocation<HolotapeSender*> send{ REL::VariantID(1558288, 2201641, 0x41E710) };
                send(self, none, 0x1234, 7, "REBench", 2.5F);
                const auto events = heard.events();
                const bool fits = events.size() == 1 && events[0].terminalRef.get() == player && !events[0].holotapeRef && events[0].message == "REBench" &&
                                  isNear(events[0].numericData, 2.5F) && events[0].holotapeFormID == 0x1234 && events[0].holotapeUniqueID == 7;
                a_checks.that(fits,
                    "HolotapeChatterEvent",
                    events.empty()
                        ? "not heard"
                        : std::format("\"{}\" {} from {:X} / {}", events[0].message.c_str(), events[0].numericData, events[0].holotapeFormID, events[0].holotapeUniqueID));
            }
            {
                const Heard<RE::TESTrapHitEvent> heard(RE::TESTrapHitEvent::GetEventSource());
                static const REL::Relocation<TrapHitSender*> send{ REL::VariantID(1176071, 2201731, 0x41FF20) };
                const RE::hkVector4f velocity(1.0F, 2.0F, 3.0F, 0.0F);
                const RE::hkVector4f position(4.0F, 5.0F, 6.0F, 0.0F);
                // the game's own listeners need both references; the trap here is any other reference of the cell
                RE::NiPointer<RE::TESObjectREFR> trap;
                for (const auto& reference : player->GetParentCell()->references) {
                    if (reference && reference.get() != player && !reference->As<RE::Actor>()) {
                        trap = reference;
                        break;
                    }
                }
                // a stop: scripts only get the two references of it
                send(RE::TESTrapHitEvent::EventType::kStop, self, trap, velocity, position, 0x77, true, 5);
                const auto events = heard.events();
                const bool fits = events.size() == 1 && trap && events[0].target.get() == player && events[0].trap == trap &&
                                  events[0].type == RE::TESTrapHitEvent::EventType::kStop && isNear(events[0].velocity.z, 3.0F) && isNear(events[0].position.x, 4.0F) &&
                                  events[0].materialID == 0x77 && events[0].motionType == 5 && events[0].isInitialHit;
                a_checks.that(fits,
                    "TESTrapHitEvent",
                    events.empty() ? "not heard"
                                   : std::format("type {}, velocity z {}, position x {}, material {:X}, motion {}, initial {}",
                                         events[0].type.underlying(),
                                         events[0].velocity.z,
                                         events[0].position.x,
                                         events[0].materialID,
                                         events[0].motionType,
                                         events[0].isInitialHit));
            }
            {
                const Heard<RE::LocationCleared::Event> heard(RE::LocationCleared::GetEventSource());
                static const REL::Relocation<void()> send{ REL::VariantID(1121590, 2199673, 0x368DB0) };
                send();
                a_checks.that(heard.events().size() == 1, "LocationCleared::Event", std::format("{} heard", heard.events().size()));
            }
        }

        /**
         * LocationLinked::Event as two locations are linked by a keyword that didn't link them, and unlinked again.
         */
        void linkEvents(Checks& a_checks)
        {
            RE::BGSLocation* first = nullptr;
            RE::BGSLocation* second = nullptr;
            for (auto* location : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
                if (location && !second) {
                    (first ? second : first) = location;
                }
            }
            RE::BGSKeyword* keyword = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (candidate && second && !RE::BGSLocation::AreLocationsLinked(*first, *second, *candidate)) {
                    keyword = candidate;
                    break;
                }
            }
            if (!keyword) {
                a_checks.that(false, "LocationLinked::Event", "no two locations and a keyword");
                return;
            }
            const Heard<RE::LocationLinked::Event> heard(RE::LocationLinked::GetEventSource());
            RE::BGSLocation::AddLocationLink(*first, *second, *keyword);
            RE::BGSLocation::RemoveLocationLink(*first, *second, *keyword);
            const auto events = heard.events();
            const auto isOurs = [&](const RE::LocationLinked::Event& a_event, const bool a_linked) {
                const bool pair = (a_event.location == first && a_event.linkedWith == second) || (a_event.location == second && a_event.linkedWith == first);
                return pair && a_event.keyword == keyword && a_event.isLinked == a_linked;
            };
            a_checks.that(events.size() == 2 && isOurs(events[0], true) && isOurs(events[1], false),
                "LocationLinked::Event",
                std::format("{} heard, {:08X} - {:08X} by {:08X}", events.size(), first->GetFormID(), second->GetFormID(), keyword->GetFormID()));
        }

        /**
         * An input layer of the probe's own that turns fast travel off and on, then loses its last reference.
         */
        void inputEvents(Checks& a_checks)
        {
            using RE::OEFlag;
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            const Heard<RE::OtherEventEnabledEvent> changed(manager);
            const Heard<RE::InputEnableLayerDestroyedEvent> destroyed(manager);
            RE::BSTSmartPointer<RE::BSInputEnableLayer> layer;
            if (!manager->AllocateNewLayer(layer, "REBench R25b") || !layer) {
                a_checks.that(false, "BSInputEnableManager", "no input layer was given");
                return;
            }
            const auto layerID = layer->layerID;
            const bool was = manager->OtherEventEnabled(OEFlag::kFastTravel);
            manager->EnableOtherEvent(layerID, OEFlag::kFastTravel, false, RE::UserEvents::SENDER_ID::kNone);
            const bool isOff = !manager->OtherEventEnabled(OEFlag::kFastTravel);
            manager->EnableOtherEvent(layerID, OEFlag::kFastTravel, true, RE::UserEvents::SENDER_ID::kNone);
            const auto flags = changed.events();
            const auto has = [](const auto& a_flags) {
                return a_flags.any(OEFlag::kFastTravel);
            };
            const bool fits = was && isOff && flags.size() == 2 && has(flags[0].oldOtherEventFlag) && !has(flags[0].newOtherEventFlag) && !has(flags[1].oldOtherEventFlag) &&
                              has(flags[1].newOtherEventFlag);
            a_checks.that(fits,
                "OtherEventEnabledEvent",
                flags.empty() ? std::format("not heard; fast travel was {}, is off {}", was, isOff)
                              : std::format("{} heard, the first {:X} to {:X} by {}",
                                    flags.size(),
                                    static_cast<std::uint32_t>(flags[0].oldOtherEventFlag.underlying()),
                                    static_cast<std::uint32_t>(flags[0].newOtherEventFlag.underlying()),
                                    flags[0].senderID.underlying()));
            layer.reset();
            const auto gone = destroyed.events();
            a_checks.that(gone.size() == 1 && gone[0].layerID == layerID, "InputEnableLayerDestroyedEvent", std::format("{} heard, layer {}", gone.size(), layerID));
        }

        struct EventsRun
        {
            std::shared_ptr<Heard<RE::BGSEventProcessedEvent>> processed;
            std::shared_ptr<Heard<RE::HUDInventoryChangeMessageEvent>> items;
            std::shared_ptr<Checks> checks;
            std::uint32_t eventID = 0;
            std::uint32_t had = 0;
        };

        std::uint32_t stimpaks()
        {
            std::uint32_t count = 0;
            RE::PlayerCharacter::GetSingleton()->GetItemCount(count, RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK), false);
            return count;
        }

        /**
         * The events a probe can cause: the three senders, the link's and the input layer's in the first frame; then a story
         * event without a keyword, which starts no quest, and three stimpaks for the player, whose events come a few frames later.
         */
        Step events(Context& ctx)
        {
            auto& run = ctx.state<EventsRun>();
            if (ctx.step() == 0) {
                run.checks = std::make_shared<Checks>();
                sentEvents(*run.checks);
                linkEvents(*run.checks);
                inputEvents(*run.checks);
                run.processed = std::make_shared<Heard<RE::BGSEventProcessedEvent>>(RE::BGSEventProcessedEvent::GetEventSource());
                run.items = std::make_shared<Heard<RE::HUDInventoryChangeMessageEvent>>(RE::HUDInventoryChangeMessageEvent::GetEventSource());
                run.eventID = RE::BGSStoryEventManager::GetSingleton()->AddEvent(RE::BGSScriptEvent(nullptr, nullptr, nullptr, nullptr, 0, 0));
                run.had = stimpaks();
                RE::Console::ExecuteCommand("player.additem 00023736 3");
                return Step::next();
            }
            const auto processed = run.processed->events();
            const auto items = run.items->events();
            const auto ours = std::ranges::find_if(processed, [&](const RE::BGSEventProcessedEvent& a_event) {
                return a_event.eventID == run.eventID;
            });
            const auto item = std::ranges::find_if(items, [](const RE::HUDInventoryChangeMessageEvent& a_event) {
                return a_event.object && a_event.object->GetFormID() == STIMPAK;
            });
            if ((ours == processed.end() || item == items.end()) && ctx.frame() < 300) {
                return Step::next();
            }
            const auto now = stimpaks();
            if (now > run.had) {
                RE::Console::ExecuteCommand(std::format("player.removeitem 00023736 {}", now - run.had).c_str());
            }
            run.checks->that(ours != processed.end() && !ours->startedQuest,
                "BGSEventProcessedEvent",
                std::format("AddEvent gave {}, {} processed in {} frames", run.eventID, processed.size(), ctx.frame()));
            run.checks->that(item != items.end() && item->count == 3 && item->changeType == 0 && item->displayName == item->object->As<RE::AlchemyItem>()->GetFullName(),
                "HUDInventoryChangeMessageEvent",
                item == items.end() ? std::format("not heard ({} of other items)", items.size())
                                    : std::format("\"{}\" {}, type {}", item->displayName.c_str(), item->count, item->changeType));
            run.checks->report(ctx);
            return run.checks->result();
        }

        // ------------------------------------------------------------------------------------------- the activation pick's event

        struct PickRun
        {
            std::shared_ptr<Heard<RE::PlayerActivatePickRefEvent>> heard;
            RE::ObjectRefHandle settler;
        };

        /**
         * PlayerActivatePickRefEvent with a settler of the probe's own. Flat: where the activation pick's ray goes (no container:
         * the game keeps the event back while the quick container shows). VR: given to the seated mode's rollover model, which
         * sends the event, by the two virtual functions the game sets and clears its reference with.
         */
        Step activatePick(Context& ctx)
        {
            auto& run = ctx.state<PickRun>();
            if (ctx.step() == 0) {
                const auto* camera = RE::Main::WorldRootCamera();
                if (!camera) {
                    return Step::fail("no world camera");
                }
                const auto& view = camera->world;
                run.heard = std::make_shared<Heard<RE::PlayerActivatePickRefEvent>>(RE::PlayerActivatePickRefEvent::GetEventSource());
                auto* base = RE::TESForm::GetFormByID(SETTLER);
                auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
                const auto feet = RE::PlayerCharacter::GetSingleton()->data.location.z;
                if (object) {
                    run.settler =
                        f4cf::game::placeInWorld(*object, { view.translate.x + view.rotate.entry[0][0] * 90.0F, view.translate.y + view.rotate.entry[0][1] * 90.0F, feet }, 0.0F);
                }
                const auto reference = run.settler ? run.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no settler was placed");
                }
                ctx.ownRef(reference->GetFormID());
#ifdef ENABLE_FALLOUT_VR
                auto* model = RE::HUDDataModel::GetSingleton()->GetSeatedRolloverModel();
                using SetReference = bool(RE::HUDRolloverModelSeated*, const RE::ObjectRefHandle&);
                using ClearReference = void(RE::HUDRolloverModelSeated*);
                if (className(model) != "HUDRolloverModelSeated") {
                    return Step::fail("the seated mode's rollover model is a " + className(model));
                }
                auto* const* slots = *reinterpret_cast<void* const* const*>(model);
                reinterpret_cast<SetReference*>(slots[0x21])(model, run.settler);
                reinterpret_cast<ClearReference*>(slots[0x22])(model);
#endif
                return Step::next();
            }
            const auto events = run.heard->events();
            const bool heard = std::ranges::any_of(events, [&](const RE::PlayerActivatePickRefEvent& a_event) {
                return a_event.optionalValue.has_value() && a_event.optionalValue.value() == run.settler;
            });
            if (!heard && ctx.frame() < 600) {
                return Step::next();
            }
            const auto reference = run.settler.get();
            ctx.note("events", std::format("{} in {} frames; the settler's 3D {}", events.size(), ctx.frame(), reference && reference->Get3D() != nullptr));
            removeSettler(ctx, run.settler);
#ifdef ENABLE_FALLOUT_VR
            if (heard && (events.size() != 2 || events[1].optionalValue.has_value())) {
                return Step::fail("clearing the model's reference doesn't send an event without one");
            }
#endif
            return heard ? Step::pass() : Step::fail(events.empty() ? "no event came" : "no event names the settler on the ray");
        }

        // ------------------------------------------------------------------------------------------- a location loaded

        struct LocationRun
        {
            std::shared_ptr<Heard<RE::BGSLocationLoadedEvent>> heard;
            int phase = 0;
            std::uint32_t since = 0;
            std::string wrong;
        };

        bool isLoading()
        {
            return RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        /**
         * BGSLocationLoadedEvent on the way into Vault 81 and back: each names a location form, the vault's own or a parent of it.
         */
        Step locationLoaded(Context& ctx)
        {
            auto& run = ctx.state<LocationRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (run.phase == 0) {
                run.heard = std::make_shared<Heard<RE::BGSLocationLoadedEvent>>(RE::BGSLocationLoadedEvent::GetEventSource());
                RE::Console::ExecuteCommand("coc Vault81Entry");
                run.phase = 1;
                return Step::next();
            }
            if (ctx.frame() < run.since + 90 || isLoading() || !player->GetParentCell()) {
                return ctx.frame() < run.since + 3000 ? Step::next() : Step::fail("the cell didn't come up");
            }
            if (run.phase == 1) {
                const auto* here = player->GetParentCell()->GetLocation();
                const auto events = run.heard->events();
                bool names = false;
                std::string seen;
                for (const auto& event : events) {
                    if (className(event.location) != "BGSLocation") {
                        run.wrong = "an event names no location";
                        break;
                    }
                    seen += std::format("{:08X} ", event.location->GetFormID());
                    names = names || event.location == here || (here && event.location->IsParent(here)) || (here && here->IsChild(event.location));
                }
                ctx.note("locations", std::format("{}; the cell's is {:08X}", seen, here ? here->GetFormID() : 0));
                if (run.wrong.empty() && !names) {
                    run.wrong = events.empty() ? "no event came" : "no event names the cell's location";
                }
                RE::Console::ExecuteCommand("coc qasmoke");
                run.phase = 2;
                run.since = ctx.frame();
                return Step::next();
            }
            return run.wrong.empty() ? Step::pass() : Step::fail(run.wrong);
        }

        // ------------------------------------------------------------------------------------------- magic

        struct MagicRun
        {
            RE::ObjectRefHandle handle;
            int phase = 0;
            std::uint32_t since = 0;
            RE::MagicTarget::SpellDispelData seen{};
            bool gaveOne = false;
        };

        RE::ActiveEffect* effectOf(RE::Actor& a_actor, const RE::MagicItem* a_item)
        {
            if (auto* list = a_actor.GetActiveEffectList()) {
                for (const auto& effect : list->data) {
                    if (effect && effect->spell == a_item && !effect->flags.any(RE::ActiveEffect::Flags::kDispelled)) {
                        return effect.get();
                    }
                }
            }
            return nullptr;
        }

        /**
         * ReportResults for the player as caster: a message about the immune target when every effect was resisted, none when one
         * wasn't.
         */
        std::string reportResults(Context& ctx, RE::Actor& a_target, RE::MagicItem& a_item)
        {
            const Heard<RE::ShowHUDMessageEvent> heard(RE::ShowHUDMessageEvent::GetEventSource());
            RE::MagicTarget::ResultsCollector results{};
            results.target = &a_target;
            results.caster = RE::PlayerCharacter::GetSingleton();
            results.spell = &a_item;
            results.resistedCount = 1;
            results.effectCount = 2;
            results.ReportResults();
            const auto partly = heard.events().size();
            results.resistedCount = 2;
            results.ReportResults();
            const auto events = heard.events();
            ctx.note("ReportResults", events.empty() ? "no message" : std::format("{} partly; \"{}\"", partly, events.back().message.c_str()));
            const auto name = std::string_view(a_item.GetFullName());
            return partly == 0 && events.size() == 1 && std::string_view(events[0].message.c_str()).contains(name)
                       ? ""
                       : "ReportResults doesn't tell of a resisted spell, or tells too early";
        }

        /**
         * AddTarget with data of the probe's own puts Med-X's effect on a settler and counts it in the collector; a dispel during
         * the target's update waits in postUpdateDispelList, as the game makes the entry, until the update ends it.
         */
        Step magicTarget(Context& ctx)
        {
            auto& run = ctx.state<MagicRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process didn't come up"));
            }
            auto* form = RE::TESForm::GetFormByID(MED_X);
            auto* medX = form ? form->As<RE::AlchemyItem>() : nullptr;
            if (!medX || medX->listOfEffects.empty()) {
                return finish(Step::fail("no Med-X form"));
            }
            if (run.phase == 0) {
                RE::MagicTarget::ResultsCollector results{};
                results.target = actor;
                results.caster = actor;
                results.spell = medX;
                RE::MagicTarget::AddTargetData data{};
                data.caster = actor;
                data.spell = medX;
                data.effect = medX->listOfEffects[0];
                data.source = medX;
                data.results = &results;
                data.explosionLocation = actor->data.location;
                data.magnitude = data.effect->data.magnitude;
                data.castingSource = static_cast<RE::MagicSystem::CastingSource>(3);
                // an effect without a cost doesn't count, and Med-X's have none
                const float cost = data.effect->rawCost;
                data.effect->rawCost = 1.0F;
                const bool added = actor->AddTarget(data);
                data.effect->rawCost = cost;
                ctx.note("AddTarget", std::format("{}, effects counted {}, resisted {}; Med-X's cost {}", added, results.effectCount, results.resistedCount, cost));
                if (!added || results.effectCount != 1 || results.resistedCount != 0) {
                    return finish(Step::fail("AddTarget didn't take the effect or count it"));
                }
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            if (run.phase == 1) {
                auto* effect = effectOf(*actor, medX);
                if (!effect) {
                    return ctx.step() - run.since < 60 ? Step::next() : finish(Step::fail("the effect isn't on the settler"));
                }
                const float want = medX->listOfEffects[0]->data.magnitude;
                ctx.note("effect", std::format("magnitude {} of {}", effect->magnitude, want));
                // bit 0 of the flags: the target is being updated, so a dispel waits
                auto& target = static_cast<RE::MagicTarget&>(*actor);
                const auto flags = target.flags;
                target.flags = static_cast<std::int8_t>(flags | 1);
                const auto* before = target.postUpdateDispelList;
                const bool found = target.Dispel(medX, RE::ActorHandle{}, nullptr);
                const auto* entry = target.postUpdateDispelList;
                target.flags = flags;
                ctx.note("dispel", std::format("found {}, an entry before {}, after {}", found, before != nullptr, entry != nullptr));
                if (!found || before || !entry) {
                    return finish(Step::fail("the dispel didn't wait in postUpdateDispelList"));
                }
                const bool fits = entry->spell == medX && !entry->caster && entry->activeEffect.get() == effect;
                // Med-X has more than one effect, and each on the settler gets an entry
                const bool last = !entry->next || entry->next->spell == medX;
                if (!fits || !last || std::abs(effect->magnitude - want) > 0.01F * (std::max)(1.0F, want)) {
                    return finish(Step::fail(fits && last ? "the effect hasn't the magnitude that was given" : "the entry isn't of this spell and effect"));
                }
                run.phase = 2;
                run.since = ctx.step();
                return Step::next();
            }
            if (effectOf(*actor, medX) || static_cast<RE::MagicTarget&>(*actor).postUpdateDispelList) {
                return ctx.step() - run.since < 60 ? Step::next() : finish(Step::fail("the target's update didn't end the effect or empty the list"));
            }
            ctx.note("the update ended it after", std::format("{} frames", ctx.step() - run.since));
            const auto wrong = reportResults(ctx, *actor, *medX);
            return finish(wrong.empty() ? Step::pass() : Step::fail(wrong));
        }

        // ------------------------------------------------------------------------------------------- render passes

        /**
         * The passes the game made for the scene's geometries: each of its property and geometry, a shader by RTTI, lights where it
         * counts some; and SetNext on passes of the probe's own.
         */
        Step renderPass(Context& ctx)
        {
            std::uint32_t passes = 0;
            std::uint32_t lights = 0;
            std::uint32_t geometries = 0;
            std::map<std::string, std::uint32_t> without;
            std::string wrong;
            RE::BSVisit::TraverseScenegraphGeometries(RE::Main::GetWorldRootNode(), [&](RE::BSGeometry* a_geometry) {
                auto* property = a_geometry->GetRuntimeData().properties[1].get();
                if (!className(property).ends_with("ShaderProperty")) {
                    return RE::BSVisit::BSVisitControl::kContinue;
                }
                ++geometries;
                const auto* shaderProperty = static_cast<const RE::BSShaderProperty*>(static_cast<const RE::NiProperty*>(property));
                std::uint32_t walked = 0;
                for (const auto* pass = shaderProperty->renderPassList.passList; pass && wrong.empty(); pass = pass->next) {
                    if (++walked > 64) {
                        wrong = "a list of more than 64 passes";
                    } else if (!pass->shaderProperty && !pass->geometry && !pass->shader) {
                        ++without[std::format("{} an empty pass: technique {:X}, 4C {:X}, {} lights, list {}",
                            className(property),
                            pass->technique,
                            pass->unk4C,
                            pass->numLights,
                            walked)];
                    } else if (pass->shaderProperty != shaderProperty || pass->geometry != a_geometry) {
                        wrong = std::format("a pass of '{}' is of a {} and a {}", a_geometry->name.c_str(), className(pass->shaderProperty), className(pass->geometry));
                    } else if (!pass->shader) {
                        ++without[std::format("{}, 4C {:X}, {} lights", className(property), pass->unk4C, pass->numLights)];
                    } else if (!className(pass->shader).ends_with("Shader")) {
                        wrong = std::format("a pass's shader is a {}", className(pass->shader));
                    } else if (pass->numLights > 16) {
                        wrong = std::format("a pass of {} lights", pass->numLights);
                    }
                    for (std::uint32_t i = 0; wrong.empty() && pass->sceneLights && i < pass->numLights; ++i) {
                        if (pass->sceneLights[i] && !className(pass->sceneLights[i]).starts_with("BS")) {
                            wrong = std::format("light {} of a pass is a {}", i, className(pass->sceneLights[i]));
                        }
                        lights += pass->sceneLights[i] != nullptr;
                    }
                    ++passes;
                }
                return wrong.empty() && passes < 5000 ? RE::BSVisit::BSVisitControl::kContinue : RE::BSVisit::BSVisitControl::kStop;
            });
            ctx.note("passes", std::format("{} of {} geometries, {} lights", passes, geometries, lights));
            for (const auto& [text, count] : without) {
                ctx.note("no shader: " + text, std::to_string(count));
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }

            std::array<RE::BSRenderPass, 3> own{};
            own[0].SetNext(&own[1]);
            const bool isFirst = own[0].next == &own[1] && !own[1].next;
            own[0].SetNext(&own[2]);
            const bool isBetween = own[0].next == &own[2] && own[2].next == &own[1] && !own[1].next;
            ctx.note("SetNext", std::format("a pass after the first {}, another between the two {}", isFirst, isBetween));
            if (!isFirst || !isBetween) {
                return Step::fail("SetNext doesn't put the pass between this one and what followed it");
            }
            return passes && lights ? Step::pass() : Step::fail("no pass, or none with lights");
        }

        // ------------------------------------------------------------------------------------------- a decal of the scene

        struct DecalRun
        {
            RE::NiPoint3 origin;
            std::vector<const void*> before;
            RE::BGSTextureSet* set = nullptr;
        };

        RE::ShadowSceneNode* worldScene()
        {
            return RE::BSShaderManager::State::GetSingleton()->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld);
        }

        /**
         * What a decal of 24 by 40 by 20 on the ground at a_origin is made from: its rows are across, along and into the ground.
         */
        void fillDecal(RE::DECAL_CREATION_DATA& a_data, RE::BGSTextureSet* a_set, const RE::NiPoint3& a_origin, RE::TESObjectCELL* a_cell)
        {
            a_data.projection.entry[0] = RE::NiPoint4(-1.0F, 0.0F, 0.0F, 0.0F);
            a_data.projection.entry[1] = RE::NiPoint4(0.0F, 1.0F, 0.0F, 0.0F);
            a_data.projection.entry[2] = RE::NiPoint4(0.0F, 0.0F, -1.0F, 0.0F);
            a_data.origin = RE::NiPoint3A{ a_origin.x, a_origin.y, a_origin.z };
            a_data.direction = RE::NiPoint3A{ 0.0F, 0.0F, -1.0F };
            a_data.surfaceNormal = RE::NiPoint3A{ 0.0F, 0.0F, 1.0F };
            a_data.texSet = a_set;
            a_data.index = -1;
            a_data.decalWidth = 24.0F;
            a_data.decalHeight = 40.0F;
            a_data.decalDepth = 20.0F;
            a_data.parentCell = a_cell;
            a_data.parallaxOcclusionScale = 0.5F;
            a_data.parallaxOcclusionMaxPasses = 7;
            a_data.parallaxOcclusionShadows = true;
            a_data.specular = 4.0F;
            a_data.decalEpsilon = 15.0F;
            a_data.vertexColor.r = 1.0F;
            a_data.vertexColor.g = 1.0F;
            a_data.vertexColor.b = 1.0F;
            a_data.alphaTesting = true;
            a_data.decalLifetime = 5.0F;
            a_data.useGbufferNormal = true;
        }

        /**
         * A decal the decal manager makes from the probe's data comes up in the scene with that box, place, turn and parallax.
         */
        Step sceneDecal(Context& ctx)
        {
            auto& run = ctx.state<DecalRun>();
            auto* scene = worldScene();
            auto* manager = RE::BGSDecalManager::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!scene || !manager || !player->GetParentCell()) {
                return Step::fail("no world scene node, decal manager or player cell");
            }
            if (ctx.step() == 0) {
                for (auto* impact : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSImpactData>()) {
                    if (impact && impact->decalTextureSet) {
                        run.set = impact->decalTextureSet;
                        break;
                    }
                }
                if (!run.set) {
                    return Step::fail("no impact data has a decal's texture set");
                }
                for (const auto& decal : scene->decals) {
                    run.before.push_back(decal.get());
                }
                run.origin = player->data.location;
                run.origin.x += std::sin(player->data.angle.z) * 120.0F;
                run.origin.y += std::cos(player->data.angle.z) * 120.0F;
                alignas(16) RE::DECAL_CREATION_DATA data{};
                fillDecal(data, run.set, run.origin, player->GetParentCell());
                manager->AddDecal(data, true, nullptr);
                return Step::next();
            }
            const auto own = std::ranges::find_if(scene->decals, [&](const auto& a_decal) {
                const auto away = a_decal->origin - run.origin;
                return std::ranges::find(run.before, a_decal.get()) == run.before.end() && std::abs(away.x) + std::abs(away.y) + std::abs(away.z) < 1.0F;
            });
            if (own == scene->decals.end()) {
                return ctx.step() < 120 ? Step::next() : Step::fail(std::format("the decal isn't among the scene's {}, {} before", scene->decals.size(), run.before.size()));
            }
            const auto& decal = **own;
            float turned = 0.0F;
            for (std::size_t row = 0; row < 3; ++row) {
                const float want = row == 1 ? 1.0F : -1.0F;
                turned = (std::max)(turned, std::abs(decal.projection.entry[row][row] - want));
            }
            ctx.note("decal",
                std::format("{} of {:08X} after {} steps: {} x {} x {}, turned by {}, alpha {}, parallax {} in {} passes with shadows {}, texture {}, bound {}, object {}, "
                            "G-buffer normal {}, C8 {} CA {} CB {}, stencil {:X}",
                    className(&decal),
                    run.set->GetFormID(),
                    ctx.step(),
                    decal.width,
                    decal.height,
                    decal.depth,
                    turned,
                    decal.alpha,
                    decal.parallaxOcclusionScale,
                    decal.parallaxOcclusionMaxPasses,
                    decal.parallaxOcclusionShadows,
                    decal.textures[0] != 0,
                    className(decal.multiBound),
                    className(decal.dynamicObject.get()),
                    decal.useGbufferNormal,
                    decal.multiplicative,
                    decal.firstInstance,
                    decal.intersectsFrustum,
                    decal.stencilRef));
            const bool fits = className(&decal) == "BSDeferredDecal::BSDFDecal" && isNear(decal.width, 24.0F) && isNear(decal.height, 40.0F) && isNear(decal.depth, 20.0F) &&
                              turned < 0.001F && decal.alpha >= 0.0F && decal.alpha <= 1.0F && decal.textures[0] != 0 && decal.parallaxOcclusionMaxPasses == 7 &&
                              isNear(decal.parallaxOcclusionScale, 0.5F) && decal.parallaxOcclusionShadows && decal.useGbufferNormal &&
                              (!decal.multiBound || className(decal.multiBound) == "BSMultiBound");
            return fits ? Step::pass() : Step::fail("a member of the decal isn't what its name says");
        }

        // ------------------------------------------------------------------------------------------- a light with shadows

        struct ShadowRun
        {
            RE::NiPointer<RE::NiLight> copy;
            RE::NiPointer<RE::BSLight> own;
            std::uint32_t since = 0;
            bool listed = false;
        };

        bool holds(const auto& a_lights, const RE::BSLight* a_light)
        {
            return std::ranges::any_of(a_lights, [&](const auto& a_entry) {
                return a_entry.get() == a_light;
            });
        }

        /**
         * A spot with shadows through AddLightWithParams: a shadow light by RTTI that goes into the scene's shadow lights and out
         * of them again.
         */
        Step shadowLight(Context& ctx)
        {
            auto& run = ctx.state<ShadowRun>();
            auto* scene = worldScene();
            if (!scene) {
                return Step::fail("no world scene node");
            }
            if (!run.own) {
                for (const auto& entry : scene->nonShadowLights) {
                    if (entry && className(entry->light.get()) == "NiPointLight") {
                        run.copy.reset(static_cast<RE::NiLight*>(entry->light->Clone()));
                        run.copy->world = entry->light->world;
                        break;
                    }
                }
                if (!run.copy) {
                    return Step::fail("the scene has no point light to copy");
                }
                RE::ShadowSceneNode::LightParams params;
                params.createShadow = true;
                params.fieldOfView = 1.2F;
                params.falloffExponent = 2.0F;
                params.radius = 300.0F;
                params.shape = RE::BSLight::Shape::kSpot;
                run.own.reset(scene->AddLightWithParams(run.copy.get(), params));
                run.since = ctx.frame();
                const auto name = className(run.own.get());
                ctx.note("light", name);
                if (!run.own || !name.starts_with("BSShadow") || run.own->light != run.copy || run.own->shape != RE::BSLight::Shape::kSpot) {
                    return Step::fail("no shadow light around the light came back");
                }
                return Step::next();
            }
            if (!run.listed) {
                if (!holds(scene->shadowLights, run.own.get())) {
                    return ctx.frame() - run.since < 60 ? Step::next() : Step::fail("the light isn't in shadowLights");
                }
                ctx.note("in shadowLights after", std::format("{} frames, in nonShadowLights {}", ctx.frame() - run.since, holds(scene->nonShadowLights, run.own.get())));
                run.listed = true;
                run.since = ctx.frame();
                scene->RemoveLight(run.own);
                return Step::next();
            }
            if (holds(scene->shadowLights, run.own.get())) {
                return ctx.frame() - run.since < 60 ? Step::next() : Step::fail("the light is still in shadowLights");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- arenas on the heap

        /**
         * An arena of the probe's own over three pages from the heap; then the HUD's, with messages the probe sends: those that
         * wait, and the one held back for a time.
         */
        Step heapArena(Context& ctx)
        {
            std::uint32_t sum = 0;
            {
                RE::BSTObjectArena<std::uint32_t, RE::BSTObjectArenaHeapAlloc, 8> own;
                for (std::uint32_t i = 1; i <= 20; ++i) {
                    own.emplace_back(i);
                }
                for (const auto value : own) {
                    sum += value;
                }
                if (own.size() != 20) {
                    return Step::fail(std::format("the arena counts {} of 20", own.size()));
                }
            }
            if (sum != 210) {
                return Step::fail(std::format("the arena's values add up to {}, not 210", sum));
            }
            auto* models = RE::HUDDataModel::GetSingleton();
            if (!models) {
                return Step::fail("no HUD data model");
            }
            auto* messages = models->GetMessagesModel();
            constexpr std::array TEXTS{ "REBench one", "REBench two", "REBench three" };
            for (const auto* text : TEXTS) {
                RE::SendHUDMessage::ShowHUDMessage(text, nullptr, text == TEXTS[1], false);
            }
            std::uint32_t waiting = 0;
            std::uint32_t queued = 0;
            {
                const RE::BSAutoLock lock(messages->queuedMessagesLock);
                queued = messages->queuedMessages.size();
                for (const auto& message : messages->queuedMessages) {
                    waiting += std::string_view(message.message.c_str()).starts_with("REBench") ? 1 : 0;
                }
            }
            bool isHeld = false;
            {
                const RE::BSAutoLock lock(messages->throttlesLock);
                for (const auto& held : messages->throttles) {
                    isHeld = isHeld || (held.message == TEXTS[1] && held.timer.isActive && held.timer.duration > 0.0F);
                }
            }
            ctx.note("messages", std::format("{} of the probe's wait among {}; the second held back for a time {}", waiting, queued, isHeld));
            return waiting >= 2 && isHeld ? Step::pass() : Step::fail("the probe's messages aren't in the HUD's arenas");
        }

        // ------------------------------------------------------------------------------------------- effect shader data, again

        /**
         * ResetEffectShaderData puts the form's values back into data the probe has changed.
         */
        Step resetShaderData(Context& ctx)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D(false);
            auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESEffectShader>();
            auto* form = forms.empty() ? nullptr : forms[0];
            auto* data = root && form ? form->CreateEffectShaderData(root, nullptr, nullptr, nullptr) : nullptr;
            if (!data) {
                return Step::fail("no player 3D, or no effect shader data was made");
            }
            const auto edge = data->edgeExponent;
            const auto uScale = data->uScale;
            const auto sourceBlend = data->sourceBlend;
            const std::int32_t references = data->refCount;
            data->edgeExponent = edge + 5.0F;
            data->uScale = uScale + 3.0F;
            data->fillAlpha = 77.0F;
            data->sourceBlend = static_cast<RE::NiAlphaProperty::AlphaFunction>(9);
            form->ResetEffectShaderData(*data, root, nullptr, nullptr, nullptr);
            const bool fits =
                isNear(data->edgeExponent, edge) && isNear(data->uScale, uScale) && data->fillAlpha <= 1.0F && data->sourceBlend == sourceBlend && data->refCount == references;
            ctx.note("values",
                std::format("edge {} / {}, scale {} / {}, fill alpha {}, references {}", data->edgeExponent, edge, data->uScale, uScale, data->fillAlpha, references));
            data->shaderTexture.reset();
            data->paletteTexture.reset();
            data->blockOutTexture.reset();
            RE::free(data);
            return fits ? Step::pass() : Step::fail("a value isn't the form's after the reset");
        }
    }

    REBENCH_PROBE("R25b", "rest-events", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 320,
            .description = "nine event sources: the game's senders of HolotapeChatterEvent, TESTrapHitEvent, LocationCleared; LocationLinked by a link made and removed; an input "
                           "layer's OtherEventEnabledEvent and InputEnableLayerDestroyedEvent; a story event processed; three stimpaks added",
        },
        events);

    REBENCH_PROBE("R25b", "rest-activate-pick", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 630,
            .description = "PlayerActivatePickRefEvent names the settler the probe places on the activation pick's ray (VR: gives to the seated mode's rollover model)",
        },
        activatePick);

    REBENCH_PROBE("R25b", "rest-location-loaded", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 6500,
            .byName = true,
            .description = "BGSLocationLoadedEvent on a coc into Vault 81: a location form, the cell's or its parent; then back to qasmoke",
        },
        locationLoaded);

    REBENCH_PROBE("R25b", "rest-magic-target", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 340,
            .description = "MagicTarget::AddTarget with AddTargetData and a ResultsCollector of the probe's own; the SpellDispelData a dispel during the update leaves; "
                           "ReportResults' message",
        },
        magicTarget);

    REBENCH_PROBE("R25b", "rest-render-pass", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "the render passes of the scene's geometries: property, geometry, shader and lights by RTTI; BSRenderPass::SetNext on the probe's own",
        },
        renderPass);

    REBENCH_PROBE("R25b", "rest-scene-decal", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 150,
            .description = "a decal made by the decal manager from the probe's data is a BSDFDecal of the scene with its box, place, turn, texture and parallax values",
        },
        sceneDecal);

    REBENCH_PROBE("R25b", "rest-shadow-light", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "ShadowSceneNode::AddLightWithParams with createShadow: a shadow light by RTTI, in the scene's shadowLights, then removed",
        },
        shadowLight);

    REBENCH_PROBE("R25b", "rest-heap-arena", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "BSTObjectArenaHeapAlloc: an arena of the probe's own over three pages; the HUD's waiting messages and the one held back, after three of the probe's",
        },
        heapArena);

    REBENCH_PROBE("R25b", "rest-reset-shader-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "TESEffectShader::ResetEffectShaderData puts the form's values back into changed data",
        },
        resetShaderData);
}
