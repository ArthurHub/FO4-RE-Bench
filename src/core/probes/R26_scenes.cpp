// Round 26 (R26), scenes: the character editor open on the player, and workshop mode at the workshop around him, each
// changed through the round's bindings, read back, and put back.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/Console.h"
#include "RE/Bethesda/Workshop.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"
#include "core/re/MenuScene.h"

namespace re_bench::probe::r26_scenes
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;

        // ------------------------------------------------------------------------------------------------- the editor

        /**
         * SetHeadPart and ChangeHeadPart by the hair the edited NPC then has, for the first two hairs of the editor's list.
         */
        void checkHair(Checks& a_checks, RE::LooksMenu& a_menu, RE::BGSChargenUtils& a_editor)
        {
            constexpr auto HAIR = RE::BGSHeadPart::HeadPartType::kHair;
            auto& hairs = a_editor.headParts[std::to_underlying(HAIR)];
            auto* npc = a_editor.targetNPC;
            auto* own = npc->GetHeadPart(HAIR);
            std::vector<std::uint32_t> others;
            std::optional<std::uint32_t> ownIndex;
            for (std::uint32_t i = 0; i < hairs.size(); ++i) {
                if (hairs[i] == own) {
                    ownIndex = i;
                } else if (hairs[i] && others.size() < 2) {
                    others.push_back(i);
                }
            }
            if (others.size() < 2) {
                a_checks.that(false, "BGSChargenUtils::SetHeadPart", "the editor lists fewer than two other hairs");
                return;
            }
            a_editor.needsFullUpdate = false;
            a_editor.SetHeadPart(HAIR, others[0]);
            const bool set = npc->GetHeadPart(HAIR) == hairs[others[0]];
            const bool update = a_editor.needsFullUpdate;
            const bool same = a_menu.ChangeHeadPart(HAIR, others[0]);
            const bool changed = a_menu.ChangeHeadPart(HAIR, others[1]);
            const bool applied = npc->GetHeadPart(HAIR) == hairs[others[1]];
            a_editor.SetHeadPart(HAIR, ownIndex.value_or(static_cast<std::uint32_t>(hairs.size())));
            a_checks.that(set, "BGSChargenUtils::SetHeadPart", std::format("hair {} of {} on him {}, a full update asked {}", others[0], hairs.size(), set, update));
            a_checks.that(!same && changed && applied, "LooksMenu::ChangeHeadPart", std::format("{} for the one he has, {} for another, on him {}", same, changed, applied));
        }

        /**
         * SetFacialMorphPresetValue and ChangePresetIntensity by the edited NPC's slider value of the preset, in a region that has
         * at least two presets.
         */
        void checkPreset(Checks& a_checks, RE::LooksMenu& a_menu, RE::BGSChargenUtils& a_editor)
        {
            auto* npc = a_editor.targetNPC;
            const auto valueOf = [&](const std::uint32_t a_id) {
                const auto* values = npc->morphSliderValues;
                if (!values) {
                    return 0.0F;
                }
                const auto found = values->find(a_id);
                return found != values->end() ? found->second : 0.0F;
            };
            for (const auto& [region, group] : a_editor.regionIDToMorphGroupMap) {
                const auto found = a_editor.morphPresets.find(group);
                if (found == a_editor.morphPresets.end() || !found->second || found->second->size() < 3) {
                    continue;
                }
                auto& presets = *found->second;
                std::vector<float> before;
                for (const auto& preset : presets) {
                    before.push_back(valueOf(preset.id));
                }
                a_editor.needsMorphUpdate = false;
                a_editor.SetFacialMorphPresetValue(region, 1, 0.5F);
                const float set = valueOf(presets[1].id);
                const bool update = a_editor.needsMorphUpdate;
                a_menu.ChangePresetIntensity(region, 0.75F);
                const float changed = valueOf(presets[1].id);
                for (std::uint32_t i = 0; i < presets.size(); ++i) {
                    if (!common::fEqual(valueOf(presets[i].id), before[i])) {
                        npc->SetMorphSliderValue(presets[i].id, before[i]);
                    }
                }
                a_checks.that(isNear(set, 0.5F, 0.001F) && update,
                    "BGSChargenUtils::SetFacialMorphPresetValue",
                    std::format("region {:X}, preset {:X}: {} set to {}, a morph update asked {}", region, presets[1].id, before[1], set, update));
                a_checks.that(isNear(changed, 0.75F, 0.001F), "LooksMenu::ChangePresetIntensity", std::format("then {}", changed));
                return;
            }
            a_checks.that(false, "BGSChargenUtils::SetFacialMorphPresetValue", "no region has three presets");
        }

        /**
         * An actor as far as MoveAroundBody looks at one: the form type, and a holder of an animation graph that answers any float
         * variable with `value` and has no graph.
         */
        class OwnActor
        {
        public:
            inline static float value = 0.0F;

            OwnActor()
            {
                _slots.fill(reinterpret_cast<void*>(&none));
                _slots[0x13] = reinterpret_cast<void*>(&getFloat);
                const auto type = static_cast<std::uint8_t>(RE::ENUM_FORM_ID::kACHR);
                const void* const table = _slots.data();
                std::memcpy(_memory.data() + 0x1A, &type, sizeof(type));
                std::memcpy(_memory.data() + 0x48, &table, sizeof(table));
            }

            [[nodiscard]] RE::Actor* get()
            {
                return reinterpret_cast<RE::Actor*>(_memory.data());
            }

        private:
            static bool none()
            {
                return false;
            }

            static bool getFloat(const void*, const RE::BSFixedString&, float& a_out)
            {
                a_out = value;
                return true;
            }

            std::array<void*, 0x20> _slots{};
            alignas(16) std::array<std::byte, 0x100> _memory{};
        };

        /**
         * MoveAroundBody by the graph variable it sets on the edited actor, which is an actor of the probe's own for the calls: a
         * graph has the variable only in the game's own mirror scene. The step is added and the sum kept from 0 to 1.
         */
        void checkCamera(Checks& a_checks, RE::LooksMenu& a_menu)
        {
            // The actor being edited, which MoveAroundBody reads first.
            static const REL::Relocation<RE::Actor**> edited{ REL::RelocationID(56248, 2696599, 56248, 4803940) };
            static const REL::Relocation<std::uintptr_t> setter{ REL::RelocationID(27400, 2214545) };
            auto& watch = re::installWatch({ .binding = "IAnimationGraphManagerHolder::SetGraphVariableFloat (R26)",
                .function = setter.address(),
                .prologues = { "F30F11542418", "F30F11542418", "F30F11542418", "F30F11542418" },
                .shape = re::WatchShape::ThisIntFloat });
            if (!watch.written()) {
                a_checks.that(false, "LooksMenu::MoveAroundBody", watch.failure());
                return;
            }
            const auto own = std::make_unique<OwnActor>();
            auto* actor = *edited;
            std::string name;
            const auto moved = [&](const float a_from, const float a_by) {
                OwnActor::value = a_from;
                watch.clear();
                *edited = own->get();
                a_menu.MoveAroundBody(a_by);
                *edited = actor;
                for (const auto& call : watch.recent()) {
                    if (call.thread == GetCurrentThreadId()) {
                        name = reinterpret_cast<const RE::BSFixedString*>(call.args[1])->c_str();
                        return call.floats[0];
                    }
                }
                return -1.0F;
            };
            const std::array got{ moved(0.25F, 0.5F), moved(0.75F, 0.5F), moved(0.25F, -0.5F) };
            a_checks.that(name == "fBodyCameraRotation" && isNear(got[0], 0.75F, 0.001F) && isNear(got[1], 1.0F, 0.001F) && isNear(got[2], 0.0F, 0.001F),
                "LooksMenu::MoveAroundBody",
                std::format("sets '{}': 0.25 and 0.5 make {}, 0.75 and 0.5 {}, 0.25 and -0.5 {}", name, got[0], got[1], got[2]));
        }

        /**
         * MoveHead by where the reference stands that the face looks at; flat only, VR has no such function.
         */
        void checkHead(Checks& a_checks, RE::LooksMenu& a_menu)
        {
#ifndef ENABLE_FALLOUT_VR
            const auto target = a_menu.lookTarget;
            if (!target) {
                a_checks.note("LooksMenu::MoveHead", "not judged: the face looks at nothing yet");
                return;
            }
            const auto place = [&] {
                return target->data.location;
            };
            const auto apart = [](const RE::NiPoint3& a_one, const RE::NiPoint3& a_other) {
                const auto by = a_one - a_other;
                return std::sqrt(by.x * by.x + by.y * by.y + by.z * by.z);
            };
            a_menu.MoveHead(0.0F, 0.0F);
            const auto before = place();
            a_menu.MoveHead(10.0F, 0.0F);
            const auto turned = place();
            a_menu.MoveHead(-10.0F, 0.0F);
            const auto back = place();
            a_checks.that(apart(before, turned) > 0.1F && apart(before, back) < 0.1F,
                "LooksMenu::MoveHead",
                std::format("the place looked at moved by {} and came back within {}", apart(before, turned), apart(before, back)));
#else
            (void)a_menu;
            a_checks.note("LooksMenu::MoveHead", "VR has none");
#endif
        }

        /**
         * The handles of the editor's four texture arrays: each null or an entry of a texture, whose resource ID has the file's
         * extension.
         */
        void checkTextureArrays(Checks& a_checks, const RE::BGSChargenUtils& a_current)
        {
            const void* handles[4]{};
            std::memcpy(handles, a_current.characterCustomizationTextureArraysHandles, sizeof(handles));
            std::string names;
            std::uint32_t entries = 0;
            bool isRight = true;
            for (const void* handle : handles) {
                if (!handle) {
                    names += "none; ";
                    continue;
                }
                const auto* entry = static_cast<const RE::BSResource::Entry<const void*, void>*>(handle);
                const std::string_view extension{ reinterpret_cast<const char*>(&entry->name.ext), 3 };
                const auto loaded = className(entry->data);
                names += std::format("{} {}; ", extension, loaded);
                isRight = isRight && extension == "dds" && (!entry->data || loaded.contains("Texture"));
                ++entries;
            }
            a_checks.that(isRight && entries > 0, "BGSChargenUtils::characterCustomizationTextureArraysHandles", names);
        }

        Step editor(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu("LooksMenu");
            auto* looks = static_cast<RE::LooksMenu*>(menu.get());
            auto* current = RE::BGSChargenUtils::GetCurrent();
            if (!looks || !current || !current->targetNPC) {
                return Step::fail("the menu or its editor isn't there");
            }
            Checks checks;
            auto* npc = current->targetNPC;

            const auto weights = npc->morphWeight;
            current->needsBodyUpdate = false;
            current->SetWeight({ 0.2F, 0.3F, 0.5F });
            const auto now = npc->morphWeight;
            const bool body = current->needsBodyUpdate;
            current->SetWeight(weights);
            checks.that(isNear(now.x, 0.2F, 0.001F) && isNear(now.y, 0.3F, 0.001F) && isNear(now.z, 0.5F, 0.001F) && body,
                "BGSChargenUtils::SetWeight",
                std::format("{} {} {}, a body update asked {}", now.x, now.y, now.z, body));

            checkHair(checks, *looks, *current);

            if (const auto* skins = current->complexions; skins && skins->size() > 1) {
                const auto detailsOf = [&]() -> RE::BGSTextureSet* {
                    return npc->headRelatedData ? npc->headRelatedData->faceDetails : nullptr;
                };
                auto* own = detailsOf();
                const std::uint32_t pick = (*skins)[1] == own ? 0 : 1;
                current->needsFaceUpdate = false;
                current->SetComplexion(pick);
                auto* set = detailsOf();
                const bool face = current->needsFaceUpdate;
                npc->SetFaceDetails(own);
                checks.that(set == (*skins)[pick] && face,
                    "BGSChargenUtils::SetComplexion",
                    std::format("{} of {} set {}, a face update asked {}", pick, skins->size(), set == (*skins)[pick], face));
            } else {
                checks.note("BGSChargenUtils::SetComplexion", "not judged: fewer than two complexions");
            }

            checkTextureArrays(checks, *current);
            // what the menu's next update changes: an index, or -1 for nothing
            const auto isQueued = [](const std::uint32_t a_index) {
                return a_index == 0xFFFFFFFF || a_index < 0x1000;
            };
            std::string queued;
            bool isIndex = true;
            for (std::size_t i = 0; i < 2; ++i) {
                const std::array indexes{ looks->queuedPresetIntensityChange[i].region,
                    looks->queuedEyeColorChange[i],
                    looks->queuedHairColorChange[i],
                    looks->queuedSkinColorChange[i] };
                for (const auto index : indexes) {
                    // a region is a bone region's ID, any number
                    isIndex = isIndex && (index == indexes[0] || isQueued(index));
                    queued += std::format("{} ", static_cast<std::int32_t>(index));
                }
            }
            checks.that(isIndex, "LooksMenu::queuedEyeColorChange", queued);
            checkPreset(checks, *looks, *current);
            checkCamera(checks, *looks);
            checkHead(checks, *looks);
            checks.report(ctx);
            return checks.result();
        }

        REBENCH_PROBE("R26", "scene-looks", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = re::MENU_SCENE_FRAMES + 10,
                .description = "the character editor on the player (slm player): weight, hair, skin and a face preset set and read on the NPC and put back, the camera round "
                               "the body, and on flat the head turned",
            },
            [](Context& ctx) -> Step {
                return re::runMenuScene(ctx,
                    { .menu = "LooksMenu",
                        .open = [](Context&) -> std::optional<std::string> {
                            RE::Console::ExecuteCommand("slm player");
                            return std::nullopt;
                        },
                        .check = editor });
            });

        // ------------------------------------------------------------------------------------------------- the workshop

        struct WorkshopRun
        {
            RE::ObjectRefHandle workshop;
            RE::ObjectRefHandle item;
            RE::ObjectRefHandle wire;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t boxAt = 0;
            Checks checks;
        };

        constexpr std::uint32_t TOOLBOX = 0x1930B;
        constexpr std::uint32_t BOBBY_PIN = 0xA;

        RE::ObjectRefHandle placeAhead(Context& ctx, RE::TESBoundObject& a_base, const float a_ahead)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::NiPoint3 position = player.data.location;
            position.x += std::sin(player.data.angle.z) * a_ahead;
            position.y += std::cos(player.data.angle.z) * a_ahead;
            const auto handle = f4cf::game::placeInWorld(a_base, position, 0.0F);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        bool answerBox()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return false;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            }
            return true;
        }

        /**
         * Each rating asked for the item with one workshop value after the other set above 0: it is -1 for exactly one of them,
         * its own missing amount (for the beds the population, until there are as many beds), and 0 for the rest.
         */
        void checkRatings(Checks& a_checks, RE::TESObjectREFR& a_item)
        {
            using Rating = std::int32_t (*)(RE::TESObjectREFR&);
            const std::array<std::pair<const char*, Rating>, 4> ratings{ { { "GetFoodRating",
                                                                               [](RE::TESObjectREFR& a_ref) {
                                                                                   return RE::Workshop::GetFoodRating(a_ref);
                                                                               } },
                { "GetWaterRating",
                    [](RE::TESObjectREFR& a_ref) {
                        return RE::Workshop::GetWaterRating(a_ref);
                    } },
                { "GetSafetyRating",
                    [](RE::TESObjectREFR& a_ref) {
                        return RE::Workshop::GetSafetyRating(a_ref);
                    } },
                { "GetBedsRating", [](RE::TESObjectREFR& a_ref) {
                     return RE::Workshop::GetBedsRating(a_ref);
                 } } } };
            std::array<std::string, 4> flips;
            std::array<int, 4> count{};
            std::array<bool, 4> plain{};
            for (std::size_t i = 0; i < ratings.size(); ++i) {
                plain[i] = ratings[i].second(a_item) == 0;
            }
            for (auto* value : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::ActorValueInfo>()) {
                if (!value || !std::string_view(value->GetFormEditorID()).starts_with("Workshop")) {
                    continue;
                }
                const float before = a_item.GetBaseActorValue(*value);
                a_item.SetBaseActorValue(*value, 5.0F);
                for (std::size_t i = 0; i < ratings.size(); ++i) {
                    if (ratings[i].second(a_item) == -1) {
                        ++count[i];
                        flips[i] += std::string(value->GetFormEditorID()) + " ";
                    }
                }
                a_item.SetBaseActorValue(*value, before);
            }
            const auto valueOf = [](const std::string_view a_name) -> RE::ActorValueInfo* {
                for (auto* value : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::ActorValueInfo>()) {
                    if (value && value->GetFormEditorID() == a_name) {
                        return value;
                    }
                }
                return nullptr;
            };
            auto* people = valueOf("WorkshopRatingPopulation");
            // the value the engine's ActorValue::resourceBed points at; its editor ID isn't kept on VR
            auto* bedForm = RE::TESForm::GetFormByID(0x334);
            auto* beds = bedForm ? bedForm->As<RE::ActorValueInfo>() : nullptr;
            if (people && beds) {
                a_item.SetBaseActorValue(*people, 5.0F);
                a_item.SetBaseActorValue(*beds, 5.0F);
                const auto enough = RE::Workshop::GetBedsRating(a_item);
                a_item.SetBaseActorValue(*beds, 4.0F);
                const auto fewer = RE::Workshop::GetBedsRating(a_item);
                a_item.SetBaseActorValue(*people, 0.0F);
                a_item.SetBaseActorValue(*beds, 0.0F);
                a_checks.that(enough == 0 && fewer == -1, "Workshop::GetBedsRating (5 settlers)", std::format("{} with 5 beds, {} with 4", enough, fewer));
            } else {
                a_checks.that(false, "Workshop::GetBedsRating (5 settlers)", std::format("no value of the {}", people ? "beds" : "population"));
            }
            const std::array<std::string_view, 4> words{ "Food", "Water", "Safety", "Population" };
            for (std::size_t i = 0; i < ratings.size(); ++i) {
                a_checks.that(plain[i] && count[i] == 1 && flips[i].contains(words[i]),
                    std::format("Workshop::{}", ratings[i].first),
                    std::format("{} without any, -1 with {}", plain[i] ? "0" : "not 0", flips[i].empty() ? "none" : flips[i]));
            }
        }

        /**
         * The budget: what Initialize reads from the workshop is what AddObject writes back with the item's 3D counted in, and
         * RemoveObject with it out again.
         */
        void checkBudget(Checks& a_checks, RE::TESObjectREFR& a_workshop, RE::TESObjectREFR& a_item)
        {
            auto* values = RE::ActorValue::GetSingleton();
            auto& triangles = *values->workshopCurrentTriangles;
            auto& draws = *values->workshopCurrentDraws;
            const auto read = [&] {
                return std::pair{ a_workshop.GetActorValue(triangles), a_workshop.GetActorValue(draws) };
            };
            const auto before = read();
            const auto handle = *RE::Workshop::CurrentWorkshop;
            *RE::Workshop::CurrentWorkshop = a_workshop.GetHandle();
            a_workshop.SetBaseActorValue(triangles, 1000.0F);
            a_workshop.SetBaseActorValue(draws, 100.0F);
            RE::Workshop::Budget::Initialize(a_workshop);
            RE::Workshop::Budget::AddObject(a_item);
            const auto added = read();
            RE::Workshop::Budget::RemoveObject(a_item);
            const auto removed = read();
            a_workshop.SetBaseActorValue(triangles, before.first);
            a_workshop.SetBaseActorValue(draws, before.second);
            RE::Workshop::Budget::Initialize(a_workshop);
            *RE::Workshop::CurrentWorkshop = handle;
            a_checks.that(added.first > 1000.0F && added.second > 100.0F,
                "Budget::Initialize and AddObject",
                std::format("1000 and 100 become {} and {}", added.first, added.second));
            a_checks.that(isNear(removed.first, 1000.0F, 0.5F) && isNear(removed.second, 100.0F, 0.5F),
                "Budget::RemoveObject",
                std::format("{} and {}", removed.first, removed.second));
        }

        /**
         * What needs the open menu's workshop: the shared container, the input layer, what can be repaired, the wire in hand.
         */
        void checkOpen(Checks& a_checks, WorkshopRun& a_run, RE::TESObjectREFR& a_workshop, RE::TESObjectREFR& a_item)
        {
            // The hidden container of the open workshop (og 957664 reads it first).
            static const REL::Relocation<RE::ObjectRefHandle*> shared{ REL::VariantID(1083072, 2689964, 0x5941D2C, 4797256) };
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            const auto container = *shared ? shared->get() : RE::NiPointer<RE::TESObjectREFR>();
            if (container) {
                const auto before = container->GetInventoryObjectCount(pin);
                const auto own = a_workshop.GetInventoryObjectCount(pin);
                f4cf::game::addToInventory(a_workshop, *pin, 7);
                RE::Workshop::RefillSharedWorkshopContainer();
                const auto after = container->GetInventoryObjectCount(pin);
                RE::TESObjectREFR::RemoveItemData data{ pin, 7 };
                a_workshop.RemoveItem(data);
                const auto put = a_workshop.GetInventoryObjectCount(pin);
                RE::Workshop::RefillSharedWorkshopContainer();
                const auto back = container->GetInventoryObjectCount(pin);
                a_checks.that(after == before + 7 && put == own && back == before,
                    "Workshop::RefillSharedWorkshopContainer",
                    std::format("{:08X} has {} pins, {} with 7 more in the workshop, {} without", container->GetFormID(), before, after, back));
            } else {
                a_checks.that(false, "Workshop::RefillSharedWorkshopContainer", "there is no shared container");
            }

            auto* input = RE::BSInputEnableManager::GetSingleton();
            const auto enabled = [&](const std::uint32_t a_flag) {
                return input->UserEventEnabled(static_cast<RE::UEFlag>(a_flag));
            };
            const std::array before{ enabled(1), enabled(2) };
            RE::Workshop::SetWorkshopAdjustInputMode(true);
            const std::array adjusting{ enabled(1), enabled(2) };
            RE::Workshop::SetWorkshopAdjustInputMode(false);
            const std::array after{ enabled(1), enabled(2) };
            a_checks.that(before[0] && !adjusting[0] && !adjusting[1] && after == before,
                "Workshop::SetWorkshopAdjustInputMode",
                std::format("{} {}, {} {} while adjusting, {} {} after", before[0], before[1], adjusting[0], adjusting[1], after[0], after[1]));

            a_checks.that(RE::Workshop::ItemCanBeRepaired(&a_item) && !RE::Workshop::ItemCanBeRepaired(RE::PlayerCharacter::GetSingleton()) &&
                              !RE::Workshop::ItemCanBeRepaired(nullptr),
                "Workshop::ItemCanBeRepaired",
                "an object yes, the player and nothing no");

            const auto held = *RE::Workshop::PlacementItem;
            *RE::Workshop::PlacementItem = a_run.item;
            const bool box = RE::Workshop::IsPlacementItemWire();
            *RE::Workshop::PlacementItem = a_run.wire;
            const bool wire = RE::Workshop::IsPlacementItemWire();
            *RE::Workshop::PlacementItem = RE::ObjectRefHandle{};
            const bool none = RE::Workshop::IsPlacementItemWire();
            *RE::Workshop::PlacementItem = held;
            a_checks.that(!box && wire && !none, "Workshop::IsPlacementItemWire", std::format("a toolbox {}, a wire {}, nothing {}", box, wire, none));
        }

        Step workshop(Context& ctx)
        {
            auto& run = ctx.state<WorkshopRun>();
            const auto& ui = *RE::UI::GetSingleton();
            const bool open = ui.GetMenuOpen<RE::WorkshopMenu>();
            const auto waited = ctx.step() - run.since;
            const RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            const auto finish = [&](std::optional<Step> a_outcome = std::nullopt) {
                run.checks.report(ctx);
                removeSettler(ctx, run.item);
                removeSettler(ctx, run.wire);
                return a_outcome ? *a_outcome : run.checks.result();
            };
            const auto next = [&] {
                ++run.phase;
                run.since = ctx.step();
                return Step::next();
            };
            if (run.phase > 0 && answerBox()) {
                run.boxAt = ctx.step();
            }
            switch (run.phase) {
            case 0: {
                RE::Workshop::StartWorkshopStatus status{};
                auto* found = RE::Workshop::FindNearbyWorkshop(status);
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESObjectCONT>(TOOLBOX);
                auto* spline = RE::Workshop::WorkshopSplineObject->form;
                if (!found || open || !toolbox || !spline) {
                    return Step::fail("no workshop around the player (coc SanctuaryExt), it is open already, or a base is missing");
                }
                run.workshop = found->GetHandle();
                run.item = placeAhead(ctx, *toolbox, 250.0F);
                run.wire = placeAhead(ctx, *static_cast<RE::TESBoundObject*>(spline), 250.0F);
                return next();
            }
            case 1: {
                const auto item = run.item ? run.item.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!item || !item->Get3D() || waited < 20) {
                    return waited < 400 ? Step::next() : finish(Step::fail("the toolbox's 3D never loaded"));
                }
                RE::Workshop::ToggleWorkshopMode(context, run.workshop.get().get());
                return next();
            }
            case 2: {
                if (!open || waited < 60) {
                    return waited < 500 ? Step::next() : finish(Step::fail("ToggleWorkshopMode opened no WorkshopMenu"));
                }
                const auto reference = run.workshop.get();
                const auto item = run.item.get();
                if (!reference || !item) {
                    return finish(Step::fail("the workshop or the toolbox is gone"));
                }
                checkRatings(run.checks, *item);
                checkBudget(run.checks, *reference, *item);
                checkOpen(run.checks, run, *reference, *item);

                auto* extra = reference->extraList->GetByType<RE::Workshop::ExtraData>();
                const auto rating = extra ? extra->powerRating : 0;
                if (extra) {
                    extra->powerRating = 42;
                }
                const auto read = RE::Workshop::GetPowerRating(*reference);
                if (extra) {
                    extra->powerRating = rating;
                }
                const auto without = RE::Workshop::GetPowerRating(*item);
                run.checks.that(extra && read == 42 && without == 0, "Workshop::GetPowerRating", std::format("{} for 42, {} for a toolbox", read, without));

                RE::Workshop::ToggleWorkshopMode(context, nullptr);
                return next();
            }
            default:
                if (open && waited < 400) {
                    return Step::next();
                }
                if (open) {
                    RE::Workshop::RequestExitWorkshop(false);
                    run.checks.that(false, "Workshop::ToggleWorkshopMode", "the open menu didn't close");
                    return finish();
                }
                // no message box of the workshop's may outlive the probe
                if (waited < 60 || ctx.step() - run.boxAt < 60) {
                    return Step::next();
                }
                run.checks.that(true, "Workshop::ToggleWorkshopMode", "opened the workshop and closed it");
                return finish();
            }
        }

        REBENCH_PROBE("R26", "scene-workshop", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 1600,
                .description = "toggles workshop mode at the workshop around the player and off again: ratings, build budget, shared container, input while adjusting, "
                               "repairable items and the wire in hand, on a toolbox and a wire of its own",
            },
            [](Context& ctx) -> Step {
                return workshop(ctx);
            });

        /**
         * ScrapAll of the workshop around the player: what it counted is gone. It can't be taken back, so it runs only by name.
         */
        REBENCH_PROBE("R26", "scene-scrap-all", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .byName = true,
                .description = "scraps all of the workshop around the player (never save after it): the counts say so",
            },
            [](Context& ctx) -> Step {
                auto& around = ctx.state<std::vector<RE::ObjectRefHandle>>();
                const auto gone = [&around] {
                    return static_cast<std::uint32_t>(std::ranges::count_if(around, [](const RE::ObjectRefHandle a_handle) {
                        const auto ref = a_handle.get();
                        return !ref || ref->IsDeleted() || ref->IsDisabled();
                    }));
                };
                if (ctx.step() == 0) {
                    RE::TES::GetSingleton()->ForEachReferenceInRange(RE::PlayerCharacter::GetSingleton(), 4000.0F, [&around](RE::TESObjectREFR* a_ref) {
                        if (a_ref && !a_ref->IsDeleted() && !a_ref->IsDisabled()) {
                            around.push_back(a_ref->GetHandle());
                        }
                        return RE::BSContainer::ForEachResult::kContinue;
                    });
                    std::uint32_t scrapped = 0xFFFFFFFF;
                    std::uint32_t stored = 0xFFFFFFFF;
                    RE::Workshop::ScrapAll(scrapped, stored);
                    std::uint32_t second = 0xFFFFFFFF;
                    std::uint32_t rest = 0xFFFFFFFF;
                    RE::Workshop::ScrapAll(second, rest);
                    ctx.note("counted", std::format("{} scrapped and {} stored, then {} and {}", scrapped, stored, second, rest));
                    return scrapped > 0 && scrapped + stored < 100000 && second < scrapped && rest <= stored ? Step::next()
                                                                                                             : Step::fail("the counts don't read as what was scrapped and stored");
                }
                if (ctx.step() < 60) {
                    return Step::next();
                }
                const auto lost = gone();
                ctx.note("gone", std::format("{} of the {} references near the player", lost, around.size()));
                return lost > 0 ? Step::pass() : Step::fail("nothing near the player is gone");
            });
    }
}
