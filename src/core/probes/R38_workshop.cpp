// Probes of the workshop's questions and helpers: they go by the selected item and the current workshop, which are set to references
// of the probe's own for the call, so no settlement is needed.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/PowerUtils.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/Workshop.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_workshop
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using r32_common::forEachForm;
        using Reference = RE::NiPointer<RE::TESObjectREFR>;

        // TESForm::formFlags of a reference that is destroyed
        constexpr std::uint32_t DESTROYED = 1U << 23;

        /**
         * A thing the workshop builds by a recipe without conditions, and that isn't an actor or something for the inventory; null without
         * one.
         */
        RE::TESBoundObject* findBuildable()
        {
            RE::TESBoundObject* found = nullptr;
            forEachForm<RE::BGSConstructibleObject>([&](RE::BGSConstructibleObject& a_recipe) {
                auto* made = !found && a_recipe.createdItem ? a_recipe.createdItem->As<RE::TESBoundObject>() : nullptr;
                if (made && !a_recipe.conditions.head && (made->GetFormType() == RE::ENUM_FORM_ID::kSTAT || made->GetFormType() == RE::ENUM_FORM_ID::kMSTT)) {
                    found = made;
                }
            });
            return found && RE::Workshop::GetRecipe(found->GetFormID()) ? found : nullptr;
        }

        struct Placed
        {
            RE::ObjectRefHandle item;
            RE::ObjectRefHandle container;
            RE::ObjectRefHandle terminal;
        };

        /**
         * One reference of a base above the player, noted as the probe's own.
         */
        RE::ObjectRefHandle place(Context& ctx, RE::TESBoundObject* a_base)
        {
            if (!a_base) {
                return {};
            }
            auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
            spot.z += 400.0F;
            const auto handle = f4cf::game::placeInWorld(*a_base, spot, 0.0F);
            if (const auto reference = handle.get()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void remove(Context& ctx, const RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : Reference()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
        }

        /**
         * What may be done with an item, asked of one the workshop builds, of the same one destroyed, and of the player, who has no recipe.
         */
        void judgeItem(Tally& a_tally, RE::TESObjectREFR& a_item)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& selected = *RE::Workshop::PlacementItem;
            a_tally.answer("Workshop::CanStoreRef", RE::Workshop::CanStoreRef(a_item), true);
            a_tally.answer("Workshop::CanStoreRef", RE::Workshop::CanStoreRef(player), false);
            a_tally.answer("Workshop::ItemNeedsRepair", RE::Workshop::ItemNeedsRepair(&a_item), false);
            a_tally.answer("Workshop::ItemNeedsRepair", RE::Workshop::ItemNeedsRepair(nullptr), false);
            a_tally.answer("Workshop::WorkshopCanScrapRef", RE::Workshop::WorkshopCanScrapRef(player, false), false);
            // the recipe's own mark on the base says whether it can be taken apart
            a_tally.answer("Workshop::WorkshopCanScrapRef", RE::Workshop::WorkshopCanScrapRef(a_item, false), RE::Workshop::HasRecipe(a_item));
            {
                // only the flag of the reference changes: the answers of all three turn, and that of the selection doesn't
                const Swapped destroyed(a_item.formFlags, a_item.formFlags | DESTROYED);
                a_tally.answer("Workshop::ItemNeedsRepair", RE::Workshop::ItemNeedsRepair(&a_item), true);
                a_tally.answer("Workshop::CanStoreRef", RE::Workshop::CanStoreRef(a_item), false);
                const Swapped held(selected, a_item.GetHandle());
                a_tally.answer("Workshop::CanStorePlacementItem", RE::Workshop::CanStorePlacementItem(), false);
                a_tally.answer("Workshop::CanSelectPlacementRef", RE::Workshop::CanSelectPlacementRef(), true);
            }
            {
                const Swapped held(selected, a_item.GetHandle());
                a_tally.answer("Workshop::CanStorePlacementItem", RE::Workshop::CanStorePlacementItem(), true);
                a_tally.answer("Workshop::CanSelectPlacementRef", RE::Workshop::CanSelectPlacementRef(), true);
            }
            for (const auto& handle : { RE::ObjectRefHandle(), player.GetHandle() }) {
                const Swapped held(selected, handle);
                a_tally.answer("Workshop::CanStorePlacementItem", RE::Workshop::CanStorePlacementItem(), false);
                // the player isn't ruled out here
                if (!handle) {
                    a_tally.answer("Workshop::CanSelectPlacementRef", RE::Workshop::CanSelectPlacementRef(), false);
                }
            }
        }

        /**
         * What the workshop keeps in its extra data: a list of removed items with one count of the probe's own, and no power grid.
         */
        void judgeKept(Tally& a_tally, RE::TESObjectREFR& a_container, RE::TESObjectREFR& a_item)
        {
            auto* data = makeExtra<RE::Workshop::ExtraData>();
            auto* info = RE::malloc<RE::Workshop::DeletedItemInfo>();
            auto* stored = a_item.GetObjectReference();
            info->formID = stored->GetFormID();
            info->count = 17;
            data->deletedItems.push_back(info);
            const Swapped current(*RE::Workshop::CurrentWorkshop, a_container.GetHandle());
            // no extra data yet: nothing is stored
            const auto without = RE::Workshop::GetStoredItemCount(*stored);
            a_container.extraList->AddExtra(data);
            const auto seen = RE::Workshop::GetStoredItemCount(*stored);
            const auto other = RE::Workshop::GetStoredItemCount(*a_container.GetObjectReference());
            // a count read for another form, or from another workshop, isn't 17
            a_tally.check("Workshop::GetStoredItemCount", without == 0 && seen == 17 && other == 0, [&] {
                return std::format("{} without the list, {} with it, {} of another form", without, seen, other);
            });

            const auto& power = *RE::ActorValue::GetSingleton()->powerGenerated;
            a_tally.answer("Workshop::ExtraData::IsPowered", data->IsPowered(a_item), false);
            const float before = a_item.GetBaseActorValue(power);
            a_item.SetBaseActorValue(power, 5.0F);
            if (fEqual(a_item.GetBaseActorValue(power), 5.0F) && !RE::PowerUtils::ItemInterruptsPower(a_item)) {
                // what makes power has it, without a grid
                a_tally.answer("Workshop::ExtraData::IsPowered", data->IsPowered(a_item), true);
            }
            a_item.SetBaseActorValue(power, before);
            // the extra goes with the container; its list is emptied here, where it was filled
            data->deletedItems.clear();
            RE::free(info);
        }

        /**
         * The containers a workshop shares: the workshop first when it is a container itself, and the player only when he isn't left out.
         */
        void judgeContainers(Tally& a_tally, RE::TESObjectREFR& a_container)
        {
            const Swapped current(*RE::Workshop::CurrentWorkshop, a_container.GetHandle());
            const auto* player = RE::PlayerCharacter::GetSingleton();
            for (const bool isSkipped : { true, false }) {
                RE::BSScrapArray<RE::NiPointer<RE::TESObjectREFR>> containers;
                RE::Workshop::CollectLinkedWorkshopContainers(containers, isSkipped);
                const bool hasPlayer = std::ranges::any_of(containers, [&](const auto& a_reference) {
                    return a_reference.get() == player;
                });
                a_tally.check("Workshop::CollectLinkedWorkshopContainers", !containers.empty() && containers[0].get() == &a_container && hasPlayer == !isSkipped, [&] {
                    return std::format("{} containers, the player among them {}, skipped {}", containers.size(), hasPlayer, isSkipped);
                });
            }
        }

        /**
         * The holotape a terminal's base comes with goes to the player when the terminal is about to go. The terminal is the probe's own and
         * holds nothing itself; its base is, for the call, one of the game's that has a holotape, and one that has none.
         */
        void judgeHolotape(Tally& a_tally, RE::TESObjectREFR& a_terminal)
        {
            const std::string binding = "Workshop::FindAndRemoveHolotapeFromTerminal";
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto tapeOf = [](const RE::TESContainer* a_container) {
                RE::TESBoundObject* tape = nullptr;
                for (std::uint32_t i = 0; a_container && i < a_container->numContainerObjects; ++i) {
                    auto* object = a_container->containerObjects[i] ? a_container->containerObjects[i]->obj : nullptr;
                    if (object && object->GetFormType() == RE::ENUM_FORM_ID::kNOTE) {
                        tape = object;
                    }
                }
                return tape;
            };
            // how many of a tape the player has, or how many kinds of things
            const auto held = [player](const RE::TESBoundObject* a_tape) -> std::size_t {
                return a_tape ? player->GetInventoryObjectCount(a_tape) : player->inventoryList ? player->inventoryList->data.size() : 0;
            };
            if (a_terminal.inventoryList) {
                return;
            }
            bool isFull = false;
            bool isEmpty = false;
            forEachForm<RE::BGSTerminal>([&](RE::BGSTerminal& a_base) {
                const Swapped base(a_terminal.data.objectReference, static_cast<RE::TESBoundObject*>(&a_base));
                const auto* container = a_terminal.HasContainer();
                auto* tape = tapeOf(container);
                auto& isDone = tape ? isFull : isEmpty;
                // with more than one thing in it, which of them it takes isn't this probe's to say
                if (isDone || !container || container->numContainerObjects > 1) {
                    return;
                }
                isDone = true;
                const auto before = held(tape);
                RE::Workshop::FindAndRemoveHolotapeFromTerminal(a_terminal);
                const auto after = held(tape);
                a_tally.answer(binding, after != before, tape != nullptr, [&] {
                    return std::format("terminal {:08X}: {} before, {} after", a_base.GetFormID(), before, after);
                });
                if (tape && after > before) {
                    RE::TESObjectREFR::RemoveItemData taken(tape, 1);
                    player->RemoveItem(taken);
                }
            });
        }

        /**
         * Two pieces of arithmetic on structs of the probe's own: how often a recipe can be built from what the player holds, and an item
         * put onto the ground.
         */
        void judgeArithmetic(Tally& a_tally)
        {
#ifdef ENABLE_FALLOUT_VR
            // 1.10.984 and later have this one inlined
            auto* caps = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xF);
            RE::TESObjectREFR* player = RE::PlayerCharacter::GetSingleton();
            const auto held = caps ? player->GetInventoryObjectCount(caps) : 0;
            if (held >= 4) {
                bool isScaled = false;
                bool hasAll = true;
                std::uint32_t limit = 99999;
                const RE::Workshop::RecipeBuildCount count{ &isScaled, &player, &hasAll, &limit };
                // a quarter of what he holds can be paid four times; the caller goes on while nothing is missing
                const bool goesOn = count.Count(caps, held / 4);
                a_tally.answer("Workshop::RecipeBuildCount::Count", goesOn && hasAll && limit == held / (held / 4), true, [&] {
                    return std::format("a limit of {} with {} held", limit, held);
                });
                const bool still = count.Count(caps, held + 1);
                a_tally.answer("Workshop::RecipeBuildCount::Count", still || hasAll, false);
            }
#endif
            const std::string binding = "Workshop::GroundInfo::ClampToGround";
            Blank<RE::Workshop::GroundInfo> ground;
            Blank<RE::Workshop::PlacementItemData> item;
            ground->groundHeight = 100.0F;
            item->zOffset = 5.0F;
            RE::NiPoint3 position(11.0F, 22.0F, 900.0F);
            const bool isMoved = ground->ClampToGround(*item, position, true);
            // the height is the ground's and the item's own offset; the place on it stays
            a_tally.answer(binding, isMoved, true);
            a_tally.check(binding, fEqual(position.x, 11.0F) && fEqual(position.y, 22.0F) && fEqual(position.z, 105.0F), [&] {
                return std::format("({}, {}, {})", position.x, position.y, position.z);
            });
            // far above the ground and not forced: it stays where it is
            position.z = 90000.0F;
            a_tally.answer(binding, ground->ClampToGround(*item, position, false), false);
            a_tally.check(binding, fEqual(position.z, 90000.0F));
            // an item that is only lifted: the answer is no, and below the ground it still comes up to it
            item->clampUp = true;
            position.z = 3.0F;
            a_tally.answer(binding, ground->ClampToGround(*item, position, false), false);
            a_tally.check(binding, fEqual(position.z, 105.0F), [&] {
                return std::format("lifted to {}", position.z);
            });
        }

        REBENCH_PROBE("R38", "workshop-own", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "what the workshop may do with an item, a container and a terminal of the probe's own, set as the selected item and the current workshop for the "
                               "call; the arithmetic of a recipe and of the ground on structs of its own",
            },
            [](Context& ctx) -> Step {
                RE::TESObjectCONT* box = nullptr;
                RE::BGSTerminal* terminal = nullptr;
                forEachForm<RE::TESObjectCONT>([&](RE::TESObjectCONT& a_container) {
                    box = !box && a_container.GetModel() && *a_container.GetModel() ? &a_container : box;
                });
                forEachForm<RE::BGSTerminal>([&](RE::BGSTerminal& a_terminal) {
                    terminal = !terminal && a_terminal.GetModel() && *a_terminal.GetModel() ? &a_terminal : terminal;
                });
                const Placed placed{ place(ctx, findBuildable()), place(ctx, box), place(ctx, terminal) };
                const auto item = placed.item ? placed.item.get() : Reference();
                const auto container = placed.container ? placed.container.get() : Reference();
                const auto console = placed.terminal ? placed.terminal.get() : Reference();
                Tally tally;
                if (item) {
                    judgeItem(tally, *item);
                }
                if (item && container) {
                    judgeKept(tally, *container, *item);
                    judgeContainers(tally, *container);
                }
                if (console) {
                    judgeHolotape(tally, *console);
                }
                judgeArithmetic(tally);
                remove(ctx, placed.item);
                remove(ctx, placed.container);
                remove(ctx, placed.terminal);
                return tally.result(ctx);
            });
    }
}
