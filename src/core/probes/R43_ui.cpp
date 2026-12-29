// The interface's entry points on what the bench gives them: messages, favorites, console commands, key bindings and VATS' time.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryInterface.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BSInputEventReceiver.h"
#include "RE/Bethesda/ControlMap.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/FavoritesManager.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/InputEvent.h"
#include "RE/Bethesda/InventoryUserUIUtils.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/UI.h"
#include "RE/Bethesda/UIMessage.h"
#include "RE/Bethesda/UIMessageQueue.h"
#include "RE/Bethesda/VATS.h"

#include "core/probes/R38_people.h"
#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- messages

        /**
         * A Scaleform event for a menu that doesn't exist: the queue has one message for it, which holds the event. The queue stays locked from
         * before the call until the message has lost the event, as the interface takes the messages on another thread.
         */
        void judgeScaleformEvent(Checks& a_tally)
        {
            const RE::BSFixedString menu("REBenchNoMenu");
            auto* queue = RE::UIMessageQueue::GetSingleton();
            std::array<std::byte, 0x40> event{};
            auto* sent = reinterpret_cast<RE::Scaleform::GFx::Event*>(event.data());
            const auto messages = [&](const bool a_take) {
                std::vector<RE::Scaleform::GFx::Event*> found;
                for (auto& message : queue->messages) {
                    if (message && message->menu == menu && message->type == RE::UI_MESSAGE_TYPE::kScaleformEvent && className(message.get()) == "BSUIScaleformData") {
                        auto& data = static_cast<RE::BSUIScaleformData&>(*message);
                        found.push_back(data.scaleformEvent);
                        data.scaleformEvent = a_take ? nullptr : data.scaleformEvent;
                    }
                }
                return found;
            };
            const RE::BSAutoLock lock{ queue->uiMessagesLock };
            const auto before = messages(false).size();
            RE::BSUIScaleformData::SendUIScaleformEvent(menu, sent);
            const auto found = messages(true);
            a_tally.check("BSUIScaleformData::SendUIScaleformEvent", before == 0 && found.size() == 1 && found[0] == sent, [&] {
                return std::format("{} messages before, {} after, with the event {}", before, found.size(), !found.empty() && found[0] == sent);
            });
        }

        /**
         * An update of the player's inventory: nothing without an item menu, and with one an event with his handle. The interface is told that
         * such a menu is open for the call alone.
         */
        void judgeInventoryUpdate(Checks& a_tally)
        {
            constexpr auto BINDING = "SendUIMessage::SendInventoryUpdateMessage";
            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            r38::Sink<RE::InventoryUpdateEvent, RE::ObjectRefHandle> sink(RE::InventoryUpdateEvent::GetEventSource(), [](const RE::InventoryUpdateEvent& a_event) {
                return a_event.optionalValue.has_value() ? *a_event.optionalValue : RE::ObjectRefHandle();
            });
            // while this is set nothing is sent
            static const REL::Relocation<bool*> held{ REL::RelocationID(183731, 2701720) };
            auto& menus = at<std::uint32_t>(&RE::UI::GetSingleton()->itemMenuMode, 0);
            const Swapped free(*held, false);
            {
                const Swapped none(menus, 0U);
                RE::SendUIMessage::SendInventoryUpdateMessage(player, nullptr);
            }
            const auto without = sink.events().size();
            {
                const Swapped one(menus, 1U);
                RE::SendUIMessage::SendInventoryUpdateMessage(player, nullptr);
            }
            const auto events = sink.events();
            a_tally.check(BINDING, without == 0 && events.size() == 1 && events[0] == player, [&] {
                return std::format("{} events without a menu, {} with one, for the player {}",
                    without,
                    events.size() - without,
                    events.size() > without && events.back() == player);
            });
        }

        // ---- the help messages

        /**
         * A help message for an own event, of a message that isn't shown at once: it is in the manager's list with all it was given, once, and
         * leaves it again.
         */
        void judgeHelpMessage(Checks& a_tally)
        {
            constexpr auto BINDING = "HelpMessageManager::AddHelpMessage";
            static const REL::Relocation<bool*> enabled{ REL::RelocationID(940144, 2665165) };
            auto* manager = RE::HelpMessageManager::GetSingleton();
            auto* message = findForm<RE::BGSMessage>([](const RE::BGSMessage&) {
                return true;
            });
            if (!manager || !message) {
                return a_tally.leave({ BINDING }, "no manager or no message");
            }
            const Swapped on(*enabled, true);
            const Swapped later(message->flags, static_cast<decltype(message->flags)>(2));
            const RE::BSFixedString event("REBenchHelp");
            const RE::BSFixedString context("REBenchContext");
            const RE::BSAutoLock lock{ manager->lock };
            auto& entries = manager->messages;
            const auto before = entries.size();
            manager->AddHelpMessage(message, event, 7.0F, 11.0F, 3, context, 42);
            if (entries.size() == before) {
                // a message with keys that a gamepad doesn't have is left out
                return a_tally.leave({ BINDING }, "the message isn't taken, as one with keys a gamepad doesn't have isn't");
            }
            const auto& entry = entries.back();
            const bool holds = entries.size() == before + 1 && entry.message == message && entry.event == event && entry.context == context && isNear(entry.duration, 7.0F) &&
                               isNear(entry.interval, 11.0F) && entry.maxTimes == 3 && entry.priority == 42;
            a_tally.check(BINDING, holds, [&] {
                return std::format("{} messages after {}, the last for \"{}\" with {} and {} seconds, {} times, priority {}",
                    entries.size(),
                    before,
                    entry.event.c_str(),
                    entry.duration,
                    entry.interval,
                    entry.maxTimes,
                    entry.priority);
            });
            manager->AddHelpMessage(message, event, 1.0F, 1.0F, 1, context, 1);
            a_tally.check(BINDING, entries.size() == before + 1, "a second message for the same event is added");
            while (entries.size() > before) {
                entries.pop_back();
            }
        }

        // ---- the screen that is picked

        void judgePickGeometry(Checks& a_tally)
        {
            static const REL::Relocation<RE::BSGeometry**> screen{ REL::RelocationID(702227, 2701727) };
            const Swapped before(*screen, static_cast<RE::BSGeometry*>(nullptr));
            Blank<RE::BSGeometry> own;
            RE::UIUtils::SetScreenPickGeometry(&*own);
            const auto* set = *screen;
            RE::UIUtils::SetScreenPickGeometry(nullptr);
            a_tally.check("UIUtils::SetScreenPickGeometry", set == &*own && !*screen, "the screen isn't the geometry it is given, or stays after null");
        }

        // ---- the console

        /**
         * A command waits until the queue is run, and has done its work after that.
         */
        void judgeConsole(Checks& a_tally)
        {
            constexpr std::uint32_t TIME_SCALE = 0x3A;
            auto* scale = RE::TESForm::GetFormByID<RE::TESGlobal>(TIME_SCALE);
            if (!scale) {
                return a_tally.leave({ "Console::RunQueuedCommands" }, "no time scale");
            }
            const float before = scale->value;
            RE::Console::ExecuteCommand("set timescale to 33");
            const float queued = scale->value;
            RE::Console::RunQueuedCommands();
            const float after = scale->value;
            scale->value = before;
            if (isNear(queued, 33.0F)) {
                return a_tally.leave({ "Console::RunQueuedCommands" }, "the command ran at once");
            }
            a_tally.check("Console::RunQueuedCommands", isNear(after, 33.0F), [&] {
                return std::format("the time scale is {} before the queue is run, and {} after it", queued, after);
            });
        }

        // ---- VATS' time

        /**
         * The time of a reference, of the player and of the stranger who helps him, from own multipliers of the world's and the player's time.
         */
        void judgeVatsTime(Checks& a_tally, RE::Actor& a_actor)
        {
            static const REL::Relocation<float*> world{ REL::RelocationID(365546, 2666307) };
            static const REL::Relocation<float*> target{ REL::RelocationID(1266509, 2666308) };
            auto* vats = RE::VATS::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!vats || vats->mode != RE::VATS::VATS_MODE_ENUM::kNone) {
                return a_tally.leave({ "VATS::GetUpdateMult" }, "VATS is on");
            }
            const Swapped first(*world, 2.0F);
            const Swapped second(*target, 0.5F);
            const Swapped third(vats->magicTimeSlowdown, 4.0F);
            const Swapped fourth(vats->playerMagicTimeSlowdown, 2.0F);
            constexpr float WORLD = 0.25F;
            constexpr float PLAYER = 0.125F;
            const auto look = [&](RE::TESObjectREFR* a_reference, const float a_wanted, const char* a_who) {
                const float mult = vats->GetUpdateMult(a_reference);
                a_tally.check("VATS::GetUpdateMult", isNear(mult, a_wanted, 1e-5F), [&] {
                    return std::format("{} has {}, not {}", a_who, mult, a_wanted);
                });
            };
            look(nullptr, WORLD, "nobody");
            look(&a_actor, WORLD, "a settler");
            look(player, PLAYER, "the player");
            {
                const Swapped stranger(vats->stranger, RE::NiPointer<RE::Actor>(&a_actor));
                look(&a_actor, PLAYER, "the stranger");
            }
            *world = 0.0F;
            look(&a_actor, 0.0F, "a settler while the world has no time");
        }

        // ---- the favorites

        constexpr std::int8_t NO_SLOT = -2;

        /**
         * The pistol of the bench's own on the first free favorite slot and off it again, as its stack's extra data says.
         */
        void judgeQuickkey(Checks& a_tally)
        {
            constexpr auto BINDING = "FavoritesManager::SetQuickkeyItem";
            constexpr std::int32_t SLOTS = 12;
            constexpr std::uint32_t NONE = 0xFFFFFFFF;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* manager = RE::FavoritesManager::GetSingleton();
            auto* list = player->inventoryList;
            auto* items = RE::BGSInventoryInterface::GetSingleton();
            RE::TESObjectWEAP* weapon = nullptr;
            // the 10mm pistol, the laser gun and the pipe gun
            for (const std::uint32_t id : { 0x4822U, 0x9983BU, 0x24F55U }) {
                auto* one = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                weapon = !weapon && one && player->GetInventoryObjectCount(one) == 0 ? one : weapon;
            }
            if (!manager || !list || !items || !weapon) {
                return a_tally.leave({ BINDING }, "the player has every one of the guns");
            }
            std::array<bool, SLOTS> taken{};
            for (const auto& item : list->data) {
                for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    const auto slot = stack->extra ? stack->extra->GetQuickkeyIndex() : NO_SLOT;
                    if (slot >= 0 && slot < SLOTS) {
                        taken[static_cast<std::size_t>(slot)] = true;
                    }
                }
            }
            const auto slot = static_cast<std::int32_t>(std::ranges::find(taken, false) - taken.begin());
            if (slot == SLOTS) {
                return a_tally.leave({ BINDING }, "no favorite slot is free");
            }
            // the manager remembers the kind of what was put on a slot, also once it is off again, and gives the slot to the next one of that kind
            // that comes into the inventory
            const auto kinds = std::to_array(manager->storedFavTypes);
            std::ranges::replace(manager->storedFavTypes, static_cast<RE::TESBoundObject*>(weapon), static_cast<RE::TESBoundObject*>(nullptr));
            r38::give(*player, *weapon);
            const auto index = list->FindItemIndex(weapon);
            if (index != NONE) {
                RE::InventoryInterface::Handle handle;
                handle.id = NONE;
                handle.ConstructHandle(player->GetHandle(), index);
                const auto slotNow = [&] {
                    auto* item = const_cast<RE::BGSInventoryItem*>(items->RequestInventoryItem(handle.id));
                    return item && item->object == weapon ? static_cast<std::int32_t>(item->GetQuickkeyIndex(0)) : -100;
                };
                RE::BSTArray<std::uint32_t> stacks;
                stacks.push_back(0);
                const auto before = slotNow();
                manager->SetQuickkeyItem(handle, stacks, slot);
                const auto set = slotNow();
                manager->SetQuickkeyItem(handle, stacks, NO_SLOT);
                const auto after = slotNow();
                a_tally.check(BINDING, before < 0 && before != -100 && set == slot && after == before, [&] {
                    return std::format("the pistol's slot is {}, then {} of {}, then {}", before, set, slot, after);
                });
            }
            RE::TESObjectREFR::RemoveItemData removal(weapon, 1);
            player->RemoveItem(removal);
            std::ranges::copy(kinds, manager->storedFavTypes);
        }

        // ---- the bindings of keys

        /**
         * The keys of the topmost context that has any on the keyboard, as events without a user event: each gets the one of the first context,
         * from the top, that maps its key. FO4VR and 1.10.163 only.
         */
        void judgeUserEvents(Checks& a_tally)
        {
            constexpr auto BINDING = "ControlMap::MapToUserEvent";
            if (REL::Module::IsNG()) {
                return;
            }
            // what a key that is mapped nowhere gets
            static const REL::Relocation<RE::BSFixedString*> unmapped{ REL::RelocationID(934301, 0) };
            auto* map = RE::ControlMap::GetSingleton();
            constexpr auto KEYBOARD = std::to_underlying(RE::INPUT_DEVICE::kKeyboard);
            const auto mappingOf = [&](const std::int32_t a_key) -> const RE::BSFixedString* {
                const auto& stack = map->contextPriorityStack;
                for (std::uint32_t i = stack.size(); i-- > 0;) {
                    const auto* context = map->controlMaps[stack[i].underlying()];
                    if (!context) {
                        continue;
                    }
                    const RE::BSFixedString* found = nullptr;
                    std::uint32_t count = 0;
                    for (const auto& mapping : context->deviceMappings[KEYBOARD]) {
                        if (mapping.inputKey == a_key) {
                            found = &mapping.eventID;
                            ++count;
                        }
                    }
                    if (count > 1) {
                        return nullptr;
                    }
                    if (found && *found != *unmapped) {
                        return found;
                    }
                }
                return unmapped.get();
            };
            std::uint32_t mapped = 0;
            for (std::int32_t key = 1; key < 0xFF; ++key) {
                const auto* wanted = mappingOf(key);
                if (!wanted) {
                    continue;
                }
                RE::ButtonEvent event;
                // the engine asks the event what it is, and a library event has no vtable of its own
                RE::stl::emplace_vtable(&event);
                event.device = RE::INPUT_DEVICE::kKeyboard;
                event.eventType = RE::INPUT_EVENT_TYPE::kButton;
                event.idCode = key;
                event.value = 1.0F;
                // only an event with the pool's "" is mapped: a string made without a text has no entry, and is left alone
                event.strUserEvent = "";
                map->MapToUserEvent(&event);
                mapped += *wanted != *unmapped ? 1 : 0;
                a_tally.check(BINDING, event.strUserEvent == *wanted, [&] {
                    return std::format("key {:#x} gets \"{}\", not \"{}\"", key, event.strUserEvent.c_str(), wanted->c_str());
                });
            }
            a_tally.check(BINDING, mapped > 0, "no key is mapped");
        }

        // ---- the quick container

