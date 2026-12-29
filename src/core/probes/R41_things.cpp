// What the engine's own calls change in references and what they carry, in bipeds and faces, in magic, VATS, the sky, and while the game's
// data and a save are loaded.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSInventoryInterface.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSLoadGameBuffer.h"
#include "RE/Bethesda/BGSSaveGameBuffer.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSModelDB.h"
#include "RE/Bethesda/Calendar.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/Interface3D.h"
#include "RE/Bethesda/MagicCaster.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/Utilities.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Bethesda/VATSMenuPrivate.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"

namespace re_bench::probe::r41
{
    namespace
    {
        // ------------------------------------------------------------------------------------------- references and their items

        /**
         * How many things a reference carries, all stacks together.
         */
        std::int64_t carried(const RE::TESObjectREFR& a_reference)
        {
            std::int64_t count = 0;
            if (const auto* list = a_reference.inventoryList) {
                for (const auto& item : list->data) {
                    for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                        count += stack->count;
                    }
                }
            }
            return count;
        }

        /**
         * True when giving a_objects to a reference may bring more than them: its container's own items when it has no inventory yet,
         * and the ammunition that a weapon picks for an NPC.
         */
        bool bringsMore(const RE::TESObjectREFR& a_reference, const RE::BSScrapArray<RE::CALCED_OBJECT>& a_objects)
        {
            return !a_reference.inventoryList || std::ranges::any_of(a_objects, [](const RE::CALCED_OBJECT& a_object) {
                return a_object.object && a_object.object->IsWeapon();
            });
        }

