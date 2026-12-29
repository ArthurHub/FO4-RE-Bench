// What functions of weapons, bodies, menus' models, graphs and saves change, seen where the engine calls them.

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSLoadGameBuffer.h"
#include "RE/Bethesda/BGSMod.h"
#include "RE/Bethesda/BGSSaveGameBuffer.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSFlattenedBoneTree.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/IOTask.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiLight.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R38_people.h"
#include "core/probes/R40_common.h"
#include "core/probes/R40_table.h"

namespace re_bench::probe::r40
{
    namespace
    {
        using Rows = std::vector<re::EffectRow>;

        // ------------------------------------------------------------------------------------------------------------ weapons

        /**
         * The muzzle flashes of an actor's weapons that are lit now.
         */
        std::vector<const RE::MuzzleFlash*> litFlashes(const RE::TESObjectREFR* a_shooter)
        {
            std::vector<const RE::MuzzleFlash*> lit;
            const auto* actor = a_shooter ? a_shooter->As<RE::Actor>() : nullptr;
            auto* data = actor && actor->currentProcess ? actor->currentProcess->middleHigh : nullptr;
            if (!data) {
                return lit;
            }
            const RE::BSAutoLock lock(data->equippedItemsLock);
            for (const auto& item : data->equippedItems) {
                if (item.data && className(item.data.get()) == "EquippedWeaponData") {
                    const auto* flash = static_cast<const RE::EquippedWeaponData*>(item.data.get())->muzzleFlash;
                    if (flash && flash->enabled && flash->updateLight) {
                        lit.push_back(flash);
                    }
                }
            }
            return lit;
        }

        /**
         * How often an actor's process holds an object, one more when a stack of his inventory says that it is worn.
         */
        std::uint32_t timesEquipped(const RE::Actor& a_actor, const RE::TESForm* a_object)
        {
            auto* data = a_actor.currentProcess ? a_actor.currentProcess->middleHigh : nullptr;
            std::uint32_t held = r38::isWorn(a_actor, a_object) ? 1 : 0;
            if (data) {
                const RE::BSAutoLock lock(data->equippedItemsLock);
                for (const auto& item : data->equippedItems) {
                    held += item.item.object == a_object ? 1 : 0;
                }
            }
            return held;
        }

