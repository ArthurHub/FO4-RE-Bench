// Slice audit, records: getters an older probe only called, or whose answer it judged by its class alone, against the record or the
// default object they stand for. A record that is written is put back in the same frame.

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/PowerArmor.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESWorldSpace.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::audit2_records
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;

        // ------------------------------------------------------------------------------------------- default objects

        /**
         * The form of the default object with this editor ID, from the list each such object enters itself in; null when the list has
         * none, which a_isThere tells from one without a form.
         */
        const RE::TESForm* formOfDefaultObject(const std::string_view a_name, bool& a_isThere)
        {
            a_isThere = false;
            const auto* list = RE::BGSDefaultObject::GetSingleton();
            if (!list) {
                return nullptr;
            }
            for (const auto* object : *list) {
                if (object && object->formEditorID.c_str() && a_name == object->formEditorID.c_str()) {
                    a_isThere = true;
                    return object->form;
                }
            }
            return nullptr;
        }

        struct Getter
        {
            const char* binding;
            const RE::TESForm* got;
            const char* object;
        };

        void checkAgainstNamed(Checks& a_checks, const Getter& a_getter)
        {
            bool isThere = false;
            const auto* want = formOfDefaultObject(a_getter.object, isThere);
            a_checks.that(isThere && a_getter.got == want,
                a_getter.binding,
                std::format("{:08X}, {} is {}",
                    a_getter.got ? a_getter.got->GetFormID() : 0,
                    a_getter.object,
                    !isThere ? "not in the list" : (want ? std::format("{:08X}", want->GetFormID()) : "empty")));
        }

        /**
         * Every getter of PowerArmor and BGSAudio that gives a default object, against the object of that name.
         */
        void checkDefaultObjects(Checks& a_checks)
        {
            namespace Armor = RE::PowerArmor;
            using Audio = RE::BGSAudio;
            const std::array getters{
                Getter{ "PowerArmor::GetArmorKeyword", Armor::GetArmorKeyword(), "PowerArmorArmorKeyword_DO" },
                Getter{ "PowerArmor::GetBatteryKeyword", Armor::GetBatteryKeyword(), "PowerArmorBatteryKeyword_DO" },
                Getter{ "PowerArmor::GetDefaultBatteryObject", Armor::GetDefaultBatteryObject(), "PowerArmorDefaultBatteryObject_DO" },
                Getter{ "PowerArmor::GetLinkedFurnitureKeyword", Armor::GetLinkedFurnitureKeyword(), "PowerArmorLinkedFurnitureKeyword_DO" },
                Getter{ "PowerArmor::GetFurnitureKeyword", Armor::GetFurnitureKeyword(), "PowerArmorKeyword_DO" },
                Getter{ "PowerArmor::GetPipboyLightOverrideKeyword", Armor::GetPipboyLightOverrideKeyword(), "PipboyLightOverrideKeyword_DO" },
                Getter{ "PowerArmor::GetFrameKeyword", Armor::GetFrameKeyword(), "PowerArmorFrameKeyword_DO" },
                Getter{ "PowerArmor::GetPreventCoreStealingKeyword", Armor::GetPreventCoreStealingKeyword(), "PowerArmorPreventCoreStealingKeyword_DO" },
                Getter{ "PowerArmor::GetPreventArmorDamageKeyword", Armor::GetPreventArmorDamageKeyword(), "PowerArmorPreventArmorDamageKeyword_DO" },
                Getter{ "PowerArmor::GetPreventExitTriggerKeyword", Armor::GetPreventExitTriggerKeyword(), "PowerArmorPreventExitTriggerKeyword_DO" },
                Getter{ "PowerArmor::GetBatteryCriticalSound", Armor::GetBatteryCriticalSound(), "PowerArmorBatteryCriticalSound_DO" },
                Getter{ "PowerArmor::GetBatteryRechargeSound", Armor::GetBatteryRechargeSound(), "PowerArmorBatteryRechargeSound_DO" },
                Getter{ "PowerArmor::GetBatteryDrainSound", Armor::GetBatteryDrainSound(), "PowerArmorBatteryDrainSound_DO" },
                Getter{ "PowerArmor::GetBatteryMaximumSound", Armor::GetBatteryMaximumSound(), "PowerArmorBatteryLevelMaximumSound_DO" },
                Getter{ "PowerArmor::GetBatteryDepletedSound", Armor::GetBatteryDepletedSound(), "PowerArmorBatteryLevelDepleted_DO" },
                Getter{ "PowerArmor::GetInteriorHumSound", Armor::GetInteriorHumSound(), "PowerArmorInteriorHumSound_DO" },
                Getter{ "PowerArmor::GetBatteryAutoLoadSound", Armor::GetBatteryAutoLoadSound(), "PowerArmorBatteryAutoLoadSound_DO" },
                Getter{ "PowerArmor::GetPowerArmorRace", Armor::GetPowerArmorRace(), "PowerArmorRace_DO" },
                Getter{ "PowerArmor::GetPipboyLightOverride", Armor::GetPipboyLightOverride(), "PipboyLightOverride_DO" },
                Getter{ "PowerArmor::GetDefaultFrame", Armor::GetDefaultFrame(), "PowerArmorDefaultFrameArmor_DO" },
                Getter{ "PowerArmor::GetDefaultFrameFurniture", Armor::GetDefaultFrameFurniture(), "PowerArmorDefaultFrameFurniture_DO" },
                Getter{ "PowerArmor::GetBatteryDamageRateValue", Armor::GetBatteryDamageRateValue(), "PowerArmorBatteryDamageRateValue_DO" },
                Getter{ "PowerArmor::GetCombatStyle", Armor::GetCombatStyle(), "PowerArmorCombatStyle_DO" },
                Getter{ "PowerArmor::GetInteriorSoundCategorySnapshot", Armor::GetInteriorSoundCategorySnapshot(), "PowerArmorInteriorSoundCategorySnapshot_DO" },
                Getter{ "PowerArmor::GetFusionCoreLaunchPerk", Armor::GetFusionCoreLaunchPerk(), "PowerArmorFusionCoreLaunchPerk_DO" },
                Getter{ "PowerArmor::GetFusionCoreLaunchWeapon", Armor::GetFusionCoreLaunchWeapon(), "PowerArmorFusionCoreLaunchWeapon_DO" },
                Getter{ "BGSAudio::GetPlayerVoiceSoundCategory", Audio::GetPlayerVoiceSoundCategory(), "PlayerVoiceSoundCategory_DO" },
                Getter{ "BGSAudio::GetPipboyRadioSoundCategory", Audio::GetPipboyRadioSoundCategory(), "PipboyRadioCategory_DO" },
                Getter{ "BGSAudio::GetWorldRadioSoundCategory", Audio::GetWorldRadioSoundCategory(), "WorldRadioCategory_DO" },
                Getter{ "BGSAudio::GetHolotapeSoundCategory", Audio::GetHolotapeSoundCategory(), "HolotapeSoundCategory_DO" },
                Getter{ "BGSAudio::GetMainMenuSoundCategory", Audio::GetMainMenuSoundCategory(), "MainMenuSoundCategory_DO" },
                Getter{ "BGSAudio::GetWeatherSoundCategory", Audio::GetWeatherSoundCategory(), "WeatherSoundCategory_DO" },
            };
            for (const auto& getter : getters) {
                checkAgainstNamed(a_checks, getter);
            }

            // the older categories are the manager's own objects, which its table names
            using Object = RE::DEFAULT_OBJECT;

            struct Managed
            {
                const char* binding;
                const RE::TESForm* got;
                Object object;
            };

            const std::array managed{
                Managed{ "BGSAudio::GetDialogVoiceSoundCategory", Audio::GetDialogVoiceSoundCategory(), Object::kDialogueVoiceCategory },
                Managed{ "BGSAudio::GetNonDialogVoiceSoundCategory", Audio::GetNonDialogVoiceSoundCategory(), Object::kNonDialogueVoiceCategory },
                Managed{ "BGSAudio::GetFadeFXDuringDialogueSoundCategory", Audio::GetFadeFXDuringDialogueSoundCategory(), Object::kSFXToFadeInDialogueCategory },
                Managed{ "BGSAudio::GetPauseDuringLoadingMenuCategory", Audio::GetPauseDuringLoadingMenuCategory(), Object::kPauseDuringLoadingMenuCategory },
                Managed{ "BGSAudio::GetMusicCategory", Audio::GetMusicCategory(), Object::kMusicSoundCategory },
                Managed{ "BGSAudio::GetMasterSoundCategory", Audio::GetMasterSoundCategory(), Object::kMasterSoundCategory },
            };
            const auto* manager = RE::BGSDefaultObjectManager::GetSingleton();
            const auto table = RE::GetDefaultObjectData();
            for (const auto& each : managed) {
                const auto* want = manager->GetDefaultObject(each.object);
                const auto index = RE::GetDefaultObjectIndex(each.object);
                a_checks.that(each.got && each.got == want,
                    each.binding,
                    std::format("{:08X}, \"{}\" is {:08X}",
                        each.got ? each.got->GetFormID() : 0,
                        index >= 0 ? table[static_cast<std::size_t>(index)].name : "none",
                        want ? want->GetFormID() : 0));
            }
        }

        // ------------------------------------------------------------------------------------------- worldspaces

        using ParentUse = RE::TESWorldSpace::PARENT_USE_FLAG;

        /**
         * The world whose own data counts for a_use: a_world, or the parent it takes that from.
         */
        const RE::TESWorldSpace& ownerOf(const RE::TESWorldSpace& a_world, const ParentUse a_use)
        {
            const auto* world = &a_world;
            for (int depth = 0; depth < 10 && world->GetParentWorld(a_use); ++depth) {
                world = world->GetParentWorld(a_use);
            }
            return *world;
        }

        /**
         * Whether the record's map offsets are the ones that hide the markers: no shift, and the scale nobody set.
         */
        bool hidesMarkers(const RE::TESWorldSpace& a_world)
        {
            const auto& map = a_world.worldMapOffsetData;
            return common::fEqual(map.mapOffsetX, 0.0F) && common::fEqual(map.mapOffsetY, 0.0F) && common::fEqual(map.mapOffsetZ, 0.0F) && common::fEqual(map.mapScale, -1.0F);
        }

        /**
         * GetHideMapMarkers of one world with its map offsets written both ways.
         */
        void checkHiddenMarkers(Checks& a_checks, RE::TESWorldSpace& a_world)
        {
            auto& map = a_world.worldMapOffsetData;
            const auto before = map;
            map.mapOffsetX = map.mapOffsetY = map.mapOffsetZ = 0.0F;
            map.mapScale = -1.0F;
            const bool hidden = a_world.GetHideMapMarkers();
            map.mapScale = 1.0F;
            const bool scaled = a_world.GetHideMapMarkers();
            map.mapScale = -1.0F;
            map.mapOffsetY = 5.0F;
            const bool shifted = a_world.GetHideMapMarkers();
            map = before;
            a_checks.that(hidden && !scaled && !shifted, "TESWorldSpace::GetHideMapMarkers", std::format("{} at scale -1, {} at 1, {} with a shift", hidden, scaled, shifted));
        }

        /**
         * Every world's getters against its record, or the record of the parent it uses.
         */
        void checkWorlds(Checks& a_checks)
        {
            constexpr std::int8_t BORDER_REGION = 0x4;
            int worlds = 0;
            int hidden = 0;
            int fromParent = 0;
            int wrongHidden = 0;
            int wrongWater = 0;
            int waters = 0;
            int wrongTexture = 0;
            int textures = 0;
            int wrongSky = 0;
            int skies = 0;
            int wrongBorder = 0;
            int borders = 0;
            RE::TESWorldSpace* first = nullptr;
            for (auto* world : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWorldSpace>()) {
                if (!world) {
                    continue;
                }
                first = first ? first : world;
                ++worlds;
                hidden += world->GetHideMapMarkers() ? 1 : 0;
                wrongHidden += world->GetHideMapMarkers() != hidesMarkers(*world) ? 1 : 0;

                const auto& lod = ownerOf(*world, ParentUse::kLOD);
                fromParent += &lod != world ? 1 : 0;
                if (lod.lodWater) {
                    ++waters;
                    wrongWater += world->GetLODWaterType() != lod.lodWater ? 1 : 0;
                }

                const auto& map = ownerOf(*world, ParentUse::kMap);
                const std::string_view want = map.textureName.c_str() ? map.textureName.c_str() : "";
                const char* got = world->GetWorldMapTextureName();
                textures += want.empty() ? 0 : 1;
                wrongTexture += (got ? std::string_view(got) : std::string_view()) != want ? 1 : 0;

                // a world without a sky cell would be given one
                const auto& sky = ownerOf(*world, ParentUse::kSkyCell);
                if (sky.skyCell) {
                    ++skies;
                    wrongSky += world->GetSkyCell() != sky.skyCell ? 1 : 0;
                }

                const bool hasBorder = (world->flags & BORDER_REGION) != 0;
                borders += hasBorder ? 1 : 0;
                wrongBorder += world->GetHasBorderRegion() != hasBorder ? 1 : 0;
            }
            a_checks.note("worlds", std::format("{}, {} with a parent's LOD", worlds, fromParent));
            a_checks.that(wrongHidden == 0, "TESWorldSpace::GetHideMapMarkers (records)", std::format("{} hide them, {} wrong", hidden, wrongHidden));
            a_checks.that(waters > 0 && wrongWater == 0, "TESWorldSpace::GetLODWaterType", std::format("{} with one, {} wrong", waters, wrongWater));
            a_checks.that(textures > 0 && wrongTexture == 0, "TESWorldSpace::GetWorldMapTextureName", std::format("{} with one, {} wrong", textures, wrongTexture));
            a_checks.that(skies > 0 && wrongSky == 0, "TESWorldSpace::GetSkyCell", std::format("{} with one, {} wrong", skies, wrongSky));
            a_checks.that(borders > 0 && borders < worlds && wrongBorder == 0, "TESWorldSpace::GetHasBorderRegion", std::format("{} with one, {} wrong", borders, wrongBorder));
            if (!first) {
                return;
            }
            checkHiddenMarkers(a_checks, *first);
            const auto flags = first->flags;
            first->SetHasBorderRegion(true);
            const auto on = first->flags;
            first->SetHasBorderRegion(false);
            const auto off = first->flags;
            first->flags = flags;
            a_checks.that(on == static_cast<std::int8_t>(flags | BORDER_REGION) && off == static_cast<std::int8_t>(flags & ~BORDER_REGION),
                "TESWorldSpace::SetHasBorderRegion",
                std::format("flags {:#x}, set {:#x}, cleared {:#x}", flags, on, off));
        }

        // ------------------------------------------------------------------------------------------- magic

        /**
         * When an enchantment takes its item's charge, by its casting type and charge time: while charging for fire and forget with a
         * charge time, on the release without one, while casting for concentration. They are written into a spell record that says it is
         * an enchantment meanwhile: an enchantment record answers with its effects' charge time and not its own.
         */
        void checkResourceUse(Checks& a_checks)
        {
            using Casting = RE::MagicSystem::CastingType;
            namespace Magic = RE::MagicUtilities;
            const auto* values = RE::ActorValue::GetSingleton();
            const auto& spells = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>();
            auto* item = spells.empty() ? nullptr : spells[0];
            if (!item || !values->rightItemCharge) {
                a_checks.note("MagicUtilities", "not judged: no spell, or no actor value for an item's charge");
                return;
            }
            const auto spellType = item->data.spellType;
            const auto flags = item->data.flags;
            // without it a spell too answers with its effects' charge time
            item->data.flags |= 1;
            item->data.spellType = RE::MagicSystem::SpellType::kEnchantment;
            const auto castingType = item->data.castingType;
            const float chargeTime = item->data.chargeTime;
            constexpr auto RIGHT = static_cast<RE::MagicSystem::CastingSource>(1);
            constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);
            const auto ask = [&](const Casting a_casting, const float a_chargeTime, const RE::MagicSystem::CastingSource a_source) {
                item->data.castingType = a_casting;
                item->data.chargeTime = a_chargeTime;
                std::string when;
                when += Magic::UsesResourceWhileCharging(item, a_source) ? "charging " : "";
                when += Magic::UsesResourceOnRelease(item, a_source) ? "release " : "";
                when += Magic::UsesResourceWhileCasting(item, a_source) ? "casting " : "";
                return when;
            };
            const std::array<std::pair<std::string, std::string>, 5> seen{ {
                { ask(Casting::kFireAndForget, 1.0F, RIGHT), "charging " },
                { ask(Casting::kFireAndForget, 0.0F, RIGHT), "release " },
                { ask(Casting::kConcentration, 0.0F, RIGHT), "casting " },
                { ask(Casting::kConstantEffect, 0.0F, RIGHT), "" },
                { ask(Casting::kFireAndForget, 0.0F, INSTANT), "" },
            } };
            item->data.spellType = spellType;
            item->data.flags = flags;
            item->data.castingType = castingType;
            item->data.chargeTime = chargeTime;
            bool isRight = true;
            std::string all;
            for (const auto& [got, want] : seen) {
                isRight = isRight && got == want;
                all += std::format("[{}]", got);
            }
            a_checks.that(isRight,
                "MagicUtilities::UsesResourceWhileCharging, UsesResourceOnRelease, UsesResourceWhileCasting",
                std::format("{} for a charge time, none, concentration, constant, an instant source", all));
        }

        /**
         * IsHitEffectArtScaleOverridden follows the effect's dual cast data: its own hit art, unless it takes the hit effect's scale.
         */
        void checkDualCastScale(Checks& a_checks)
        {
            constexpr std::uint32_t INHERITS_SCALE = 0x1;
            RE::EffectSetting* effect = nullptr;
            RE::BGSArtObject* art = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::EffectSetting>()) {
                if (form && !form->data.dualCastData && form->data.hitEffectArt) {
                    effect = form;
                    art = form->data.hitEffectArt;
                    break;
                }
            }
            if (!effect) {
                a_checks.note("EffectSetting::IsHitEffectArtScaleOverridden", "not judged: no effect with a hit art and without dual cast data");
                return;
            }
            // the function only reads the record's data, so an empty one of its size will do
            alignas(RE::BGSDualCastData) std::array<std::byte, sizeof(RE::BGSDualCastData)> storage{};
            auto* dual = reinterpret_cast<RE::BGSDualCastData*>(storage.data());
            const bool without = effect->IsHitEffectArtScaleOverridden();
            effect->data.dualCastData = dual;
            dual->data.hitEffectArt = nullptr;
            dual->data.flags = 0;
            const bool noArt = effect->IsHitEffectArtScaleOverridden();
            dual->data.hitEffectArt = art;
            const bool own = effect->IsHitEffectArtScaleOverridden();
            dual->data.flags = INHERITS_SCALE;
            const bool inherits = effect->IsHitEffectArtScaleOverridden();
            effect->data.dualCastData = nullptr;
            a_checks.that(!without && !noArt && own && !inherits,
                "EffectSetting::IsHitEffectArtScaleOverridden",
                std::format("{} without dual cast data, {} without its art, {} with it, {} when it takes the scale over", without, noArt, own, inherits));
        }

        template <class Check>
        Step once(Context& ctx, Check a_check)
        {
            Checks checks;
            a_check(checks);
            checks.report(ctx);
            return checks.result();
        }
    }

    REBENCH_PROBE("audit", "default-objects", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the getters of PowerArmor and BGSAudio give the default object their name says, found by its editor ID or the manager's table",
        },
        [](Context& ctx) -> Step {
            return once(ctx, checkDefaultObjects);
        });

    REBENCH_PROBE("audit", "world-records", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "every world's hidden map markers, LOD water, map texture, sky cell and border region against its record or the parent's it uses",
        },
        [](Context& ctx) -> Step {
            return once(ctx, checkWorlds);
        });

    REBENCH_PROBE("audit", "magic-records", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "when an enchantment takes its item's charge by casting type and charge time; whose scale the hit art of a dual cast effect has",
        },
        [](Context& ctx) -> Step {
            return once(ctx, [](Checks& a_checks) {
                checkResourceUse(a_checks);
                checkDualCastScale(a_checks);
            });
        });
}