        bool hasGraph(const RE::TESObjectREFR& a_reference)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            return a_reference.GetAnimationGraphManagerImpl(manager) && manager;
        }

        std::uint32_t agentsOf(const RE::BGSInventoryInterface& a_interface, const std::uint32_t a_owner, const std::uint32_t a_index)
        {
            std::uint32_t count = 0;
            for (const auto& agent : a_interface.agentArray) {
                count += agent.itemOwner.native_handle() == a_owner && agent.listIndex == a_index ? 1 : 0;
            }
            return count;
        }

        Rows referenceRows()
        {
            return {
                row("TESObjectREFR::InitAnimation",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(hasGraph(*arg<RE::TESObjectREFR>(a_call, 0)));
                        },
                        [](const bool a_before, const bool a_after, const Call&) {
                            return a_after || !a_before;
                        },
                        "the reference has lost its animation by it")),
                // an outfit's items that are there already aren't given again
                row("TESObjectREFR::AddObjectsAsLeveledItem",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* reference = arg<RE::TESObjectREFR>(a_call, 0);
                        const auto& objects = *arg<RE::BSScrapArray<RE::CALCED_OBJECT>>(a_call, 1);
                        const bool isOutfit = arg<std::byte>(a_call, 3) != nullptr;
                        std::int64_t given = 0;
                        for (const auto& object : objects) {
                            given += object.object ? (isOutfit ? 1 : object.count) : 0;
                        }
                        return [reference, isOutfit, given, more = bringsMore(*reference, objects), before = carried(*reference)](const Call&, EffectTally& a_tally) {
                            const auto now = carried(*reference);
                            const auto least = isOutfit ? before : before + given;
                            a_tally.check(now >= least && (more || now <= before + given), [&] {
                                return std::format("{} things were given, it had {} and has {}", given, before, now);
                            });
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSInventoryInterface::HandleItemRemoval",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* all = arg<RE::BGSInventoryInterface>(a_call, 0);
                        const auto owner = arg<RE::ObjectRefHandle>(a_call, 1)->native_handle();
                        const auto removed = number<std::uint32_t>(a_call, 2);
                        const auto last = number<std::uint32_t>(a_call, 3);
                        const auto hadLast = agentsOf(*all, owner, last);
                        return [all, owner, removed, last, hadLast, had = agentsOf(*all, owner, removed)](const Call&, EffectTally& a_tally) {
                            const std::uint32_t wanted = removed == last ? 0 : (std::min)(hadLast, 1U);
                            a_tally.became("the agents of the place that is free", had, agentsOf(*all, owner, removed), wanted);
                            a_tally.check(removed == last || agentsOf(*all, owner, last) == 0, "one still names the last place, which is gone");
                        };
                    }),
                row(
                    "TESObjectREFR::DamageObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* reference = arg<RE::TESObjectREFR>(a_call, 0);
                        if (!reference->extraList) {
                            return {};
                        }
                        return [reference, damage = a_call.floats[0], before = reference->extraList->GetObjectHealth()](const Call&, EffectTally& a_tally) {
                            if (!reference->extraList) {
                                return;
                            }
                            // -1 is one that nothing has damaged yet
                            const float now = reference->extraList->GetObjectHealth();
                            a_tally.check(before < 0.0F || (now <= before && now >= (std::max)(0.0F, before - damage) - 0.01F), [&] {
                                return std::format("the health went from {} to {} by a damage of {}", before, now, damage);
                            });
                            if (now >= 0.0F && !isNear(now, before)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisFloatInts),
                // a count in front, then each extra: an empty list writes the count alone
                row("ExtraDataList::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* list = arg<RE::ExtraDataList>(a_call, 0);
                        const auto* buffer = arg<RE::BGSSaveFormBuffer>(a_call, 1);
                        return [list, buffer, before = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const auto wrote = buffer->bufferPosition - before;
                            // the two low bits of a variable-size value say how many bytes it has
                            const auto first = wrote > 0 ? readAt<std::uint8_t>(buffer->buffer, before) : 0;
                            const auto countSize = (first & 3U) == 0 ? 1U : (first & 3U) == 1 ? 2U : 4U;
                            const bool isEmpty = (first >> 2) == 0 && countSize == 1;
                            a_tally.check(wrote >= countSize && (isEmpty ? wrote == countSize : wrote > countSize), [&] {
                                return std::format("{} bytes, the first of them {:#x}", wrote, first);
                            });
                            if (!isEmpty) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ----------------------------------------------------------------------------------------------------- bipeds and faces

        template <std::size_t SLOTS>
        std::uint32_t filledSlots(const RE::BIPOBJECT (&a_slots)[SLOTS])
        {
            return static_cast<std::uint32_t>(std::ranges::count_if(a_slots, [](const RE::BIPOBJECT& a_one) {
                return a_one.parent.object != nullptr;
            }));
        }

        /**
         * In how many of a biped's slots a form is.
         */
        std::uint32_t slotsOf(const RE::BipedAnim& a_biped, const RE::TESBoundObject* a_form)
        {
            return static_cast<std::uint32_t>(std::ranges::count_if(a_biped.object, [a_form](const RE::BIPOBJECT& a_one) {
                return a_one.parent.object == a_form;
            }));
        }

        bool isBelow(const RE::NiAVObject* a_object, const RE::NiAVObject* a_root)
        {
            while (a_object && a_object != a_root) {
                a_object = a_object->parent;
            }
            return a_object != nullptr;
        }

        Rows bodyRows()
        {
            return {
                row("BipedAnim::AttachSkinnedObject", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = reinterpret_cast<const RE::NiNode*>(a_done.result);
                    const auto* parent = arg<RE::NiNode>(a_done, 2);
                    if (made && parent) {
                        a_tally.check(isBelow(made, parent), "what it answers doesn't hang below the parent it was given");
                    }
                })),
                row("TESNPC::InitWornObject",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* biped = arg<RE::BSTSmartPointer<RE::BipedAnim>>(a_call, 1)->get();
                        const auto* object = arg<RE::BGSObjectInstance>(a_call, 2)->object;
                        if (!object || !biped) {
                            return {};
                        }
                        using enum RE::ENUM_FORM_ID;
                        const bool isWearable = object->Is(kARMO) || object->Is(kWEAP) || object->Is(kLIGH) || object->Is(kAMMO);
                        const auto* form = static_cast<const RE::TESBoundObject*>(object);
                        return [biped, form, isWearable, before = slotsOf(*biped, form)](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(answer(a_done) == isWearable, [&] {
                                return std::format("answers {} for {:08X}", answer(a_done), form->formID);
                            });
                            if (isWearable && slotsOf(*biped, form) > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESNPC::InitParts",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* biped = arg<RE::BSTSmartPointer<RE::BipedAnim>>(a_call, 2)->get();
                        if (!biped) {
                            return {};
                        }
                        const bool isMade = filledSlots(biped->bufferedObjects) > 0;
                        return [biped, isMade, before = filledSlots(biped->object), force = flag(a_call, 3)](const Call&, EffectTally& a_tally) {
                            const auto now = filledSlots(biped->object);
                            a_tally.check(force || !isMade || now == before, "a biped whose parts were made got others unasked");
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row(
                    "BSFaceGenAnimationData::Update",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* face = arg<RE::BSFaceGenAnimationData>(a_call, 0);
                        std::array<float, std::extent_v<decltype(face->currentMorphs)>> before{};
                        std::ranges::copy(face->currentMorphs, before.begin());
                        return [face, before](const Call& a_done, EffectTally& a_tally) {
                            const bool isSame = std::memcmp(before.data(), face->currentMorphs, sizeof(before)) == 0;
                            // a yes with the same morphs can come from an update that was asked for: it isn't judged
                            if (!isSame || !answer(a_done)) {
                                a_tally.answered(answer(a_done), !isSame, "whether a morph differs from before");
                            }
                        };
                    },
                    re::WatchShape::ThisFloatInts),
                row("BSFaceGenUtils::BuildHeadNodeForNPC",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* before = arg<RE::NiPointer<RE::BSFaceGenNiNode>>(a_call, 1)->get();
                        return [before](const Call& a_done, EffectTally& a_tally) {
                            const auto* head = arg<RE::NiPointer<RE::BSFaceGenNiNode>>(a_done, 1)->get();
                            a_tally.check(!answer(a_done) || (head && className(head) == "BSFaceGenNiNode"), "it says that there is a head, and gives none");
                            if (answer(a_done) && head != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSFaceGenUtils::CreateHeadHelper",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(static_cast<const void*>(arg<RE::NiPointer<RE::BSFaceGenNiNode>>(a_call, 1)->get()));
                        },
                        [](const void*, const void* a_after, const Call&) {
                            // none is right for a head that was to come from a file that isn't there
                            return !a_after || className(static_cast<const RE::NiAVObject*>(a_after)) == "BSFaceGenNiNode";
                        },
                        "what it gives isn't a head")),
            };
        }

        // -------------------------------------------------------------------------------------------------------------- magic

        Rows magicRows()
        {
            return {
                row("MagicCaster::ReleaseCast",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* caster = arg<RE::MagicCaster>(a_call, 0);
                        const bool hasSpell = caster->currentSpell != nullptr;
                        return [caster, hasSpell, before = caster->state](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(hasSpell || !answer(a_done), "it released a spell that wasn't there");
                            if (answer(a_done) && caster->state != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("MagicItem::Preload",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* item = arg<RE::MagicItem>(a_call, 0);
                        return [item, before = item->preloadCount](const Call&, EffectTally& a_tally) {
                            const auto now = item->preloadCount;
                            a_tally.check(now == before || (now == before + 1 && item->preloadedItem), "it is counted as loaded, and nothing is loading");
                            if (now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------- VATS, menus and sky

        Rows menuRows()
        {
            using RE::VATSMenuPrivate::VatsMenuObj;
            return {
                row("VATS::SetMode",
                    Needs::Change,
                    becomes(
                        "the mode",
                        [](const Call& a_call) {
                            return arg<RE::VATS>(a_call, 0)->mode.underlying();
                        },
                        [](const Call& a_call) {
                            return number<std::uint32_t>(a_call, 1);
                        })),
                // state 1, the sights coming up, goes on to 2 at once when there is nothing to wait for
                row("VATSMenuPrivate::VatsMenuObj::SetMenuState",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* menu = arg<VatsMenuObj>(a_call, 0);
                        return [menu, before = static_cast<std::uint32_t>(menu->state), wanted = number<std::uint32_t>(a_call, 1)](const Call&, EffectTally& a_tally) {
                            const auto now = static_cast<std::uint32_t>(menu->state);
                            a_tally.became("the menu's state", before, now, wanted == 1 && now == 2 ? 2 : wanted);
                        };
                    }),
                row("VATSMenuPrivate::VatsMenuObj::SelectPart",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* menu = arg<VatsMenuObj>(a_call, 0);
                        const auto wanted = number<std::uint32_t>(a_call, 1);
                        if (wanted >= menu->parts.size()) {
                            return {};
                        }
                        return [menu, wanted, before = menu->selectedPart](const Call&, EffectTally& a_tally) {
                            // one whose target has no 3D any more stays
                            const auto now = menu->selectedPart;
                            a_tally.check(now == wanted || now == before, "another part is aimed at");
                            if (now == wanted && now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Interface3D::Renderer::UpdateLights",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* lights = arg<RE::BSTArray<RE::Interface3D::Renderer::LightParams>>(a_call, 1);
                        const auto* scene = arg<RE::NiNode>(a_call, 2);
                        const auto* needsSetup = arg<bool>(a_call, 3);
                        // where they shine is worked out from what they look at: only who is in the scene is judged
                        if (!*needsSetup) {
                            return {};
                        }
                        return [needsSetup, scene, lights](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the lights have to be set up", true, *needsSetup, false);
                            const bool areThere = std::ranges::all_of(*lights, [scene](const RE::Interface3D::Renderer::LightParams& a_one) {
                                return !a_one.light || a_one.light->parent == scene;
                            });
                            a_tally.check(areThere, "one of the lights isn't in the scene");
                        };
                    }),
                row(
                    "Sky::Update",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* sky = arg<RE::Sky>(a_call, 0);
                        const auto* calendar = RE::Calendar::GetSingleton();
                        if (!calendar) {
                            return {};
                        }
                        return [sky, calendar, before = sky->currentGameHour](const Call&, EffectTally& a_tally) {
                            const float now = sky->currentGameHour;
                            const float hour = calendar->GetHour();
                            a_tally.check(isNear(now, hour, 0.01F) || isNear(now, before, 1e-6F), [&] {
                                return std::format("the sky's hour is {}, the calendar's {}", now, hour);
                            });
                            if (!isNear(now, before, 1e-6F)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisFloats),
            };
        }

        // -------------------------------------------------------------------------------------------- the game's data and saves

        std::uint32_t loadedForms()
        {
            const auto [forms, lock] = RE::TESForm::GetAllForms();
            return forms ? static_cast<std::uint32_t>(forms->size()) : 0;
        }

        Rows loadRows()
        {
            return {
                // a record's type is four letters, digits or underscores; false only at the end of the file
                row("TESFile::ReadFormHeader",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* file = arg<RE::TESFile>(a_call, 0);
                        return [file, idBefore = file->currentform.formID, typeBefore = file->currentform.form](const Call& a_done, EffectTally& a_tally) {
                            const auto type = file->currentform.form;
                            bool isType = true;
                            for (std::uint32_t i = 0; i < 4; ++i) {
                                const auto letter = static_cast<unsigned char>(type >> (8 * i));
                                isType &= std::isupper(letter) != 0 || std::isdigit(letter) != 0 || letter == '_';
                            }
                            a_tally.check(!answer(a_done) || (isType && file->fileoffset <= file->filesize), [&] {
                                return std::format("a record of type {:#010x} at {:#x} of {:#x}", type, file->fileoffset, file->filesize);
                            });
                            if (answer(a_done) && (file->currentform.formID != idBefore || type != typeBefore)) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESDataHandler::ConstructObjectList",
                    Needs::Change,
                    [](const Call&) -> Judge {
                        return [before = loadedForms()](const Call& a_done, EffectTally& a_tally) {
                            const auto now = loadedForms();
                            a_tally.check(now >= before || !answer(a_done), "there are fewer forms than before the file");
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESDataHandler::FindAndInsertFiles",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto count = [handler = arg<RE::TESDataHandler>(a_call, 0)] {
                            std::uint32_t files = 0;
                            for (const auto* file : handler->files) {
                                files += file ? 1 : 0;
                            }
                            return files;
                        };
                        return [count, before = count()](const Call&, EffectTally& a_tally) {
                            const auto now = count();
                            a_tally.check(now >= before, "the list of files has lost some");
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the player's own base form, which every load order has
                row("TESDataHandler::InitAllForms",
                    Needs::Change,
                    [](const Call&) -> Judge {
                        constexpr std::uint32_t PLAYER_BASE = 0x7;
                        constexpr std::uint32_t INITIALIZED = 8;
                        const auto* form = RE::TESForm::GetFormByID(PLAYER_BASE);
                        if (!form || (form->formFlags & INITIALIZED) != 0) {
                            return {};
                        }
                        return [form](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the player's base form is set up", false, (form->formFlags & INITIALIZED) != 0, true);
                        };
                    }),
                row("Main::InitTES",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* root = arg<RE::NiNode>(a_call, 1);
                        return [root, before = RE::TES::GetSingleton() != nullptr](const Call&, EffectTally& a_tally) {
                            const auto* tes = RE::TES::GetSingleton();
                            a_tally.became("whether there is a TES", before, tes != nullptr, true);
                            a_tally.check(tes && tes->objRoot && root && isBelow(tes->objRoot, root), "its objects don't hang below the node it was given");
                        };
                    }),
                row("BGSAnimationSubGraphDataSingleton::RetrieveSubGraphData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* behavior = arg<RE::BSFixedString>(a_call, 3);
                        return [behavior, before = *behavior](const Call& a_done, EffectTally& a_tally) {
                            const bool isSame = *behavior == before;
                            a_tally.check(answer(a_done) || isSame, "it gives a behavior file, and the answer is no");
                            if (!isSame) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BGSSaveLoadInitialData::SaveInitialData",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        const auto* buffer = arg<RE::BGSSaveFormBuffer>(a_call, 0);
                        return [buffer, before = buffer->bufferPosition](const Call& a_done, EffectTally& a_tally) {
                            // each kind writes a block of its own size; a reference without one may still write what Havok needs
                            constexpr std::uint32_t KINDS = 6;
                            constexpr std::uint32_t SMALLEST = 4;
                            const auto kind = static_cast<std::uint32_t>(a_done.result);
                            const auto wrote = buffer->bufferPosition - before;
                            if (kind != 0) {
                                a_tally.check(kind <= KINDS && wrote >= SMALLEST, [&] {
                                    return std::format("{} bytes for kind {}", wrote, kind);
                                });
                            }
                        };
                    }),
                row("BGSSaveLoadGame::DeleteForm",
                    Needs::Check,
                    [](const Call& a_call) -> Judge {
                        const auto* form = arg<RE::TESForm>(a_call, 1);
                        const auto* reference = form ? form->As<RE::TESObjectREFR>() : nullptr;
                        if (!reference) {
                            return {};
                        }
                        // it goes to a queue of deletions, so it can be read after the call
                        const auto isIn = [reference, cell = reference->parentCell] {
                            return cell && std::ranges::any_of(cell->references, [reference](const auto& a_one) {
                                return a_one.get() == reference;
                            });
                        };
                        if (!isIn()) {
                            return {};
                        }
                        return [isIn](const Call&, EffectTally& a_tally) {
                            a_tally.check(!isIn(), "the reference is still in its cell");
                        };
                    }),
                row("ExtraDataList::LoadGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* buffer = arg<RE::BGSLoadFormBuffer>(a_call, 1);
                        return [buffer, before = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            a_tally.check(buffer->bufferPosition > before, "it read nothing, not even the count");
                            if (buffer->bufferPosition > before + 1) {
                                a_tally.changed();
                            }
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
                for (auto part : { referenceRows, bodyRows, magicRows, menuRows, loadRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "thing-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description =
                    "what the engine's own calls changed in references, bipeds, faces, magic, VATS and while data loads: run it after a town, a chem, VATS, a save and a load",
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
