// What the engine keeps for a reference and an NPC, and what it puts on a face: on stand-ins, and on two things of the bench's own.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BGSCharacterTint.h"
#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSFaceGenManager.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/RadioManager.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiTexture.h"

#include "core/game/Placing.h"
#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        // ---- the node a reference is attached by

        /**
         * A reference that has a 3D and a list of extras, and nothing else.
         */
        class FakeReference : public Fake<0x200, 0x100>
        {
        public:
            FakeReference(RE::NiAVObject* a_root, RE::ExtraDataList* a_extras)
            {
                answer(0x460 / 8, &rootOf);
                member<RE::NiAVObject*>(ROOT) = a_root;
                member<RE::ExtraDataList*>(0x100) = a_extras;
            }

        private:
            static constexpr std::size_t ROOT = 0x180;

            static RE::NiAVObject* rootOf(const void* a_reference)
            {
                return at<RE::NiAVObject*>(a_reference, ROOT);
            }
        };

        /**
         * The attach node lies in two others, each with a place and a scale of its own: the reference's extras get its place as seen from
         * above all of them, when the reference is marked for it.
         */
        void judgeAttachNode(Checks& a_tally)
        {
            constexpr std::uint8_t KEEPS_ATTACH_NODE = 1U << 2;
            static const REL::Relocation<const RE::BSFixedString*> attachName{ REL::RelocationID(1231287, 2689347, 1231287, 4796636) };
            const RE::NiPointer<RE::NiNode> root(new RE::NiNode(1));
            const RE::NiPointer<RE::NiNode> middle(new RE::NiNode(1));
            const RE::NiPointer<RE::NiNode> leaf(new RE::NiNode(0));
            root->local.translate = { 10.0F, 20.0F, 30.0F };
            root->local.scale = 2.0F;
            middle->local.translate = { 1.0F, -2.0F, 3.0F };
            middle->local.scale = 0.5F;
            leaf->local.translate = { 4.0F, 8.0F, -6.0F };
            leaf->local.scale = 3.0F;
            leaf->local.rotate = RE::NiMatrix3(0.6F, 0.8F, 0.0F, 0.0F, -0.8F, 0.6F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F);
            leaf->name = *attachName;
            root->AttachChild(middle.get(), true);
            middle->AttachChild(leaf.get(), true);
            for (const bool marked : { false, true }) {
                auto* extras = new RE::ExtraDataList();
                FakeReference reference(root.get(), extras);
                reference.member<std::uint8_t>(0x18) = marked ? KEEPS_ATTACH_NODE : 0;
                reference.as<RE::TESObjectREFR>()->StoreRefAttachNodeInitialPosition();
                RE::NiTransform kept;
                const bool isKept = extras->GetAttachNodeInitialTransform(kept);
                const auto place = root->local.translate + (middle->local.translate + leaf->local.translate * middle->local.scale) * root->local.scale;
                a_tally.answer("TESObjectREFR::StoreRefAttachNodeInitialPosition", isKept, marked);
                a_tally.check("TESObjectREFR::StoreRefAttachNodeInitialPosition",
                    !isKept || (isNear(kept.translate, place) && isNear(kept.scale, 3.0F) && isNear(kept.rotate[0].x, 0.6F) && isNear(kept.rotate[0].y, 0.8F)),
                    [&] {
                        return std::format("it keeps {} with a scale of {}, not {}", text(kept.translate), kept.scale, text(place));
                    });
                r38::destroyList(extras);
            }
        }

        // ---- the tints of an NPC

        /**
         * A tint that only counts how often it is deleted.
         */
        class FakeTint : public Fake<0x20, 4>
        {
        public:
            FakeTint()
            {
                answer(0, &countDelete);
            }

            std::uint32_t& deleted()
            {
                return member<std::uint32_t>(DELETED);
            }

        private:
            static constexpr std::size_t DELETED = 0x18;

            static void* countDelete(void* a_tint, std::uint32_t)
            {
                ++at<std::uint32_t>(a_tint, DELETED);
                return a_tint;
            }
        };

        /**
         * An own NPC with two tints loses them and the list. One that is a face preset keeps both when it is told so, and one that was made
         * in the game keeps the list, empty, or gets one.
         */
        void judgeTints(Checks& a_tally)
        {
            constexpr auto BINDING = "TESNPC::FreeTintingData";
            constexpr std::uint32_t MADE_IN_GAME = 1U << 14;
            constexpr std::uint32_t FACE_PRESET = 1U << 2;
            using Entries = RE::BGSCharacterTint::Entries;

            struct Case
            {
                std::uint32_t formFlags;
                std::uint32_t actorFlags;
                bool sparesPresets;
                bool hasList;
                bool keepsList;
                std::uint32_t deletes;
            };

            constexpr std::array<Case, 5> CASES{ { { 0, 0, false, true, false, 1 },
                { 0, FACE_PRESET, false, true, false, 1 },
                { 0, FACE_PRESET, true, true, true, 0 },
                { MADE_IN_GAME, 0, false, true, true, 1 },
                { MADE_IN_GAME, 0, false, false, true, 0 } } };
            for (const auto& one : CASES) {
                std::array<FakeTint, 2> tints;
                Blank<RE::TESNPC> npc;
                if (one.hasList) {
                    auto* list = RE::malloc<Entries>();
                    std::memset(static_cast<void*>(list), 0, sizeof(Entries));
                    for (auto& tint : tints) {
                        list->entriesA.push_back(tint.as<RE::BGSCharacterTint::Entry>());
                    }
                    npc->tintingData = list;
                }
                at<std::uint32_t>(&*npc, 0x10) = one.formFlags;
                at<std::uint32_t>(&npc->actorData.actorBaseFlags, 0) = one.actorFlags;
                npc->FreeTintingData(one.sparesPresets);
                const auto count = npc->tintingData ? npc->tintingData->entriesA.size() : 0;
                a_tally.check(BINDING,
                    (npc->tintingData != nullptr) == one.keepsList && tints[0].deleted() == one.deletes && tints[1].deleted() == one.deletes &&
                        count == (one.hasList && one.deletes == 0 ? 2U : 0U),
                    [&] {
                        return std::format("with the flags {:#x} and {:#x}, told {}: a list is left: {}, with {} tints; they were deleted {} and {} times",
                            one.formFlags,
                            one.actorFlags,
                            one.sparesPresets,
                            npc->tintingData != nullptr,
                            count,
                            tints[0].deleted(),
                            tints[1].deleted());
                    });
                // the list that is left goes the same way
                at<std::uint32_t>(&*npc, 0x10) = 0;
                if (npc->tintingData) {
                    npc->FreeTintingData(false);
                }
            }
        }

        // ---- the color of a skin

        /**
         * A material that only says what it is for.
         */
        class FakeMaterial : public Fake<0x100, 0x20>
        {
        public:
            using Feature = RE::BSShaderMaterial::Feature;

            explicit FakeMaterial(const Feature a_feature)
            {
                answer(5, &featureOf);
                member<Feature>(FEATURE) = a_feature;
            }

        private:
            static constexpr std::size_t FEATURE = 0xF0;

            static Feature featureOf(const void* a_material)
            {
                return at<Feature>(a_material, FEATURE);
            }
        };

        /**
         * An object with a skin, a face and something else: only the skin gets the player's color, and the passes are made again for the
         * skin and the face.
         */
        void judgeSkin(Checks& a_tally)
        {
            constexpr auto BINDING = "BSFaceGenUtils::UpdateBodyTintHelper";
            auto* npc = RE::PlayerCharacter::GetSingleton()->GetNPC();
            if (!npc) {
                return a_tally.leave({ BINDING }, "the player has no NPC");
            }
            FakeMaterial skin(FakeMaterial::Feature::kSkinTint);
            FakeMaterial face(FakeMaterial::Feature::kFace);
            FakeMaterial other(FakeMaterial::Feature::kDefault);
            FakeProperty ofSkin(1.0F, skin.as<void>());
            FakeProperty ofFace(1.0F, face.as<void>());
            FakeProperty ofOther(1.0F, other.as<void>());
            std::array<FakeGeometry, 3> shapes{ { FakeGeometry(&ofSkin), FakeGeometry(&ofFace), FakeGeometry(&ofOther) } };
            FakeNode<3> root({ &shapes[0], &shapes[1], &shapes[2] });
            RE::NiColorA wanted;
            npc->CalculateBodyTintColor(wanted, nullptr, true, false);
            RE::BSFaceGenUtils::UpdateBodyTintHelper(npc, root.as<RE::NiAVObject>());
            const auto colorOf = [](FakeMaterial& a_material) {
                return a_material.as<RE::BSLightingShaderMaterialSkinTint>()->tintColor;
            };
            const auto is = [&](FakeMaterial& a_material, const RE::NiColorA& a_color) {
                const auto color = colorOf(a_material);
                return isNear(color.r, a_color.r) && isNear(color.g, a_color.g) && isNear(color.b, a_color.b) && isNear(color.a, a_color.a);
            };
            const RE::NiColorA none{ 0.0F, 0.0F, 0.0F, 0.0F };
            a_tally.check(BINDING, wanted.r + wanted.g + wanted.b > 0.0F && is(skin, wanted) && is(face, none) && is(other, none), [&] {
                return std::format("the skin gets ({}, {}, {}), not ({}, {}, {}); the face's red is {}",
                    colorOf(skin).r,
                    colorOf(skin).g,
                    colorOf(skin).b,
                    wanted.r,
                    wanted.g,
                    wanted.b,
                    colorOf(face).r);
            });
            a_tally.check(BINDING, ofSkin.clears() > 0 && ofFace.clears() > 0 && ofOther.clears() == 0, [&] {
                return std::format("the passes were cleared {}, {} and {} times", ofSkin.clears(), ofFace.clears(), ofOther.clears());
            });
        }

        // ---- the textures of a head

        // the places of a texture set that the function reads
        constexpr std::size_t DIFFUSE = 0;
        constexpr std::size_t NORMAL = 1;
        constexpr std::size_t ENVIRONMENT = 5;
        constexpr std::size_t SMOOTHNESS = 7;
        constexpr std::uint32_t EVERY_PLACE = 0xFFFFFFFF;

        /**
         * The texture set of a material, which keeps the names it is given by their place.
         */
        class FakeTextures : public Fake<0x100, 0x40>
        {
        public:
            FakeTextures()
            {
                answer(REL::Module::IsVR() ? 0x2E : 0x2C, &keepName);
            }

            std::string_view name(const std::size_t a_place)
            {
                const auto* text = member<const char*>(NAMES + a_place * sizeof(void*));
                return text ? text : "";
            }

        private:
            static constexpr std::size_t NAMES = 0x20;

            static void keepName(void* a_textures, const std::uint32_t a_place, const char* a_name)
            {
                at<const char*>(a_textures, NAMES + a_place * sizeof(void*)) = a_name;
            }
        };

        /**
         * A face's texture set of the game's is put on an own material: first the normals alone, then all of it. A set without textures
         * leaves the material as it is, unless it is told to fill the gaps.
         */
        void judgeHeadTextures(Checks& a_tally)
        {
            constexpr auto BINDING = "BSFaceGenManager::OverrideHeadPartTextures";
            constexpr std::array PLACES{ DIFFUSE, NORMAL, ENVIRONMENT, SMOOTHNESS };
            auto* manager = RE::BSFaceGenManager::GetSingleton();
            auto* set = findForm<RE::BGSTextureSet>([](const RE::BGSTextureSet& a_set) {
                const std::string_view name = a_set.textures[DIFFUSE].textureName.c_str();
                return r38::isMainPluginOnly(a_set) && (name.starts_with("Actors\\") || name.starts_with("actors\\")) && !a_set.textures[NORMAL].textureName.empty() &&
                       !a_set.textures[SMOOTHNESS].textureName.empty();
            });
            if (!manager || !set) {
                return a_tally.leave({ BINDING }, "the game has no texture set for it");
            }
            Blank<RE::BSLightingShaderMaterialEnvmap> material;
            FakeTextures names;
            at<void*>(&material->textureSet, 0) = names.as<void>();
            FakeProperty property(1.0F, &*material);
            const auto textureAt = [&](const std::size_t a_place) -> RE::NiPointer<RE::NiTexture>& {
                return a_place == DIFFUSE       ? material->diffuseTexture
                       : a_place == NORMAL      ? material->normalTexture
                       : a_place == ENVIRONMENT ? material->envTexture
                                                : material->smoothnessSpecMaskTexture;
            };
            const auto put = [&](RE::BGSTextureSet* a_set, const std::uint32_t a_place, const bool a_fills) {
                manager->OverrideHeadPartTextures(a_set, property.as<RE::BSLightingShaderProperty>(), a_place, a_fills);
            };
            const auto holds = [&](const std::uint32_t a_place) {
                return std::ranges::all_of(PLACES, [&](const std::size_t a_each) {
                    const auto& wanted = set->textures[a_each].textureName;
                    const auto& texture = textureAt(a_each);
                    if ((a_place != EVERY_PLACE && a_place != a_each) || wanted.empty()) {
                        return !texture && names.name(a_each).empty();
                    }
                    return texture && texture->name == wanted && names.name(a_each) == wanted.c_str();
                });
            };
            const auto seen = [&] {
                std::string all;
                for (const auto place : PLACES) {
                    const auto& texture = textureAt(place);
                    all += std::format("{}{} ({})", all.empty() ? "" : ", ", texture ? texture->name.c_str() : "none", names.name(place));
                }
                return "the textures and names are " + all;
            };
            put(set, NORMAL, false);
            a_tally.check(BINDING, holds(NORMAL), seen);
            put(set, EVERY_PLACE, false);
            a_tally.check(BINDING, holds(EVERY_PLACE), seen);
            const auto letGo = [&] {
                for (const auto place : PLACES) {
                    textureAt(place).reset();
                }
            };
            letGo();
            Blank<RE::BGSTextureSet> empty;
            put(&*empty, EVERY_PLACE, false);
            a_tally.check(BINDING, !textureAt(DIFFUSE) && !textureAt(NORMAL) && !textureAt(SMOOTHNESS), "a set without textures puts some on");
            put(&*empty, EVERY_PLACE, true);
            a_tally.check(BINDING,
                textureAt(DIFFUSE) && textureAt(NORMAL) && textureAt(SMOOTHNESS) && !textureAt(ENVIRONMENT) && textureAt(DIFFUSE) != textureAt(NORMAL),
                "the gaps aren't filled with the game's own textures");
            letGo();
        }

        // ---- a thing of the workshop

        using Reference = RE::NiPointer<RE::TESObjectREFR>;

        float propertyOf(const RE::TESForm& a_form, const RE::ActorValueInfo* a_value)
        {
            const auto* sheet = a_form.As<RE::BGSPropertySheet>();
            if (sheet && sheet->properties) {
                for (const auto& [form, value] : *sheet->properties) {
                    if (form == a_value) {
                        return value.f;
                    }
                }
            }
            return 0.0F;
        }

        bool hasKeyword(const RE::TESForm& a_form, const RE::BGSKeyword* a_keyword)
        {
            bool found = false;
            if (const auto* keywords = a_keyword ? a_form.As<RE::BGSKeywordForm>() : nullptr) {
                keywords->ForEachKeyword([&](const RE::BGSKeyword* a_each) {
                    found = a_each == a_keyword;
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        /**
         * The first thing the workshop builds that fits, null for none.
         */
        template <class Fits>
        RE::TESBoundObject* findBuildable(Fits a_fits)
        {
            const auto* recipe = findForm<RE::BGSConstructibleObject>([&](const RE::BGSConstructibleObject& a_recipe) {
                const auto* made = a_recipe.createdItem ? a_recipe.createdItem->As<RE::TESBoundObject>() : nullptr;
                return made && a_fits(*made);
            });
            return recipe ? recipe->createdItem->template As<RE::TESBoundObject>() : nullptr;
        }

        /**
         * One reference of a base above the player, noted as the probe's own.
         */
        RE::ObjectRefHandle place(Context& a_ctx, RE::TESBoundObject* a_base)
        {
            if (!a_base) {
                return {};
            }
            auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
            spot.z += 600.0F;
            const auto handle = f4cf::game::placeInWorld(*a_base, spot, 0.0F);
            if (const auto reference = handle.get()) {
                a_ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void remove(Context& a_ctx, const RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : Reference()) {
                a_ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
        }

        /**
         * A wall or the like does its work unless it is destroyed, and a lamp far from any generator doesn't.
         */
        void judgeProduce(Checks& a_tally, RE::TESObjectREFR& a_plain, RE::TESObjectREFR& a_lamp)
        {
            constexpr auto BINDING = "Workshop::CanProduce";
            constexpr std::uint32_t DESTROYED = 1U << 23;
            a_tally.answer(BINDING, RE::Workshop::CanProduce(a_plain), true);
            a_tally.answer(BINDING, RE::Workshop::CanProduce(a_lamp), false);
            const Swapped broken(a_plain.formFlags, a_plain.formFlags | DESTROYED);
            a_tally.answer(BINDING, RE::Workshop::CanProduce(a_plain), false);
        }

        // ---- a radio station

        /**
         * One station of the radio's table: the members that are read here.
         */
        struct Station
        {
            std::uint32_t transmitter; // 30
            std::uint32_t source; // 34
            float frequency; // 38
            std::uint16_t uses; // 3C
        };

        /**
         * The station a reference is, looked up in the engine's table by hand; zeros when it is none.
         */
        Station stationOf(const RE::TESObjectREFR& a_reference)
        {
            struct Entry
            {
                std::uint32_t key;
                const void* value;
                const Entry* next;
            };

            static const REL::Relocation<RE::BSReadWriteLock*> lock{ REL::RelocationID(1445507, 2697748) };
            static const REL::Relocation<const std::uint32_t*> size{ REL::RelocationID(665448, 2664040) };
            static const REL::Relocation<const Entry* const*> entries{ REL::RelocationID(642135, 2664044) };
            const RE::BSAutoReadLock held(*lock);
            const auto handle = RE::ObjectRefHandle(const_cast<RE::TESObjectREFR&>(a_reference).GetHandle());
            for (std::uint32_t i = 0; *entries && i < *size; ++i) {
                const auto& entry = (*entries)[i];
                if (entry.next && entry.key == at<std::uint32_t>(&handle, 0) && entry.value) {
                    return at<Station>(entry.value, 0x30);
                }
            }
            return {};
        }

        /**
         * One reference without a frequency isn't a station; with one it is, once however often it is told, and another one repeats it.
         */
        void judgeStation(Checks& a_tally, RE::TESObjectREFR& a_station, RE::TESObjectREFR& a_repeater)
        {
            constexpr auto BINDING = "RadioManager::RegisterRadioTransmitterImpl";
            using unregister_t = void(RE::TESObjectREFR&, std::uint32_t);
            static const REL::Relocation<unregister_t*> unregister{ REL::RelocationID(1135710, 2227663) };
            constexpr float FREQUENCY = 987.25F;
            constexpr float REPEATED = 912.5F;
            if (!a_station.extraList || !a_repeater.extraList || a_station.extraList->HasType(RE::EXTRA_DATA_TYPE::kRadioData)) {
                return a_tally.leave({ BINDING }, "the things have no list of extras, or are radios already");
            }
            const auto idOf = [](RE::TESObjectREFR& a_reference) {
                const auto handle = a_reference.GetHandle();
                return at<std::uint32_t>(&handle, 0);
            };
            const auto check = [&](RE::TESObjectREFR& a_reference, const Station& a_wanted) {
                const auto now = stationOf(a_reference);
                a_tally.check(BINDING,
                    now.transmitter == a_wanted.transmitter && now.source == a_wanted.source && isNear(now.frequency, a_wanted.frequency) && now.uses == a_wanted.uses,
                    [&] {
                        return std::format("the station is {:#x} from {:#x} at {}, used {} times, not {:#x} from {:#x} at {}, {} times",
                            now.transmitter,
                            now.source,
                            now.frequency,
                            now.uses,
                            a_wanted.transmitter,
                            a_wanted.source,
                            a_wanted.frequency,
                            a_wanted.uses);
                    });
            };
            const auto tell = [](RE::TESObjectREFR& a_reference, RE::TESObjectREFR* a_from) {
                RE::RadioManager::RegisterRadioTransmitterImpl(a_reference, 0, a_from, false);
            };
            auto* own = r38::makeExtra<RE::ExtraRadioData>();
            auto* repeats = r38::makeExtra<RE::ExtraRadioData>();
            auto& frequency = at<float>(own, sizeof(RE::BSExtraData));
            at<float>(repeats, sizeof(RE::BSExtraData)) = REPEATED;
            a_station.extraList->AddExtra(own);
            a_repeater.extraList->AddExtra(repeats);
            tell(a_station, nullptr);
            check(a_station, {});
            frequency = FREQUENCY;
            tell(a_station, nullptr);
            check(a_station, { idOf(a_station), 0, FREQUENCY, 1 });
            tell(a_station, nullptr);
            check(a_station, { idOf(a_station), 0, FREQUENCY, 2 });
            tell(a_repeater, &a_station);
            check(a_repeater, { idOf(a_repeater), idOf(a_station), REPEATED, 1 });
            unregister(a_repeater, 0);
            unregister(a_station, 0);
            unregister(a_station, 0);
            check(a_station, {});
            check(a_repeater, {});
            // without a frequency the things are no radios for whatever looks at them until they are gone
            frequency = 0.0F;
            at<float>(repeats, sizeof(RE::BSExtraData)) = 0.0F;
        }

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle plain;
            RE::ObjectRefHandle lamp;
        };

        /**
         * What needs no reference in the world comes first; the two things are placed in the first frame and used in the next.
         */
        Step judgeReferences(Context& a_ctx)
        {
            auto& state = a_ctx.state<State>();
            if (state.phase.at == 0) {
                // a thing with this keyword waits for a radiator, whatever power it asks for
                static const REL::Relocation<RE::BGSKeyword**> canBePowered{ REL::VariantID(829709, 2689895, 0x5941720, 4797185) };
                const auto* needed = RE::ActorValue::GetSingleton()->powerRequired;
                state.plain = place(a_ctx, findBuildable([&](const RE::TESBoundObject& a_object) {
                    const auto type = a_object.GetFormType();
                    return (type == RE::ENUM_FORM_ID::kSTAT || type == RE::ENUM_FORM_ID::kMSTT) && std::abs(propertyOf(a_object, needed)) < 0.001F &&
                           !hasKeyword(a_object, *canBePowered);
                }));
                state.lamp = place(a_ctx, findBuildable([&](const RE::TESBoundObject& a_object) {
                    return a_object.GetFormType() != RE::ENUM_FORM_ID::kNPC_ && propertyOf(a_object, needed) > 0.0F;
                }));
                return state.phase.to(a_ctx, 1);
            }
            Checks tally;
            judgeAttachNode(tally);
            judgeTints(tally);
            judgeSkin(tally);
            judgeHeadTextures(tally);
            const auto plain = state.plain ? state.plain.get() : Reference();
            const auto lamp = state.lamp ? state.lamp.get() : Reference();
            if (plain && lamp) {
                judgeProduce(tally, *plain, *lamp);
                judgeStation(tally, *plain, *lamp);
            } else {
                tally.leave({ "Workshop::CanProduce", "RadioManager::RegisterRadioTransmitterImpl" }, "the two things weren't placed");
            }
            remove(a_ctx, state.plain);
            remove(a_ctx, state.lamp);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-references", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "own calls on a wall and a lamp of the workshop and on stand-ins: whether they do their work, a radio station and its repeater, the place "
                               "of an attach node, an NPC's tints, the color of a skin and the textures of a head" },
            judgeReferences);
    }
}
