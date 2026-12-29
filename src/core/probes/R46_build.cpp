// The workshop's build mode in a settlement: what the menu can build, a wire strung between two generators of the bench's own, a lamp of its
// own that is found, held, put back and placed.

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/PowerUtils.h"
#include "RE/Bethesda/SplineUtils.h"
#include "RE/Bethesda/UI.h"
#include "RE/Bethesda/UIMessageQueue.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/NetImmerse/NiAVObject.h"

#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        using RE::Workshop::ContextData;
        using RE::Workshop::ExtraData;
        using Status = RE::Workshop::PlacementStatusValue;
        using Value = RE::Scaleform::GFx::Value;

        // Fallout4.esm: a small generator, and a lamp that takes power without a wire
        constexpr RE::TESFormID GENERATOR = 0x2404BB;
        constexpr RE::TESFormID LAMP = 0x1ADC6C;

        // a status no reason has: the next update tells whatever it finds
        constexpr auto NO_STATUS = static_cast<Status>(-1);

        struct State
        {
            Phase phase;
            Things things;
            Checks tally;
            RE::ObjectRefHandle workshop;
            RE::ObjectRefHandle one;
            RE::ObjectRefHandle other;
            RE::ObjectRefHandle lamp;
            RE::ObjectRefHandle support;
            RE::ObjectRefHandle wire;
            RE::NiPoint3 lampAt;
            std::shared_ptr<r38::Sink<RE::Workshop::PlacementStatusEvent, Status>> statuses;
            std::shared_ptr<r38::Sink<RE::Workshop::ItemMovedEvent, RE::TESFormID>> moves;
            std::string failure;
            std::uint32_t boxAt = 0;
            bool wasGod = false;
        };

        Reference get(const RE::ObjectRefHandle& a_handle)
        {
            return a_handle ? a_handle.get() : Reference();
        }

        ExtraData* dataOf(const State& a_state)
        {
            const auto workshop = get(a_state.workshop);
            return workshop && workshop->extraList ? workshop->extraList->GetByType<ExtraData>() : nullptr;
        }

        RE::Scaleform::Ptr<RE::WorkshopMenu> workshopMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<RE::WorkshopMenu>() ? ui->GetMenu<RE::WorkshopMenu>() : nullptr;
        }

        /**
         * Presses the first button of an open message box: the first build mode of a session shows some. True when one was open.
         */
        bool answerBox()
        {
            const auto ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return false;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
            return true;
        }

        /**
         * A look straight down at a thing from a_height units above it.
         */
        ContextData lookDown(RE::TESObjectREFR& a_thing, const float a_height)
        {
            ContextData context(RE::PlayerCharacter::GetSingleton());
            const auto& bound = a_thing.Get3D()->worldBound;
            context.lookPos = { bound.center.x, bound.center.y, bound.center.z + bound.fRadius + a_height };
            context.lookDir = { 0.0F, 0.0F, -1.0F };
            return context;
        }

        /**
         * The item the workshop finds below a height over a thing, starting with nothing found.
         */
        RE::ObjectRefHandle findItem(RE::TESObjectREFR& a_thing, const float a_height)
        {
            auto context = lookDown(a_thing, a_height);
            RE::Workshop::FindWorkshopEditItem finder;
            RE::Workshop::SetSelectedEditItem(RE::ObjectRefHandle());
            RE::Workshop::UpdateForegroundEditItem(finder, context, false);
            return *RE::Workshop::PlacementItem;
        }

        /**
         * The wire's end the workshop finds below a height over a thing, starting with nothing found.
         */
        RE::ObjectRefHandle findEnd(RE::TESObjectREFR& a_thing, const float a_height)
        {
            auto context = lookDown(a_thing, a_height);
            RE::Workshop::FindCurrentPowerGenerator finder;
            *RE::Workshop::CurrentPowerConnection = RE::ObjectRefHandle();
            RE::Workshop::UpdateForegroundPowerGenerator(finder, context, false);
            return *RE::Workshop::CurrentPowerConnection;
        }

        /**
         * A thing below the look is found within the reach and not beyond it, whatever the reach is set to. False when the lamp isn't found
         * at all and a_isLast isn't set: a thing's body comes some frames after its 3D. A look from high up that meets a tree or a roof of
         * the settlement's first says nothing about the reach.
         */
        bool judgeReach(State& a_state, const bool a_isLast)
        {
            constexpr auto FIND = "Workshop::UpdateForegroundEditItem";
            constexpr auto ITEM = "Workshop::GetEditItemReach";
            constexpr auto POWER = "Workshop::GetPowerGeneratorReach";
            constexpr auto CURRENT = "Workshop::CurrentPowerConnection";
            constexpr float CLOSE = 100.0F;
            constexpr float HIGH = 700.0F;
            const auto lamp = get(a_state.lamp);
            const auto generator = get(a_state.one);
            auto& tally = a_state.tally;
            const bool isFound = findItem(*lamp, CLOSE) == a_state.lamp;
            if (!isFound && !a_isLast) {
                return false;
            }
            // the first look has set the reach; FO4VR has a longer one for a mode of its own
            auto& itemReach = RE::Workshop::GetEditItemReach();
            const float reach = itemReach;
            const bool isLonger = REL::Module::IsVR() && isNear(reach, 1200.0F);
            tally.check(ITEM, isNear(reach, 600.0F) || isLonger, [&] {
                return std::format("the reach is {}", reach);
            });
            tally.answer(FIND, isFound, true);
            {
                const Swapped tooShort(itemReach, CLOSE / 2.0F);
                const bool found = findItem(*lamp, CLOSE) == a_state.lamp;
                tally.answer(FIND, found, false);
                tally.answer(ITEM, found, false);
            }
            {
                const Swapped longEnough(itemReach, HIGH * 2.0F);
                if (const auto found = findItem(*lamp, HIGH); !found || found == a_state.lamp) {
                    tally.answer(FIND, found == a_state.lamp, true);
                    tally.answer(ITEM, found == a_state.lamp, true);
                }
            }
            RE::Workshop::SetSelectedEditItem(RE::ObjectRefHandle());

            const Swapped current(*RE::Workshop::CurrentPowerConnection, RE::ObjectRefHandle());
            if (findEnd(*generator, CLOSE) != a_state.one) {
                tally.leave({ POWER }, "the generator isn't found as a wire's end");
                return true;
            }
            auto& powerReach = RE::Workshop::GetPowerGeneratorReach();
            const float powerBefore = powerReach;
            tally.check(POWER, isNear(powerBefore, 600.0F), [&] {
                return std::format("the reach is {}", powerBefore);
            });
            {
                const Swapped tooShort(powerReach, CLOSE / 2.0F);
                const bool found = findEnd(*generator, CLOSE) == a_state.one;
                tally.answer(CURRENT, found, false);
                tally.answer(POWER, found, false);
            }
            {
                const Swapped longEnough(powerReach, HIGH * 2.0F);
                if (const auto found = findEnd(*generator, HIGH); !found || found == a_state.one) {
                    tally.answer(CURRENT, found == a_state.one, true);
                    tally.answer(POWER, found == a_state.one, true);
                }
            }
            return true;
        }

        /**
         * A wire goes from the first generator to the second: a click at nothing starts none, the next one takes the start, the same thing
         * isn't an end, and the last click ties the two in the workshop's grids.
         */
        void judgeWire(Context& a_ctx, State& a_state)
        {
            constexpr auto CURRENT = "Workshop::CurrentPowerConnection";
            constexpr auto FIRST = "Workshop::FirstPowerConnection";
            auto* form = RE::Workshop::WorkshopSplineObject->form;
            auto* base = form ? form->As<RE::TESBoundObject>() : nullptr;
            const auto one = get(a_state.one);
            const auto other = get(a_state.other);
            auto* data = dataOf(a_state);
            auto& first = *RE::Workshop::FirstPowerConnection;
            auto& current = *RE::Workshop::CurrentPowerConnection;
            if (!base || !data || first || data->AreDirectlyConnected(*one, *other)) {
                return a_state.tally.leave({ FIRST }, "no wire to string, or one is strung already");
            }
            ContextData context(RE::PlayerCharacter::GetSingleton());
            RE::Workshop::InitializePlacementReference(context, *base);
            const auto wire = get(*RE::Workshop::PlacementItem);
            if (!wire) {
                return a_state.tally.leave({ FIRST }, "no wire came into the hand");
            }
            a_state.things.adopt(a_ctx, *wire);
            const auto before = current;
            const auto click = [&] {
                return RE::Workshop::PlaceCurrentReference(context);
            };
            current = RE::ObjectRefHandle();
            a_state.tally.answer(CURRENT, click(), false);
            a_state.tally.check(FIRST, !first, "a click at nothing starts a wire");
            current = one->GetHandle();
            a_state.tally.answer(CURRENT, click(), true);
            const bool isStarted = first == one->GetHandle();
            a_state.tally.check(FIRST, isStarted, "the first click's generator isn't the wire's start");
            if (isStarted) {
                // the wire's length is read before its shape is made anew
                RE::SplineUtils::UpdateSpline(&context, *wire, *one, 0, *other, 0);
                a_state.tally.answer(FIRST, click(), false);
                current = other->GetHandle();
                a_state.tally.answer(FIRST, click(), true);
                const bool isTied = data->AreDirectlyConnected(*one, *other);
                a_state.tally.check(FIRST, !first && isTied, "the wire is still strung, or ties nothing");
                a_state.tally.check(CURRENT, isTied, "the wire doesn't end where the last click was");
                a_state.wire = wire->GetHandle();
            }
            current = before;
            RE::Workshop::SetSelectedEditItem(RE::ObjectRefHandle());
        }

        /**
         * The wire is taken away: its ends are no longer tied.
         */
        void judgeWireGone(State& a_state)
        {
            constexpr auto BINDING = "Workshop::FinishDestroyItem";
            auto wire = get(a_state.wire);
            const auto one = get(a_state.one);
            const auto other = get(a_state.other);
            auto* data = dataOf(a_state);
            if (!wire || !wire->Get3D() || !data || !data->AreDirectlyConnected(*one, *other)) {
                return a_state.tally.leave({ BINDING }, "no wire that ties the generators");
            }
            ContextData context(RE::PlayerCharacter::GetSingleton());
            RE::Workshop::FinishDestroyItem(context, wire, false);
            a_state.tally.check(BINDING, !data->AreDirectlyConnected(*one, *other), "the generators are still tied");
        }

        /**
         * The first node with a recipe along the menu's selected path, with its row; null for none.
         */
        std::pair<std::uint16_t, RE::Workshop::WorkshopMenuNode*> findRecipe()
        {
            for (std::uint16_t row = 0; row < 8; ++row) {
                std::uint32_t column = 0;
                auto* node = RE::Workshop::GetSelectedWorkshopMenuNode(row, column);
                if (!node) {
                    break;
                }
                if (node->recipe && node->parent) {
                    return { row, node };
                }
            }
            return {};
        }

        /**
         * How many of a menu's item can be built: what its node counts, none when the recipe isn't open to the player and none is stored,
         * and no answer for a column that isn't there.
         */
        void judgeCount(Checks& a_tally, const std::uint16_t a_row, const RE::Workshop::WorkshopMenuNode& a_node)
        {
            constexpr auto BINDING = "Workshop::GetAvailableCount";
            constexpr std::uint32_t UNTOUCHED = 12345;
            constexpr std::uint32_t MOST = 12;
            const auto& columns = a_node.parent->children;
            const bool isFree = RE::PlayerCharacter::GetSingleton()->IsGodMode() || RE::Workshop::FreeBuild();
            std::uint32_t judged = 0;
            for (std::uint32_t column = 0; column < columns.size() && judged < MOST; ++column) {
                const auto* node = columns[column].get();
                if (!node || !node->recipe) {
                    continue;
                }
                std::uint32_t stored = 0;
                std::uint32_t wanted = node->GetBuildCount(stored);
                if (isFree) {
                    wanted = 999;
                } else if (stored == 0 && !node->recipe->PlayerPassesConditions()) {
                    wanted = 0;
                }
                std::uint32_t count = UNTOUCHED;
                a_tally.answer(BINDING, RE::Workshop::GetAvailableCount(count, a_row, column), true);
                a_tally.check(BINDING, count == wanted, [&] {
                    return std::format("{} in column {}, not {}", count, column, wanted);
                });
                ++judged;
            }
            std::uint32_t count = UNTOUCHED;
            a_tally.answer(BINDING, RE::Workshop::GetAvailableCount(count, a_row, static_cast<std::uint32_t>(columns.size()) + 3), false);
            a_tally.check(BINDING, count == UNTOUCHED, "it counts in a column that isn't there");
        }

        /**
         * The list of what the selected recipe needs, as the menu's movie has it: emptied before the call, then one line for each component
         * with its name and how many of it.
         */
        void judgeRequirements(Checks& a_tally, RE::WorkshopMenu& a_menu, const std::uint16_t a_row, const RE::Workshop::WorkshopMenuNode& a_node)
        {
            constexpr auto BINDING = "WorkshopMenu::UpdateRequirements";
            constexpr auto MEMBER = "requirements";
            const auto* needed = a_node.recipe->requiredItems;
            if (!needed || needed->empty() || !a_menu.uiMovie || !a_menu.menuObj.IsObject()) {
                return a_tally.leave({ BINDING }, "the recipe needs nothing, or the menu has no movie");
            }
            Value none;
            a_menu.uiMovie->CreateArray(&none);
            a_menu.menuObj.SetMember(MEMBER, none);
            Value emptied;
            if (!a_menu.menuObj.GetMember(MEMBER, &emptied) || !emptied.IsArray() || emptied.GetArraySize() != 0) {
                return a_tally.leave({ BINDING }, "the movie doesn't give its list back");
            }
            const Swapped row(*RE::Workshop::CurrentRow, a_row);
            RE::Workshop::SetSelectedEditItem(RE::ObjectRefHandle());
            a_menu.UpdateRequirements(false);
            Value list;
            const std::uint32_t lines = a_menu.menuObj.GetMember(MEMBER, &list) && list.IsArray() ? list.GetArraySize() : 0;
            std::uint32_t line = 0;
            for (const auto& [component, count] : *needed) {
                if (!component || count.i == 0) {
                    continue;
                }
                Value entry;
                std::string text;
                std::string counts;
                if (line < lines && list.GetElement(line, &entry) && entry.IsObject()) {
                    for (const auto& [member, target] : { std::pair("text", &text), std::pair("counts", &counts) }) {
                        Value value;
                        if (entry.GetMember(member, &value) && value.IsString()) {
                            *target = value.GetString();
                        }
                    }
                }
                const std::string name(RE::TESFullName::GetFullName(*component));
                a_tally.check(BINDING, !name.empty() && text.contains(name) && counts.contains(std::format("/{}<", count.i)), [&] {
                    return std::format("line {} of {} is '{}' '{}', not {} of '{}'", line, lines, text, counts, count.i, name);
                });
                ++line;
            }
            a_tally.check(BINDING, line == lines, [&] {
                return std::format("{} lines for {} components", lines, line);
            });
        }

        void judgeMenu(State& a_state)
        {
            const auto menu = workshopMenu();
            const auto [row, node] = findRecipe();
            if (!menu || !node) {
                return a_state.tally.leave({ "Workshop::GetAvailableCount", "WorkshopMenu::UpdateRequirements" }, "no recipe is selected in the menu");
            }
            RE::PlayerCharacter::SetGodMode(false);
            judgeRequirements(a_state.tally, *menu, row, *node);
            judgeCount(a_state.tally, row, *node);
            RE::PlayerCharacter::SetGodMode(true);
            judgeCount(a_state.tally, row, *node);
        }

        /**
         * Takes the lamp into the hand and asks for the next status the game finds for it.
         */
        void grabLamp(State& a_state)
        {
            using RE::Workshop::ItemMovedEvent;
            using RE::Workshop::PlacementStatusEvent;
            const auto lamp = get(a_state.lamp);
            ContextData context(RE::PlayerCharacter::GetSingleton());
            a_state.lampAt = { lamp->data.location.x, lamp->data.location.y, lamp->data.location.z };
            a_state.statuses = std::make_shared<r38::Sink<PlacementStatusEvent, Status>>(PlacementStatusEvent::GetEventSource(), [](const PlacementStatusEvent& a_event) {
                return a_event.value;
            });
            a_state.moves = std::make_shared<r38::Sink<ItemMovedEvent, RE::TESFormID>>(ItemMovedEvent::GetEventSource(), [](const ItemMovedEvent& a_event) {
                return a_event.movedItem ? a_event.movedItem->GetFormID() : 0;
            });
            RE::Workshop::SetSelectedEditItem(a_state.lamp);
            RE::Workshop::UpdateActiveEdit(context, false);
            *RE::Workshop::CurrentPlacementStatus = NO_STATUS;
        }

        /**
         * The status is the one the menu was told last. Then the held lamp, moved off, is let go of: it is back where it was and out of the
         * hand.
         */
        void judgeCancel(State& a_state)
        {
            constexpr auto STATUS = "Workshop::CurrentPlacementStatus";
            constexpr auto CANCEL = "Workshop::CancelActiveEdit";
            constexpr float ASIDE = 90.0F;
            const auto lamp = get(a_state.lamp);
            const auto told = a_state.statuses->events();
            const auto status = *RE::Workshop::CurrentPlacementStatus;
            if (!told.empty()) {
                a_state.tally.check(STATUS, told.back() == status, [&] {
                    return std::format("it is {}, and the menu was told {}", std::to_underlying(status), std::to_underlying(told.back()));
                });
            }
            if (!RE::Workshop::HasActiveEditItem() || *RE::Workshop::PlacementItem != a_state.lamp) {
                return a_state.tally.leave({ CANCEL }, "the lamp isn't held");
            }
            lamp->data.location.x = a_state.lampAt.x + ASIDE;
            lamp->data.location.y = a_state.lampAt.y - ASIDE;
            const auto movesBefore = a_state.moves->events().size();
            const ContextData context(RE::PlayerCharacter::GetSingleton());
            RE::Workshop::CancelActiveEdit(context);
            const float x = lamp->data.location.x - a_state.lampAt.x;
            const float y = lamp->data.location.y - a_state.lampAt.y;
            const float z = lamp->data.location.z - a_state.lampAt.z;
            a_state.tally.check(CANCEL, isNear(x, 0.0F, 0.1F) && isNear(y, 0.0F, 0.1F) && isNear(z, 0.0F, 0.1F), [&] {
                return std::format("the lamp is {}, {}, {} units off", x, y, z);
            });
            a_state.tally.check(CANCEL, !RE::Workshop::HasActiveEditItem() && !*RE::Workshop::PlacementItem, "something is still held");
            const auto moves = a_state.moves->events();
            a_state.tally.check(CANCEL, moves.size() == movesBefore + 1 && moves.back() == lamp->GetFormID(), "no event tells that the lamp moved");
        }

        /**
         * The lamp as a new thing where it stands: it is placed only while the status is that it can be, and then it is linked to what it
         * rests on.
         */
        void judgePlacing(State& a_state)
        {
            constexpr auto STATUS = "Workshop::CurrentPlacementStatus";
            constexpr auto SUPPORT = "Workshop::PlacementSupport";
            // the keyword that links an item to the one it stands on, what the last update found about the held item (two reasons against
            // it and one for it), and whether the item stood in the world before
            static const REL::Relocation<RE::BGSKeyword**> stacked{ REL::RelocationID(922838, 2689891, 922838, 4797181) };
            static const REL::Relocation<bool*> isRefused{ REL::VariantID(371785, 2689847, 0x59414E6, 4797139) };
            static const REL::Relocation<bool*> isRefusedToo{ REL::VariantID(597245, 2689848, 0x59414E7, 4797140) };
            static const REL::Relocation<bool*> isAllowed{ REL::VariantID(882411, 2661519, 0x3702EDA) };
            static const REL::Relocation<bool*> wasThere{ REL::VariantID(657577, 2661518, 0x3702ED9) };
            const auto lamp = get(a_state.lamp);
            const auto support = get(a_state.support);
            const auto workshop = get(a_state.workshop);
            auto* keyword = *stacked;
            if (!keyword || !RE::PlayerCharacter::GetSingleton()->IsGodMode() || !RE::Workshop::IsReferenceWithinBuildableArea(*workshop, *lamp)) {
                return a_state.tally.leave({ SUPPORT }, "the lamp isn't where the workshop builds, or building isn't free");
            }
            // a thing with points to snap to isn't linked, whatever it rests on: the lamp's go by another name for now
            auto* root = lamp->Get3D();
            auto* points = root ? root->GetExtraData("CPA") : nullptr;
            RE::BSFixedString none;
            const Swapped hidden(points ? points->name : none, RE::BSFixedString("REBench"));
            ContextData context(RE::PlayerCharacter::GetSingleton());
            const Swapped one(*isRefused, false);
            const Swapped two(*isRefusedToo, false);
            const Swapped three(*isAllowed, true);
            const Swapped four(*wasThere, false);
            const Swapped rests(*RE::Workshop::PlacementSupport, a_state.support);
            const Swapped status(*RE::Workshop::CurrentPlacementStatus, Status::kIntersecting);
            const Swapped next(RE::Workshop::GetNextPlacementStatus(), Status::kValidPlacement);
            RE::Workshop::SetSelectedEditItem(a_state.lamp);
            const bool isForced = RE::Workshop::PlaceCurrentReference(context);
            a_state.tally.answer(STATUS, isForced, false);
            a_state.tally.pointer(SUPPORT, lamp->GetLinkedRef(keyword), static_cast<RE::TESObjectREFR*>(nullptr));
            bool isPlaced = false;
            if (!isForced) {
                *RE::Workshop::CurrentPlacementStatus = Status::kValidPlacement;
                isPlaced = RE::Workshop::PlaceCurrentReference(context);
                a_state.tally.answer(STATUS, isPlaced, true);
            }
            if (isForced || isPlaced) {
                RE::Workshop::Budget::RemoveObject(*lamp);
            }
            if (!isPlaced || !root || root->GetExtraData("CPA")) {
                a_state.tally.leave({ SUPPORT }, "the lamp wasn't placed, or still has points to snap to");
            } else {
                a_state.tally.pointer(SUPPORT, lamp->GetLinkedRef(keyword), support.get());
            }
            lamp->SetLinkedRef(nullptr, keyword);
            RE::Workshop::SetSelectedEditItem(RE::ObjectRefHandle());
        }

        /**
         * Places the things near the workshop the player is at and has them belong to it.
         */
        Step setUp(Context& a_ctx, State& a_state)
        {
            if (workshopMenu()) {
                return Step::fail("set up: the build mode is on already");
            }
            RE::Workshop::StartWorkshopStatus status{};
            auto* workshop = RE::Workshop::FindNearbyWorkshop(status);
            if (!workshop) {
                return Step::skip("no workshop around the player: run it in a settlement (setup/sanctuary)");
            }
            a_state.workshop = workshop->GetHandle();
            const auto base = [](const RE::TESFormID a_id) {
                return RE::TESForm::GetFormByID<RE::TESBoundObject>(a_id);
            };
            a_state.one = a_state.things.place(a_ctx, base(GENERATOR), ahead(300.0F));
            a_state.other = a_state.things.place(a_ctx, base(GENERATOR), ahead(300.0F, 300.0F));
            a_state.lamp = a_state.things.place(a_ctx, base(LAMP), ahead(300.0F, -300.0F));
            a_state.support = a_state.things.place(a_ctx, base(GENERATOR), ahead(300.0F, -600.0F));
            for (const auto& handle : { a_state.one, a_state.other, a_state.lamp, a_state.support }) {
                const auto item = get(handle);
                if (!item) {
                    a_state.things.removeAll(a_ctx);
                    return Step::fail("set up: a thing wasn't placed");
                }
                RE::Workshop::SetIsWorkshopItem(*item, true, workshop);
            }
            a_state.wasGod = RE::PlayerCharacter::GetSingleton()->IsGodMode();
            return a_state.phase.to(a_ctx, 1);
        }

        /**
         * Leaves the build mode and takes the things out of the workshop and away. The mode's message boxes are answered until none has come
         * for a second.
         */
        Step finish(Context& a_ctx, State& a_state)
        {
            constexpr std::uint32_t CLOSING = 600;
            constexpr std::uint32_t QUIET = 60;
            const auto waited = a_state.phase.waited(a_ctx);
            if (answerBox()) {
                a_state.boxAt = a_ctx.frame();
            }
            if (workshopMenu()) {
                a_state.boxAt = a_ctx.frame();
                if (waited % QUIET == 1) {
                    RE::Workshop::RequestExitWorkshop(false);
                }
                if (waited < CLOSING) {
                    return Step::next();
                }
                a_state.failure += "the build mode doesn't end";
            } else if (waited < CLOSING * 2 && a_ctx.frame() - a_state.boxAt < QUIET) {
                return Step::next();
            }
            a_state.statuses.reset();
            a_state.moves.reset();
            RE::PlayerCharacter::SetGodMode(a_state.wasGod);
            const auto workshop = get(a_state.workshop);
            if (auto* data = dataOf(a_state)) {
                for (const auto& handle : { a_state.wire, a_state.one, a_state.other, a_state.lamp, a_state.support }) {
                    if (const auto item = get(handle)) {
                        data->RemoveItem(*item);
                        RE::Workshop::SetIsWorkshopItem(*item, false, workshop.get());
                    }
                }
                data->CleanUpEmptyPowerGrids();
            }
            a_state.things.removeAll(a_ctx);
            const auto result = a_state.tally.result(a_ctx);
            return a_state.failure.empty() ? result : Step::fail(a_state.failure + "; " + result.message);
        }

        Step buildStep(Context& a_ctx)
        {
            enum : std::uint32_t
            {
                kSetUp,
                kLoad,
                kOpen,
                kMenu,
                kLook,
                kWire,
                kHold,
                kPlace,
                kFinish
            };

            constexpr std::uint32_t LOADING = 900;
            constexpr std::uint32_t OPENING = 900;
            constexpr std::uint32_t BODIES = 200;
            constexpr std::uint32_t HOLDING = 180;
            auto& state = a_ctx.state<State>();
            const auto waited = state.phase.waited(a_ctx);
            const auto giveUp = [&](const char* a_why) {
                state.failure = a_why;
                return state.phase.to(a_ctx, kFinish);
            };
            if (state.phase.at == kSetUp) {
                return setUp(a_ctx, state);
            }
            if (state.phase.at == kFinish) {
                return finish(a_ctx, state);
            }
            if (answerBox()) {
                // the game stands still behind a box
                state.boxAt = a_ctx.frame();
                return Step::next();
            }
            if (state.phase.at > kOpen && !workshopMenu()) {
                return giveUp("the build mode ended by itself");
            }
            switch (state.phase.at) {
            case kLoad:
                if (!state.things.isLoaded()) {
                    return waited < LOADING ? Step::next() : giveUp(("set up: the 3D never came of " + state.things.unloaded()).c_str());
                }
                RE::Workshop::StartWorkshop(get(state.workshop).get());
                return state.phase.to(a_ctx, kOpen);
            case kOpen:
                if (!workshopMenu() || waited < 90 || a_ctx.frame() - state.boxAt < 60) {
                    return waited < OPENING ? Step::next() : giveUp("set up: the build mode didn't start");
                }
                return state.phase.to(a_ctx, kMenu);
            case kMenu:
                if (waited < 5) {
                    return Step::next();
                }
                judgeMenu(state);
                // everything can be built from here on
                RE::PlayerCharacter::SetGodMode(true);
                return state.phase.to(a_ctx, kLook);
            case kLook:
                if (waited < 5 || waited % 20 != 0 || !judgeReach(state, waited >= BODIES)) {
                    return Step::next();
                }
                judgeWire(a_ctx, state);
                return state.phase.to(a_ctx, kWire);
            case kWire:
                if (waited < 30) {
                    return Step::next();
                }
                judgeWireGone(state);
                grabLamp(state);
                return state.phase.to(a_ctx, kHold);
            case kHold:
                if (waited < 10 || (state.statuses->events().empty() && waited < HOLDING)) {
                    return Step::next();
                }
                judgeCancel(state);
                return state.phase.to(a_ctx, kPlace);
            case kPlace:
                judgePlacing(state);
                return state.phase.to(a_ctx, kFinish);
            default:
                return Step::fail("no such phase");
            }
        }
    }

    REBENCH_PROBE("R46", "build-mode", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 4000,
            .description = "the build mode of the workshop around the player (setup/sanctuary): what the menu can build and what it needs, the reach, a wire between two own "
                           "generators, an own lamp held, let go of and placed",
        },
        buildStep);
}