#ifdef ENABLE_FALLOUT_VR
        /**
         * Every reference of the player's cell and a handle of none: the quick container opens for one with a container that it would open, and for
         * an ash pile whose body it would open.
         */
        void judgeQuickContainer(Checks& a_tally)
        {
            using func_t = bool (*)(RE::HUDQuickContainerDataModel*, const RE::ObjectRefHandle&);
            static const REL::Relocation<func_t> opens{ REL::RelocationID(955234, 0) };
            auto* data = RE::HUDDataModel::GetSingleton();
            auto* model = data ? &at<RE::HUDQuickContainerDataModel>(data, 0x9B0) : nullptr;
            auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            if (!model || className(model) != "HUDQuickContainerDataModel" || !cell) {
                return a_tally.leave({ "HUDQuickContainerDataModel::ShouldOpenForRef" }, "no quick container");
            }
            std::vector<RE::NiPointer<RE::TESObjectREFR>> references;
            {
                const RE::BSAutoLock lock{ cell->spinLock };
                references.assign(cell->references.begin(), cell->references.end());
            }
            constexpr auto BINDING = "HUDQuickContainerDataModel::ShouldOpenForRef";
            for (const auto& reference : references) {
                if (!reference || !reference->GetObjectReference()) {
                    continue;
                }
                const auto handle = reference->GetHandle();
                bool wanted = reference->HasContainer() && opens(model, handle);
                if (RE::TESObjectREFR::IsAshPile(reference.get()) && reference->extraList) {
                    const auto body = reference->extraList->GetAshPileRef();
                    wanted = wanted || (body && opens(model, body));
                }
                a_tally.answer(BINDING, model->ShouldOpenForRef(handle), wanted, [&] {
                    return std::format("it says {} for {:08X}", !wanted, reference->GetFormID());
                });
            }
            a_tally.answer(BINDING, model->ShouldOpenForRef(RE::ObjectRefHandle()), false, [] {
                return std::string("it opens for a handle of none");
            });
        }
