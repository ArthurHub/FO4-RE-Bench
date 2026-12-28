// Slice audit, two functions the first audit probes left out: the task that repairs a workshop's item, and the reading of the control map.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/ControlMap.h"
#include "RE/Bethesda/TaskQueueInterface.h"
#include "RE/Bethesda/Workshop.h"

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::audit2_repair
{
    namespace
    {
        using namespace d_common;

        // ------------------------------------------------------------------------------------------- a workshop item's repair

        // a toolbox without items or scripts
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // the form flag SetDestroyed writes
        constexpr std::uint32_t DESTROYED = 1U << 23;

        /**
         * Counts the repairs the game tells of one item.
         */
        class RepairSink final : public RE::BSTEventSink<RE::Workshop::ItemRepairedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemRepairedEvent& a_event, RE::BSTEventSource<RE::Workshop::ItemRepairedEvent>*) override
            {
                if (item && a_event.item.get() == item && a_event.workshop.get() == workshop) {
                    ++count;
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            const RE::TESObjectREFR* item = nullptr;
            const RE::TESObjectREFR* workshop = nullptr;
            int count = 0;
        };

        RepairSink& repairSink()
        {
            static RepairSink s_sink;
            return s_sink;
        }

        struct RepairRun
        {
            RE::ObjectRefHandle handle;
            RE::NiPointer<RE::TESObjectREFR> workshop;
            // the step the repair was queued at
            std::uint32_t since = 0;
        };

        bool isDestroyed(const RE::TESObjectREFR& a_reference)
        {
            return (a_reference.formFlags & DESTROYED) != 0;
        }

        RE::ObjectRefHandle placeToolbox(Context& ctx)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * 200.0F;
            position.y += std::cos(player.data.angle.z) * 200.0F;
            const auto handle = form ? f4cf::game::placeInWorld(*form, position, 0.0F) : RE::ObjectRefHandle();
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        /**
         * A destroyed toolbox: the queue leaves it while no workshop has it, and repairs it once one does, with the event. RepairItem does
         * the same at once.
         */
        Step repair(Context& ctx)
        {
            auto& [handle, workshop, since] = ctx.state<RepairRun>();
            auto& sink = repairSink();
            if (ctx.step() == 0) {
                handle = placeToolbox(ctx);
                return handle ? Step::next() : Step::fail("no toolbox was placed");
            }
            const auto item = handle.get();
            const auto finish = [&](Step a_step) {
                RE::Workshop::UnregisterForItemRepaired(&sink);
                sink.item = sink.workshop = nullptr;
                if (item && workshop) {
                    item->SetDestroyed(false);
                    RE::Workshop::SetIsWorkshopItem(*item, false, workshop.get());
                }
                removeSettler(ctx, handle);
                return a_step;
            };
            if (!item) {
                return finish(Step::fail("the toolbox is gone"));
            }
            auto* queue = RE::TaskQueueInterface::GetSingleton();
            if (!since) {
                if (!item->Get3D() && ctx.step() < 240) {
                    return Step::next();
                }
                for (const auto& each : *RE::Workshop::QAllWorkshopsArray()) {
                    workshop = each.get();
                    if (workshop) {
                        break;
                    }
                }
                if (!workshop || !queue) {
                    return finish(Step::skip("no workshop resolves, or no task queue"));
                }
                sink.item = item.get();
                sink.workshop = workshop.get();
                sink.count = 0;
                RE::Workshop::RegisterForItemRepaired(&sink);
                item->SetDestroyed(true);
                queue->QueueWorkshopItemRepair(item.get());
                since = ctx.step();
                return Step::next();
            }
            const auto waited = ctx.step() - since;
            if (waited < 30) {
                return Step::next();
            }
            if (waited == 30) {
                if (!isDestroyed(*item) || sink.count) {
                    return finish(Step::fail("the queue repaired a toolbox no workshop has"));
                }
                RE::Workshop::SetIsWorkshopItem(*item, true, workshop.get());
                queue->QueueWorkshopItemRepair(item.get());
                return Step::next();
            }
            if (isDestroyed(*item) && waited < 270) {
                return Step::next();
            }
            const bool isRepaired = !isDestroyed(*item);
            ctx.note("QueueWorkshopItemRepair", std::format("repaired {} after {} frames, {} events", isRepaired, waited - 30, sink.count));
            if (!isRepaired || sink.count != 1) {
                return finish(Step::fail("QueueWorkshopItemRepair didn't repair the item, or sent no event"));
            }
            item->SetDestroyed(true);
            RE::Workshop::RepairItem(*item);
            const bool isAgain = !isDestroyed(*item);
            ctx.note("RepairItem", std::format("repaired {}, {} events", isAgain, sink.count - 1));
            return finish(isAgain && sink.count == 2 ? Step::pass("the queue and RepairItem repair a workshop's item, and leave another")
                                                     : Step::fail("RepairItem didn't repair the item, or sent no event"));
        }

        // ------------------------------------------------------------------------------------------- the control map

        using Mappings = std::vector<RE::ControlMap::UserEventMapping>;

        /**
         * Every context's mappings, device by device.
         */
        std::vector<std::vector<Mappings>> readMaps(const RE::ControlMap& a_map)
        {
            std::vector<std::vector<Mappings>> all;
            for (const auto* context : a_map.controlMaps) {
                auto& devices = all.emplace_back();
                if (context) {
                    for (const auto& mappings : context->deviceMappings) {
                        devices.emplace_back(mappings.begin(), mappings.end());
                    }
                }
            }
            return all;
        }

        std::multiset<std::string> eventsOf(const Mappings& a_mappings)
        {
            std::multiset<std::string> events;
            for (const auto& mapping : a_mappings) {
                events.emplace(mapping.eventID.c_str());
            }
            return events;
        }

        /**
         * The game's built-in control map text: what the function that takes the player's remappings back loads into rdx.
         */
        const char* builtInText()
        {
            static REL::Relocation<std::uintptr_t> s_clear{ REL::RelocationID(1352359, 2268333) };
            const auto* code = reinterpret_cast<const std::uint8_t*>(s_clear.address());
            if (code[0] != 0x48 || code[1] != 0x8D || code[2] != 0x15) {
                return nullptr;
            }
            std::int32_t offset = 0;
            std::memcpy(&offset, code + 3, sizeof(offset));
            const auto* text = reinterpret_cast<const char*>(code + 7 + offset);
            return std::string_view(text, 7) == "Forward" ? text : nullptr;
        }

        /**
         * The key the text gives its first event on the keyboard: "Forward<tab>0x57...".
         */
        std::int32_t firstKey(const char* a_text)
        {
            const auto* number = std::strstr(a_text, "0x");
            return number ? static_cast<std::int32_t>(std::strtol(number, nullptr, 16)) : -1;
        }

        /**
         * Reads the built-in text over a map whose Forward has another key: Forward gets the text's key back, and each context the
         * events it had, though a mod may have put them in another order. The map is put back after as it was.
         */
        Step controlMap(Context& ctx)
        {
            auto* map = RE::ControlMap::GetSingleton();
            const auto* text = builtInText();
            if (!map || !map->controlMaps[0] || !text) {
                return Step::fail("no control map, or its text isn't where it is taken from");
            }
            // Forward's own key is among them: it is changed after
            const auto before = readMaps(*map);
            const auto forward = [&]() -> std::int32_t* {
                for (auto& mapping : map->controlMaps[0]->deviceMappings[0]) {
                    if (mapping.eventID == "Forward") {
                        return &mapping.inputKey;
                    }
                }
                return nullptr;
            };
            auto* key = forward();
            const auto wanted = firstKey(text);
            if (!key || wanted <= 0) {
                return Step::fail("no Forward on the keyboard, in the map or in the text");
            }
            *key = wanted + 1;
            map->DoLoadControlMapFile(text);
            const auto after = readMaps(*map);
            const auto* read = map->controlMaps[0] ? forward() : nullptr;
            const auto got = read ? *read : -1;

            std::size_t devices = 0;
            std::size_t same = 0;
            for (std::size_t context = 0; context < before.size(); ++context) {
                for (std::size_t device = 0; device < before[context].size(); ++device) {
                    const auto& was = before[context][device];
                    const bool isThere = device < after[context].size();
                    const bool isSame = isThere && eventsOf(was) == eventsOf(after[context][device]);
                    ++devices;
                    same += isSame ? 1 : 0;
                    if (!isSame) {
                        ctx.note(std::format("context {}, device {}", context, device),
                            std::format("{} events before, now {}", was.size(), isThere ? after[context][device].size() : 0));
                    } else {
                        std::ranges::copy(was, map->controlMaps[context]->deviceMappings[device].begin());
                    }
                }
            }
            ctx.note("Forward", std::format("set to {:#x}, {:#x} after the text, which says {:#x}", wanted + 1, got, wanted));
            ctx.note("devices of a context with the events they had", std::format("{} of {}", same, devices));
            if (got != wanted) {
                return Step::fail("the text didn't give Forward its key back");
            }
            return same == devices ? Step::pass("the built-in text is read into the map") : Step::fail("the text gives another set of events");
        }
    }

    REBENCH_PROBE("audit", "item-repair", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "TaskQueueInterface::QueueWorkshopItemRepair and Workshop::RepairItem on a destroyed toolbox of the probe's own, with and without a workshop",
        },
        repair);

    REBENCH_PROBE("audit", "control-map-text", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "ControlMap::DoLoadControlMapFile reads the game's built-in text over a changed map; the player's keys are put back",
        },
        controlMap);
}