        Rows weaponRows()
        {
            return {
                // a flash that is lit now and wasn't before shows for as long as its projectile says
                row("MuzzleFlash::SpawnMuzzleFlash",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shooter = arg<RE::TESObjectREFR>(a_call, 0);
                        return [shooter, before = litFlashes(shooter)](const Call&, EffectTally& a_tally) {
                            for (const auto* flash : litFlashes(shooter)) {
                                if (std::ranges::contains(before, flash) || !flash->projectileBase) {
                                    continue;
                                }
                                const float wanted = flash->projectileBase->data.muzzleFlashDuration;
                                a_tally.check(isNear(flash->durationTimer, wanted), [&] {
                                    return std::format("the flash shows for {} s, its projectile says {}", flash->durationTimer, wanted);
                                });
                                a_tally.changed();
                            }
                        };
                    }),
                row("MuzzleFlash::AttachLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* flash = arg<RE::MuzzleFlash>(a_call, 0);
                        return [flash, before = flash->light.get()](const Call&, EffectTally& a_tally) {
                            const auto* light = flash->light.get();
                            a_tally.check(!light || className(light).ends_with("Light"), "what it keeps is no light");
                            if (light && light != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("MuzzleFlash::UpdateLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* flash = arg<RE::MuzzleFlash>(a_call, 0);
                        if (!flash->light) {
                            return {};
                        }
                        const bool moves = (a_call.args[1] & 0xFF) != 0;
                        return [flash, moves, light = flash->light, before = flash->light->dimmer, place = flash->light->local.translate](const Call&, EffectTally& a_tally) {
                            a_tally.became("how bright the light is", before, light->dimmer, flash->enabled ? 1.0F : 0.0F);
                            a_tally.check(moves || isNear(place, light->local.translate), "the light has moved, though it wasn't told to");
                        };
                    }),
                // the flat games' player has his flash in his first person nodes; everybody else's lies in the world
                row("MuzzleFlash::Position3D",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* flash = arg<RE::MuzzleFlash>(a_call, 0);
                        const auto* shooter = arg<const RE::TESObjectREFR>(a_call, 1);
                        const bool isOwnView = !REL::Module::IsVR() && shooter == RE::PlayerCharacter::GetSingleton();
                        if (!flash->flash3D || !flash->fireNode || !shooter || isOwnView || !shooter->Get3D()) {
                            return {};
                        }
                        return [flash = flash->flash3D, node = flash->fireNode, before = flash->flash3D->local.translate](const Call&, EffectTally& a_tally) {
                            const auto& after = flash->local.translate;
                            const auto& wanted = node->world.translate;
                            a_tally.check(isNear(after, wanted, 0.1F), [&] {
                                return std::format("the flash is at {}, the fire node at {}", text(after), text(wanted));
                            });
                            if (!isNear(before, after, 1.0F)) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the parameters ask for a queued unequip at times: that one comes later
                row("ActorEquipManager::Unequip",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* actor = arg<const RE::Actor>(a_call, 1);
                        const auto* object = arg<const RE::BGSObjectInstance>(a_call, 2)->object;
                        const auto* params = arg<const RE::ObjectEquipParams>(a_call, 3);
                        if (!actor || !object || params->queueEquip) {
                            return {};
                        }
                        return [actor, object, before = timesEquipped(*actor, object)](const Call&, EffectTally& a_tally) {
                            const auto after = timesEquipped(*actor, object);
                            a_tally.check(after < before || before == 0, [&] {
                                return std::format("worn or held {} times before, {} after", before, after);
                            });
                            if (after < before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSMod::Template::Items::CreateInstanceDataForReference",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* reference = arg<const RE::TESObjectREFR>(a_call, 0);
                        const auto has = [reference] {
                            return reference && reference->extraList && reference->extraList->HasType(RE::EXTRA_DATA_TYPE::kObjectInstance);
                        };
                        return [has, before = has()](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(!answer(a_done) || has(), "it says that mods were added, but the reference has none");
                            if (answer(a_done) && !before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------------- bodies

        /**
         * How many of a biped's slots an object has.
         */
        std::uint32_t slotsOf(const RE::BipedAnim& a_biped, const RE::TESForm* a_object)
        {
            std::uint32_t count = 0;
            for (const auto& slot : a_biped.object) {
                count += slot.parent.object == a_object ? 1 : 0;
            }
            return count;
        }

        Rows bodyRows()
        {
            return {
                // an armor none of whose addons fits the race fills nothing
                row("TESObjectARMO::AddToBiped",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* armor = arg<const RE::BGSObjectInstance>(a_call, 0)->object;
                        const auto* biped = arg<const RE::BSTSmartPointer<RE::BipedAnim>>(a_call, 2)->get();
                        if (!armor || !biped) {
                            return {};
                        }
                        return [armor, biped, before = slotsOf(*biped, armor)](const Call&, EffectTally& a_tally) {
                            const auto after = slotsOf(*biped, armor);
                            a_tally.check(after >= before, "the armor has fewer slots than before");
                            if (after > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Actor::MovetoHigh",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* actor = arg<const RE::Actor>(a_call, 0);
                        const auto* process = actor->currentProcess;
                        if (!process) {
                            return {};
                        }
                        return [actor, process, before = static_cast<std::int32_t>(process->processLevel)](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done) || actor->currentProcess != process) {
                                return;
                            }
                            a_tally.became("the process level", before, static_cast<std::int32_t>(process->processLevel), 0);
                            a_tally.check(process->high != nullptr, "the process has no high data");
                        };
                    }),
                row("AIProcess::MoveToHigh",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* process = arg<const RE::AIProcess>(a_call, 0);
                        return [process, before = static_cast<std::int32_t>(process->processLevel)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the process level", before, static_cast<std::int32_t>(process->processLevel), 0);
                            a_tally.check(process->middleLow && process->middleHigh && process->high && process->cachedValues, "a part of the process's data is missing");
                        };
                    }),
                // it leaves an essential actor as he is
                row("Actor::DoDeathStuff",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* actor = arg<const RE::Actor>(a_call, 0);
                        if (actor->boolFlags.any(RE::Actor::BOOL_FLAGS::kEssential)) {
                            return {};
                        }
                        return [actor, before = static_cast<std::uint32_t>(actor->lifeState), fights = actor->combatController != nullptr](const Call&, EffectTally& a_tally) {
                            const auto after = static_cast<std::uint32_t>(actor->lifeState);
                            constexpr std::uint32_t DYING = 1;
                            constexpr std::uint32_t DEAD = 2;
                            a_tally.check((after == DYING || after == DEAD) && !actor->combatController, [&] {
                                return std::format("life state {} before, {} after, {}", before, after, actor->combatController ? "still fighting" : "out of combat");
                            });
                            if (before != after || fights) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSFlattenedBoneTree::ConvertNodeTree",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const RE::NiPointer<RE::NiAVObject> root(arg<RE::NiAVObject>(a_call, 0));
                        if (!root) {
                            return {};
                        }
                        return [root, parent = root->parent](const Call& a_done, EffectTally& a_tally) {
                            const auto* tree = reinterpret_cast<const RE::NiAVObject*>(a_done.result);
                            const bool isTree = tree && className(tree) == "BSFlattenedBoneTree";
                            a_tally.check(tree == root.get() || isTree, "what it gives is neither the root nor a flattened tree");
                            if (isTree && tree != root.get()) {
                                a_tally.check(tree->parent == parent && !root->parent && tree->name == root->name, "the tree isn't in the root's place, or has another name");
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------- menus and HUD

        const RE::LoadedInventoryModel* shownModel(const RE::Inventory3DManager& a_manager)
        {
            return a_manager.loadedModels.empty() ? nullptr : &a_manager.loadedModels.back();
        }

        /**
         * Three numbers of a rotation, which change with it.
         */
        RE::NiPoint3 facing(const RE::NiAVObject& a_model)
        {
            return { a_model.local.rotate[0][0], a_model.local.rotate[1][1], a_model.local.rotate[2][2] };
        }

        Rows menuRows()
        {
            return {
                // a call for what is loading already does nothing, nor one while models are switched off
                row("Inventory3DManager::LoadInventoryItem",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* manager = arg<const RE::Inventory3DManager>(a_call, 0);
                        const auto* form = arg<const RE::TESForm>(a_call, 1);
                        if (!form || !manager->tempRef) {
                            return {};
                        }
                        const auto* shown = shownModel(*manager);
                        const auto isShown = [](const RE::LoadedInventoryModel* a_model) {
                            return a_model && a_model->model && !a_model->model->GetAppCulled();
                        };
                        return [=, task = manager->loadTask.get(), before = isShown(shown) ? shown->model.get() : nullptr](const Call&, EffectTally& a_tally) {
                            const auto* now = shownModel(*manager);
                            const bool loads = manager->loadTask && manager->loadTask.get() != task;
                            const bool shows = !manager->loadTask && isShown(now) && now->model.get() != before;
                            if (shows) {
                                a_tally.check(now->itemBase.get() == form, "the model it shows is another object's");
                            }
                            if (loads || shows) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Inventory3DManager::UnloadInventoryItem",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* manager = arg<const RE::Inventory3DManager>(a_call, 0);
                        const bool loads = manager->loadTask != nullptr;
                        const auto* shown = shownModel(*manager);
                        const auto model = loads || !shown ? RE::NiPointer<RE::NiAVObject>() : shown->model;
                        const bool shows = model && !model->GetAppCulled();
                        return [manager, loads, model, shows](const Call&, EffectTally& a_tally) {
                            a_tally.check(!manager->loadTask && (!model || model->GetAppCulled()), "a load goes on, or the model still shows");
                            if (loads || shows) {
                                a_tally.changed();
                            }
                        };
                    }),
                // a note's model doesn't turn
                row("Inventory3DManager::RotateModel",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* shown = shownModel(*arg<const RE::Inventory3DManager>(a_call, 0));
                        const auto input = *arg<const RE::NiPoint2>(a_call, 1);
                        if (!shown || !shown->model || shown->model->GetAppCulled()) {
                            return {};
                        }
                        const float turns = std::abs(input.x) + std::abs(input.y);
                        return [model = shown->model, before = facing(*shown->model), turns](const Call&, EffectTally& a_tally) {
                            const bool isSame = isNear(before, facing(*model), 1.0E-6F);
                            a_tally.check(turns > 0.0F || isNear(before, facing(*model), 1.0E-4F), "it turns without being told to");
                            if (!isSame && turns > 0.0F) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Inventory3DManager::Display",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* manager = arg<const RE::Inventory3DManager>(a_call, 0);
                        return [manager, before = manager->queueShowItem](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether an item waits to be shown", before, manager->queueShowItem, false);
                            a_tally.check(!before || !manager->itemBase, "the item that waited is still there");
                        };
                    }),
                row("WorkbenchMenuBase::BuildSharedContainer",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* menu = arg<const RE::WorkbenchMenuBase>(a_call, 0);
                        return [menu, before = menu->sharedContainerRef](const Call&, EffectTally& a_tally) {
                            const auto& after = menu->sharedContainerRef;
                            a_tally.check(after && after != before && after->GetObjectReference() && after->inventoryList && !after->inventoryList->data.empty(),
                                "no new container with an object and items of its own");
                            if (after != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // nothing is added for the player, or past the most there can be
                row("CalculateCompassMarkersFunctor::CalculateCompassAngle",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        constexpr std::size_t BEGIN_AT = 0x28;
                        constexpr std::size_t SIZE_AT = 0x30;
                        constexpr std::uint32_t MOST = 48;
                        const auto* markers = &arg<const RE::CalculateCompassMarkersFunctor>(a_call, 0)->markers;
                        const auto target = arg<const RE::ObjectRefHandle>(a_call, 1)->get();
                        const auto icon = static_cast<std::uint32_t>(a_call.args[2]);
                        const bool floats = (a_call.args[3] & 0xFF) != 0;
                        const auto before = at<std::uint32_t>(markers, SIZE_AT);
                        const bool adds = target && target.get() != RE::PlayerCharacter::GetSingleton() && before < MOST;
                        return [=](const Call&, EffectTally& a_tally) {
                            a_tally.became("the number of markers", before, at<std::uint32_t>(markers, SIZE_AT), adds ? before + 1 : before);
                            // the arena's first page holds them all
                            const auto* all = at<const RE::HUDMarkerData*>(markers, BEGIN_AT);
                            if (adds && all) {
                                const auto& marker = all[before];
                                a_tally.check(marker.markerTarget.get() == target && static_cast<std::uint32_t>(marker.markerIconType) == icon &&
                                                  marker.showFloatingQuestMarker == floats,
                                    "the last marker isn't the one it was given");
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------------- graphs

        Rows graphRows()
        {
            return {
                row("BShkbUtils::GraphTraverser::Next",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        constexpr std::size_t BEGIN_AT = 0x30;
                        constexpr std::size_t SIZE_AT = 0x38;
                        const auto* traverser = arg<const void>(a_call, 0);
                        const auto* begin = at<std::uint32_t>(traverser, SIZE_AT) > 0 ? at<const std::uint64_t*>(traverser, BEGIN_AT) : nullptr;
                        const std::uint64_t first = begin ? *begin : 0;
                        return [first](const Call& a_done, EffectTally& a_tally) {
                            a_tally.became("the node it gives", std::uint64_t{ 0 }, static_cast<std::uint64_t>(a_done.result), first);
                        };
                    }),
                row("IAnimationGraphManagerHolder::CreateAnimationGraphManager",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* holder = arg<const RE::IAnimationGraphManagerHolder>(a_call, 0);
                        const auto has = [holder] {
                            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
                            return holder->GetAnimationGraphManagerImpl(manager) && manager;
                        };
                        return [has, before = has()](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(!answer(a_done) || has(), "it says that it made a manager, but the holder has none");
                            if (answer(a_done) && !before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("NiExtraDataContainer::LinkObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* container = arg<const RE::NiExtraDataContainer>(a_call, 0);
                        const auto count = static_cast<std::uint32_t>(a_call.args[2]);
                        return [container, count, before = static_cast<std::uint32_t>(container->size())](const Call&, EffectTally& a_tally) {
                            a_tally.became("the number of extra data", before, static_cast<std::uint32_t>(container->size()), before + count);
                        };
                    }),
                // with a function to attach it a new node gets its parent later
                row("BSConnectPoint::FindOrCreateNode",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const RE::NiPointer<RE::NiNode> root(arg<RE::NiNode>(a_call, 0));
                        const RE::NiPointer<RE::NiNode> parent(arg<RE::NiNode>(a_call, 3));
                        return [root, parent](const Call& a_done, EffectTally& a_tally) {
                            const auto* node = reinterpret_cast<const RE::NiAVObject*>(a_done.result);
                            if (!node) {
                                return;
                            }
                            const auto* above = node;
                            while (above && above != root.get() && above != parent.get()) {
                                above = above->parent;
                            }
                            const bool isQueued = a_done.args[4] != 0 && !node->parent;
                            // the game's names don't differ by case
                            a_tally.check((above || isQueued) && _strnicmp(node->name.c_str(), "P-", 2) == 0, [&] {
                                return std::format("\"{}\" is {} the root", node->name.c_str(), above ? "under" : "not under");
                            });
                            a_tally.changed();
                        };
                    }),
                // the handles that are the actor's graphs' own leave the list
                row("BGSAnimationSystemUtils::ReleaseSubGraph",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        constexpr std::size_t SIZE_AT = 0x18;
                        const auto* handles = arg<const void>(a_call, 1);
                        return [handles, before = at<std::uint32_t>(handles, SIZE_AT)](const Call&, EffectTally& a_tally) {
                            const auto after = at<std::uint32_t>(handles, SIZE_AT);
                            a_tally.check(after <= before, "the list has grown");
                            if (after < before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the task's work may be over at the return already
                row("QueuedFile::QueueMe",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const RE::NiPointer<RE::QueuedFile> file(arg<RE::QueuedFile>(a_call, 0));
                        return [file, before = static_cast<std::uint32_t>(file->queueState)](const Call&, EffectTally& a_tally) {
                            constexpr std::uint32_t QUEUED = 3;
                            const bool waited = before <= 1;
                            const auto after = static_cast<std::uint32_t>(file->queueState);
                            a_tally.check(after >= (waited ? QUEUED : before), [&] {
                                return std::format("its state is {} before and {} after", before, after);
                            });
                            if (waited) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // -------------------------------------------------------------------------------------------------------------- saves

        template <class T>
        T readAt(const void* a_buffer, const std::uint32_t a_at)
        {
            T value{};
            std::memcpy(&value, static_cast<const std::byte*>(a_buffer) + a_at, sizeof(T));
            return value;
        }

        std::uint32_t countStacks(const RE::BGSInventoryItem& a_item)
        {
            std::uint32_t count = 0;
            for (const auto* stack = a_item.stackData.get(); stack; stack = stack->nextStack.get()) {
                ++count;
            }
            return count;
        }

        // a form's ID takes three bytes in a save
        constexpr std::uint32_t SAVED_ID = 3;

        Rows saveRows()
        {
            return {
                // it writes the stacks that follow too: the last one's count and flags are the last six bytes
                row("BGSInventoryItem::Stack::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stack = arg<const RE::BGSInventoryItem::Stack>(a_call, 0);
                        while (stack->nextStack) {
                            stack = stack->nextStack.get();
                        }
                        const auto* buffer = arg<const RE::BGSSaveGameBuffer>(a_call, 1);
                        return [stack, buffer, before = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            constexpr std::uint32_t LAST = sizeof(std::uint32_t) + sizeof(std::uint16_t);
                            const auto after = buffer->bufferPosition;
                            a_tally.check(after >= before + LAST, "it wrote less than a count and flags");
                            if (after < before + LAST) {
                                return;
                            }
                            const auto count = readAt<std::uint32_t>(buffer->buffer, after - LAST);
                            const auto flags = readAt<std::uint16_t>(buffer->buffer, after - LAST + sizeof(count));
                            a_tally.check(count == stack->count && flags == at<std::uint16_t>(&stack->flags, 0), [&] {
                                return std::format("count {}, flags {:X} in the save, {} in the stack", count, flags, stack->count);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BGSInventoryItem::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* item = arg<const RE::BGSInventoryItem>(a_call, 0);
                        const auto* buffer = arg<const RE::BGSSaveGameBuffer>(a_call, 1);
                        return [item, buffer, before = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const auto stacks = countStacks(*item);
                            const bool wrote = buffer->bufferPosition >= before + SAVED_ID + sizeof(stacks);
                            const auto saved = wrote ? readAt<std::uint32_t>(buffer->buffer, before + SAVED_ID) : 0;
                            a_tally.check(wrote && saved == stacks, [&] {
                                return std::format("{} stacks in the save, {} in the item", saved, stacks);
                            });
                            a_tally.changed();
                        };
                    }),
                row("BGSInventoryItem::LoadGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* item = arg<const RE::BGSInventoryItem>(a_call, 0);
                        const auto* buffer = arg<const RE::BGSLoadGameBuffer>(a_call, 1);
                        const auto saved = readAt<std::uint32_t>(buffer->buffer, buffer->bufferPosition + SAVED_ID);
                        return [item, saved](const Call&, EffectTally& a_tally) {
                            const auto stacks = countStacks(*item);
                            a_tally.check(stacks == saved, [&] {
                                return std::format("{} stacks in the save, {} in the item", saved, stacks);
                            });
                            if (item->object && stacks > 0) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the state is given back once
                row("ExtraDataList::RestoreSavedHavokData",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* list = arg<const RE::ExtraDataList>(a_call, 0);
                        const auto has = [list] {
                            return list && list->HasType(RE::EXTRA_DATA_TYPE::kSavedHavokData);
                        };
                        return [has, had = has()](const Call& a_done, EffectTally& a_tally) {
                            a_tally.answered(answer(a_done), had, "for a list with, or without, a saved state");
                            a_tally.check(!has(), "the list still has the saved state");
                        };
                    }),
                row("BGSKeywordForm::Load",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* form = arg<const RE::BGSKeywordForm>(a_call, 0);
                        return [form, before = form->numKeywords](const Call&, EffectTally& a_tally) {
                            a_tally.check(form->numKeywords == 0 || form->keywords, "it counts keywords and has no list of them");
                            for (std::uint32_t i = 0; form->keywords && i < form->numKeywords; ++i) {
                                const auto* keyword = form->keywords[i];
                                a_tally.check(keyword && keyword->GetFormType() == RE::ENUM_FORM_ID::kKYWD, "one of the list is no keyword");
                            }
                            if (form->numKeywords > before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------- quests, objects, sounds

        /**
         * How often a script's stack waits for a stage, by the manager's own tables: its quests, each quest's stages, each stage's stacks.
         */
        std::uint32_t timesWaiting(const void* a_manager, const std::uint32_t a_quest, const std::uint32_t a_stage, const std::uint32_t a_stack)
        {
            using Table = RE::BSTHashMap<std::uint32_t, const std::byte*>;

            struct Suspended
            {
                std::uint32_t stack;
                const void* machine;
            };

            constexpr std::size_t LOCK_AT = 0x58;
            constexpr std::size_t QUESTS_AT = 0x60;
            constexpr std::size_t STAGES_AT = 0x8;
            constexpr std::size_t STACKS_AT = 0x8;
            std::uint32_t times = 0;
            const RE::BSAutoLock lock(at<RE::BSSpinLock>(a_manager, LOCK_AT));
            for (const auto& [quest, stages] : at<const Table>(a_manager, QUESTS_AT)) {
                if (quest != a_quest || !stages) {
                    continue;
                }
                for (const auto& [stage, scripts] : at<const Table>(stages, STAGES_AT)) {
                    if (stage != a_stage || !scripts) {
                        continue;
                    }
                    for (const auto& one : at<const RE::BSTArray<Suspended>>(scripts, STACKS_AT)) {
                        times += one.stack == a_stack ? 1 : 0;
                    }
                }
            }
            return times;
        }

        Rows engineRows()
        {
            return {
                // the scripts call it before they set the stage, and it doesn't ask whether the stage is done
                row("GameScript::QuestCallbackMgr::WaitForQuestStage",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* manager = arg<const void>(a_call, 0);
                        const auto quest = static_cast<std::uint32_t>(a_call.args[1]);
                        const auto stage = static_cast<std::uint32_t>(a_call.args[2]);
                        const auto stack = static_cast<std::uint32_t>(a_call.args[3]);
                        if (!RE::TESForm::GetFormByID<RE::TESQuest>(quest)) {
                            return {};
                        }
                        return [=, before = timesWaiting(manager, quest, stage, stack)](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(answer(a_done), "it says that the stack doesn't wait");
                            a_tally.became("how often the stack waits for the stage", before, timesWaiting(manager, quest, stage, stack), before + 1);
                        };
                    }),
                // its first argument is where the handle goes
                row("TESObjectREFR::CreateReference",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* handle = arg<const RE::ObjectRefHandle>(a_call, 0);
                        const auto type = static_cast<std::uint8_t>(a_call.args[1]);
                        return [handle, type](const Call&, EffectTally& a_tally) {
                            const auto made = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>();
                            const auto given = made ? std::to_underlying(made->GetFormType()) : 0;
                            a_tally.check(made && given == type && !made->parentCell, [&] {
                                return std::format("type {} was asked for and {} made", type, given);
                            });
                            a_tally.changed();
                        };
                    }),
                // no message is left when the list of free ones is empty
                row("BSAudioManager::AcquireMessage",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto place = *arg<const RE::NiPoint3>(a_call, 6);
                        return [place](const Call& a_done, EffectTally& a_tally) {
                            const auto* message = reinterpret_cast<const void*>(a_done.result);
                            if (!message) {
                                return;
                            }
                            a_tally.check(isNear(at<RE::NiPoint3>(message, 0x00), place) && at<std::uint64_t>(message, 0x10) == a_done.args[3] &&
                                              at<std::uint64_t>(message, 0x18) == a_done.args[4] && at<std::uint64_t>(message, 0x20) == a_done.args[5],
                                "the message doesn't have the place, the data, the pointer or the 3D it was given");
                            a_tally.check(at<std::uint32_t>(message, 0x38) == static_cast<std::uint32_t>(a_done.args[2]) &&
                                              ((at<std::uint32_t>(message, 0x3C) ^ static_cast<std::uint32_t>(a_done.args[1])) & 0x7FFFFFFF) == 0,
                                "the message has another sound or another kind");
                            a_tally.changed();
                        };
                    }),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { weaponRows, bodyRows, menuRows, graphRows, saveRows, engineRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R40", "engine-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls changed in weapons, bodies, menus, graphs and saves: run it after a fight, the inventory, a workbench and a save",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