#endif

        struct UiState
        {
            Phase phase;
            RE::ObjectRefHandle handle;
        };

        Step ownUi(Context& ctx)
        {
            constexpr std::uint32_t LONGEST = 300;
            auto& state = ctx.state<UiState>();
            if (!state.handle) {
                state.handle = placeSettler(ctx);
                return state.handle ? Step::next() : Step::fail("no settler placed");
            }
            const auto actor = r38::loadedActor(state.handle);
            if (!actor) {
                if (state.phase.waited(ctx) < LONGEST) {
                    return Step::next();
                }
                removeSettler(ctx, state.handle);
                return Step::fail("the settler isn't loaded");
            }
            Checks tally;
            judgeScaleformEvent(tally);
            judgeInventoryUpdate(tally);
            judgeHelpMessage(tally);
            judgePickGeometry(tally);
            judgeConsole(tally);
            judgeVatsTime(tally, *actor);
            judgeQuickkey(tally);
            judgeUserEvents(tally);
#ifdef ENABLE_FALLOUT_VR
            judgeQuickContainer(tally);
#endif
            removeSettler(ctx, state.handle);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-interface", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description =
                    "own messages, a help message, the screen to pick, a console command, the time of VATS, a favorite slot and the keys' user events are what they were given",
            },
            ownUi);
    }
}
