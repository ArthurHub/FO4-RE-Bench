// Round 7 (R7) of the beyond-libxse items: tier-3 classes, functions, globals and events, by area
// (classes, forms, world, refs, navmesh, quest, scene, render, ui, vr). Each area keeps its helpers in its own namespace.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- area classes
namespace re_bench::probe::r7_classes
{
    namespace
    {
        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Counts the table's vtables that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (name->decorated != decorated) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkVtableIds(Context& ctx)
        {
            Checked checked;
            checked.entry(".?AVBedEnterHandler@@", RE::VTABLE::BedEnterHandler);
            checked.entry(".?AVPlayerBedEnterHandler@@", RE::VTABLE::PlayerBedEnterHandler);
            checked.entry(".?AVChairEnterHandler@@", RE::VTABLE::ChairEnterHandler);
            checked.entry(".?AVPlayerChairEnterHandler@@", RE::VTABLE::PlayerChairEnterHandler);
            checked.entry(".?AVBSGameSound@@", RE::VTABLE::BSGameSound);
            checked.entry(".?AVBSNullImplGameSound@@", RE::VTABLE::BSNullImplGameSound);
            checked.entry(".?AVMoviePlayer@@", RE::VTABLE::MoviePlayer);
            checked.entry(".?AVBGSMoviePlayer@@", RE::VTABLE::BGSMoviePlayer);
            checked.entry(".?AVAddCellGrassTask@@", RE::VTABLE::AddCellGrassTask);
            checked.entry(".?AVCellLoaderTask@@", RE::VTABLE::CellLoaderTask);
            checked.entry(".?AVBSIAudioEffectParameters@@", RE::VTABLE::BSIAudioEffectParameters);
            checked.entry(".?AVTESRegionGrassObject@@", RE::VTABLE::TESRegionGrassObject);
            checked.entry(".?AVBGSQueuedObjectDowngrade@@", RE::VTABLE::BGSQueuedObjectDowngrade);
            checked.entry(".?AVBGSQueuedTerrainDowngrade@@", RE::VTABLE::BGSQueuedTerrainDowngrade);
            checked.entry(".?AVBGSQueuedTerrainUpdate@@", RE::VTABLE::BGSQueuedTerrainUpdate);
            checked.entry(".?AVBGSQueuedTerrainUpgrade@@", RE::VTABLE::BGSQueuedTerrainUpgrade);
            checked.entry(".?AUBSIPlaybackCharacteristics@BSISoundDescriptor@@", RE::VTABLE::BSISoundDescriptor__BSIPlaybackCharacteristics);
            checked.entry(".?AVBSTaskletGroupData@@", RE::VTABLE::BSTaskletGroupData);
            checked.entry(".?AVBSWin32TaskletGroupData@@", RE::VTABLE::BSWin32TaskletGroupData);
            checked.entry(".?AVIGamebryoSequenceGeneratorHolderSingleton@@", RE::VTABLE::IGamebryoSequenceGeneratorHolderSingleton);
            checked.entry(".?AUDynamicAttenuationCharacteristics@BGSSoundOutput@@", RE::VTABLE::BGSSoundOutput__DynamicAttenuationCharacteristics);
            checked.entry(".?AUBSIAttenuationCharacteristics@BSISoundOutputModel@@", RE::VTABLE::BSISoundOutputModel__BSIAttenuationCharacteristics);
            checked.entry(".?AVITextureDB@@", RE::VTABLE::ITextureDB);
            checked.entry(".?AVFileOpenerBase@GFx@Scaleform@@", RE::VTABLE::Scaleform__GFx__FileOpenerBase);
            checked.entry(".?AVBSIFootIkRaycastInterfaceDB@@", RE::VTABLE::BSIFootIkRaycastInterfaceDB);
            checked.entry(".?AVBGSZoneTargetListener@@", RE::VTABLE::BGSZoneTargetListener);
            checked.entry(".?AUIRecursiveVisitor@BSNavmeshInfoMap@@", RE::VTABLE::BSNavmeshInfoMap__IRecursiveVisitor);
            checked.entry(".?AVIPathBuilder@@", RE::VTABLE::IPathBuilder);
            checked.entry(".?AVBSPathingLOSGrid@@", RE::VTABLE::BSPathingLOSGrid);
            checked.entry(".?AVBSPathingLOSGridMap@@", RE::VTABLE::BSPathingLOSGridMap);
            checked.entry(".?AVMagicItemFindFunctor@@", RE::VTABLE::MagicItemFindFunctor);
            checked.entry(".?AVZlibSupport@GFx@Scaleform@@", RE::VTABLE::Scaleform__GFx__ZlibSupport);
            checked.entry(".?AVZlibSupportBase@GFx@Scaleform@@", RE::VTABLE::Scaleform__GFx__ZlibSupportBase);
            checked.entry(".?AVTESRegionObject@@", RE::VTABLE::TESRegionObject);
            checked.entry(".?AVTESRegionObjectBase@@", RE::VTABLE::TESRegionObjectBase);
            checked.entry(".?AUISmoothingRayValidator@@", RE::VTABLE::ISmoothingRayValidator);
            checked.entry(".?AVForEachHitEffectVisitor@ActiveEffect@@", RE::VTABLE::ActiveEffect__ForEachHitEffectVisitor);
            checked.entry(".?AUProcessTechniquesFunctor@BGSAttachTechniquesUtil@@", RE::VTABLE::BGSAttachTechniquesUtil__ProcessTechniquesFunctor);
            checked.entry(".?AUIVisitor@BSNavmeshInfoMap@@", RE::VTABLE::BSNavmeshInfoMap__IVisitor);
            checked.entry(".?AVBSNavmeshReferenceObstacleArray@@", RE::VTABLE::BSNavmeshReferenceObstacleArray);
            checked.entry(".?AUCheckLineOfSightFilter@BSPathing@@", RE::VTABLE::BSPathing__CheckLineOfSightFilter);
            checked.entry(".?AUEdgeFoundVisitor@BSPathing@@", RE::VTABLE::BSPathing__EdgeFoundVisitor);
            checked.entry(".?AUINavmeshInfoVisitor@BSPrecomputedNavmeshInfoPathMap@@", RE::VTABLE::BSPrecomputedNavmeshInfoPathMap__INavmeshInfoVisitor);
            checked.entry(".?AVCellHfCollision@@", RE::VTABLE::CellHfCollision);
            checked.entry(".?AVForEachSpellVisitor@Actor@@", RE::VTABLE::Actor__ForEachSpellVisitor);
            checked.entry(".?AVIExplosionFactory@@", RE::VTABLE::IExplosionFactory);
            checked.entry(".?AVPreloadableVisitor@MagicItem@@", RE::VTABLE::MagicItem__PreloadableVisitor);
            checked.entry(".?AVMagicItemTraversalFunctor@@", RE::VTABLE::MagicItemTraversalFunctor);
            checked.entry(".?AUIPostCreationModification@MagicTarget@@", RE::VTABLE::MagicTarget__IPostCreationModification);
            checked.entry(".?AVBSPathingNumericIDVisitor@@", RE::VTABLE::BSPathingNumericIDVisitor);
            checked.entry(".?AVSaveLoadMagicCasterVisitor@@", RE::VTABLE::SaveLoadMagicCasterVisitor);
            checked.entry(".?AVRequestScrapCallback@Workshop@@", RE::VTABLE::Workshop__RequestScrapCallback);
            checked.entry(".?AVIDebugNameFunctor@BSInputEnableManager@@", RE::VTABLE::BSInputEnableManager__IDebugNameFunctor);
            checked.entry(".?AUInitDataBuild@ExamineConfirmMenu@@", RE::VTABLE::ExamineConfirmMenu__InitDataBuild);
            checked.entry(".?AVImageSpaceShaderParam@@", RE::VTABLE::ImageSpaceShaderParam);
            checked.entry(".?AVPerkRankVisitor@@", RE::VTABLE::PerkRankVisitor);
            checked.entry(".?AUIMiscStatVisitor@MiscStatManager@@", RE::VTABLE::MiscStatManager__IMiscStatVisitor);
            checked.entry(".?AUSkyStaticFunctor@TESWeather@@", RE::VTABLE::TESWeather__SkyStaticFunctor);
            checked.entry(".?AVIValidFunc@ContainerMenuBase@@", RE::VTABLE::ContainerMenuBase__IValidFunc);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }
    }

    // every vtable entry this round writes, through the running game's RTTI
    REBENCH_PROBE("R7", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r7 declares: each ID is its class's vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });
}

// ---- area forms
namespace re_bench::probe::r7_forms
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID HUMAN_RACE = 0x13746;
        constexpr RE::TESFormID PLAYER_BASE = 0x7;
        constexpr RE::TESFormID PLAYER_REF = 0x14;
        constexpr std::uint32_t ATTACH_PARENTS = 'APPA';

        using Check = std::optional<std::string>;

        bool same(const char* a_left, const char* a_right)
        {
            return a_left && a_right && std::strcmp(a_left, a_right) == 0;
        }

        std::string text(const char* a_text)
        {
            return a_text ? a_text : "null";
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject* a_object)
        {
            if (!a_object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f;
            position.y += std::cos(heading) * 150.0f;
            const auto handle = game::placeInWorld(*a_object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        /**
         * One flag setter: sets the bit to the other state and back, read through formFlags each time; no other bit
         * may move.
         */
        template <class F>
        Check flipFlag(RE::TESForm& a_form, const char* a_name, std::uint32_t a_bit, F a_set)
        {
            const std::uint32_t mask = 1u << a_bit;
            const auto before = a_form.GetFormFlags();
            const bool was = (before & mask) != 0;
            a_set(!was);
            const auto flipped = a_form.GetFormFlags();
            a_set(was);
            const auto back = a_form.GetFormFlags();
            if (((flipped & mask) != 0) == was || (flipped & ~mask) != (before & ~mask) || back != before) {
                return std::format("{}: formFlags {:08X} -> {:08X} -> {:08X} for bit {}", a_name, before, flipped, back, a_bit);
            }
            return std::nullopt;
        }

        /**
         * TESForm on the placed toolbox: the five flag setters, InitItem on an initialized form (no change).
         */
        Check checkFlags(RE::TESObjectREFR& a_ref)
        {
            if (auto bad = flipFlag(a_ref, "SetMaster", 0, [&](bool a_set) {
                    a_ref.SetMaster(a_set);
                })) {
                return bad;
            }
            if (auto bad = flipFlag(a_ref, "SetPersistentFlag", 10, [&](bool a_set) {
                    a_ref.SetPersistentFlag(a_set);
                })) {
                return bad;
            }
            if (auto bad = flipFlag(a_ref, "SetEmpty", 13, [&](bool a_set) {
                    a_ref.SetEmpty(a_set);
                })) {
                return bad;
            }
            if (auto bad = flipFlag(a_ref, "SetResetDestruct", 13, [&](bool a_set) {
                    a_ref.SetResetDestruct(a_set);
                })) {
                return bad;
            }
            if (auto bad = flipFlag(a_ref, "SetVATSTargetOverride", 26, [&](bool a_set) {
                    a_ref.SetVATSTargetOverride(a_set);
                })) {
                return bad;
            }
            const auto flags = a_ref.GetFormFlags();
            a_ref.InitItem();
            if (!a_ref.IsInitialized() || a_ref.GetFormFlags() != flags) {
                return std::format("InitItem changed an initialized reference's formFlags {:08X} -> {:08X}", flags, a_ref.GetFormFlags());
            }
            return std::nullopt;
        }

        /**
         * TESForm's static helpers: GetFormTypeByNumericID, the unloaded-ID set (an ID no form has, reserved and
         * released), ChunkIDToString; GetOwnerMaster against GetFile(0); GetHiResFirstPerson on every weapon.
         */
        Check checkFormHelpers(Context& ctx, RE::TESDataHandler& a_data, RE::TESForm& a_base)
        {
            using RE::ENUM_FORM_ID;
            if (RE::TESForm::GetFormTypeByNumericID(PLAYER_REF) != ENUM_FORM_ID::kACHR || RE::TESForm::GetFormTypeByNumericID(PLAYER_BASE) != ENUM_FORM_ID::kNPC_ ||
                RE::TESForm::GetFormTypeByNumericID(TOOLBOX) != a_base.GetFormType()) {
                return "GetFormTypeByNumericID isn't the forms' own type";
            }

            RE::TESFormID id = 0x00FFFF00;
            while (id < 0x00FFFFFF && (RE::TESForm::GetFormByNumericID(id) || RE::TESForm::IsUnloadedFormID(id))) {
                ++id;
            }
            RE::TESForm::ReserveUnloadedFormID(id);
            const bool reserved = RE::TESForm::IsUnloadedFormID(id);
            RE::TESForm::ReleaseUnloadedFormID(id);
            const bool released = !RE::TESForm::IsUnloadedFormID(id);
            ctx.note("unloaded ID", std::format("{:08X}: reserved {}, released {}", id, reserved, released));
            if (!reserved || !released) {
                return "Reserve/ReleaseUnloadedFormID didn't add and remove the ID IsUnloadedFormID looks up";
            }

            char chunk[8] = "xxxxxxx";
            const auto edid = static_cast<RE::CHUNK_ID>(0x44494445); // 'E' 'D' 'I' 'D', low byte first
            RE::TESForm::ChunkIDToString(edid, chunk, sizeof(chunk));
            char four[4] = { 'a', 'b', 'c', 'd' };
            RE::TESForm::ChunkIDToString(edid, four, sizeof(four));
            if (std::strcmp(chunk, "EDID") != 0 || std::memcmp(four, "abcd", 4) != 0) {
                return std::format("ChunkIDToString wrote '{}' (or touched a 4-byte buffer)", chunk);
            }

            auto* master = a_base.GetOwnerMaster();
            ctx.note("toolbox owner", master ? std::string(master->GetFilename()) : "null");
            if (!master || master != a_base.GetFile(0)) {
                return "GetOwnerMaster isn't GetFile(0)";
            }

            std::uint32_t weapons = 0;
            std::uint32_t hiRes = 0;
            for (auto* weapon : a_data.GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                ++weapons;
                const bool expected = (weapon->GetFormFlags() & (1u << 30)) != 0;
                hiRes += expected ? 1 : 0;
                if (weapon->GetHiResFirstPerson() != expected) {
                    return std::format("weapon {:08X}: GetHiResFirstPerson isn't formFlags bit 30", weapon->GetFormID());
                }
            }
            ctx.note("hi-res first person", std::format("{} of {} weapons", hiRes, weapons));
            if (a_base.GetHiResFirstPerson()) {
                return "GetHiResFirstPerson is true for a container";
            }
            return std::nullopt;
        }

        /**
         * GetFormComponentFromForm with each weapon's own type: GetFormComponent('APPA') (R4, through the form's type)
         * and the weapon's attachParents member; with the type of a form that has no such component: null.
         */
        Check checkComponents(RE::TESDataHandler& a_data)
        {
            std::uint32_t found = 0;
            for (auto* weapon : a_data.GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon) {
                    continue;
                }
                auto* component = RE::TESForm::GetFormComponentFromForm(weapon, std::to_underlying(RE::ENUM_FORM_ID::kWEAP), ATTACH_PARENTS);
                if (component != weapon->GetFormComponent(ATTACH_PARENTS)) {
                    return std::format("weapon {:08X}: GetFormComponentFromForm isn't GetFormComponent", weapon->GetFormID());
                }
                if (component) {
                    if (component != static_cast<RE::BaseFormComponent*>(&weapon->attachParents)) {
                        return std::format("weapon {:08X}: GetFormComponentFromForm('APPA') isn't attachParents", weapon->GetFormID());
                    }
                    ++found;
                }
            }
            if (found == 0) {
                return "no weapon has an 'APPA' component";
            }
            auto* pistol = RE::TESForm::GetFormByID(PISTOL);
            if (RE::TESForm::GetFormComponentFromForm(pistol, std::to_underlying(RE::ENUM_FORM_ID::kGLOB), ATTACH_PARENTS)) {
                return "GetFormComponentFromForm found 'APPA' for a global's type";
            }
            return std::nullopt;
        }

        /**
         * TESBoundObject's corners against boundData; TESModel's length and distant name against the pistol's model.
         */
        Check checkModels(Context& ctx, RE::TESObjectWEAP& a_pistol)
        {
            const auto& bound = a_pistol.boundData;
            const auto min = a_pistol.GetBoundMin();
            const auto max = a_pistol.GetBoundMax();
            if (!common::fEqual(min.x, bound.boundMin.x) || !common::fEqual(min.y, bound.boundMin.y) || !common::fEqual(min.z, bound.boundMin.z) ||
                !common::fEqual(max.x, bound.boundMax.x) || !common::fEqual(max.y, bound.boundMax.y) || !common::fEqual(max.z, bound.boundMax.z)) {
                return std::format("GetBoundMin/Max ({}, {}, {}) / ({}, {}, {}) aren't boundData", min.x, min.y, min.z, max.x, max.y, max.z);
            }

            const RE::TESModel& model = a_pistol;
            const std::string path = text(model.GetModel());
            ctx.note("pistol model", path);
            if (RE::TESModel::GetModelLength(&a_pistol) != path.size() || path.empty()) {
                return std::format("GetModelLength {} isn't the model path's length {}", RE::TESModel::GetModelLength(&a_pistol), path.size());
            }
            char distant[0x104] = {};
            RE::TESModel::GetDistantModelName(distant, &a_pistol);
            const auto dot = path.rfind('.');
            const std::string expected = (dot == std::string::npos ? path : path.substr(0, dot)) + "_far.NIF";
            if (expected != distant) {
                return std::format("GetDistantModelName gave '{}', not '{}'", distant, expected);
            }
            return std::nullopt;
        }

        /**
         * TESBipedModelForm's statics on the first armor with a world model, without a ref (the male entries) and
         * with the player; CalcFemaleFilename on two names.
         */
        Check checkBiped(Context& ctx, RE::TESDataHandler& a_data, RE::TESObjectWEAP& a_pistol)
        {
            RE::TESObjectARMO* armor = nullptr;
            for (auto* candidate : a_data.GetFormArray<RE::TESObjectARMO>()) {
                const RE::TESBipedModelForm* biped = candidate;
                if (candidate && biped->worldModel[0].GetModel() && *biped->worldModel[0].GetModel()) {
                    armor = candidate;
                    break;
                }
            }
            if (!armor) {
                return "no armor with a world model";
            }
            RE::TESBipedModelForm* biped = armor;
            if (RE::TESBipedModelForm::GetFormAsBipedModel(armor) != biped || RE::TESBipedModelForm::GetFormAsBipedModel(&a_pistol) ||
                RE::TESBipedModelForm::GetFormAsBipedModel(nullptr)) {
                return "GetFormAsBipedModel isn't the armor's TESBipedModelForm (and null for a weapon or null)";
            }
            const char* world = RE::TESBipedModelForm::GetWorldModel(armor, nullptr);
            const char* icon = RE::TESBipedModelForm::GetIcon(armor, nullptr);
            const char* message = RE::TESBipedModelForm::GetMessageIcon(armor, nullptr);
            ctx.note("armor", std::format("{:08X}: world '{}', icon '{}', message icon '{}'", armor->GetFormID(), text(world), text(icon), text(message)));
            if (!same(world, biped->worldModel[0].GetModel()) || !same(icon, biped->inventoryIcon[0].textureName.c_str()) ||
                !same(message, biped->messageIcon[0].GetMessageIconTextureName().c_str())) {
                return "GetWorldModel / GetIcon / GetMessageIcon without a ref aren't the male entries";
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const char* playerWorld = RE::TESBipedModelForm::GetWorldModel(armor, player);
            ctx.note("armor for the player", text(playerWorld));
            if (!same(playerWorld, biped->worldModel[0].GetModel()) && !same(playerWorld, biped->worldModel[1].GetModel())) {
                return "GetWorldModel for the player is neither world model";
            }
            if (RE::TESBipedModelForm::GetWorldModel(&a_pistol, nullptr)) {
                return "GetWorldModel gave a path for a weapon";
            }

            RE::BSStringT<char> female;
            RE::TESBipedModelForm::CalcFemaleFilename("Armor\\Suit\\M\\Suit.nif", female);
            RE::BSStringT<char> none;
            RE::TESBipedModelForm::CalcFemaleFilename("Armor\\Suit\\Suit.nif", none);
            if (!same(female.c_str(), "Armor\\Suit\\F\\Suit.nif") || !none.empty()) {
                return std::format("CalcFemaleFilename gave '{}' and '{}'", text(female.c_str()), text(none.c_str()));
            }
            return std::nullopt;
        }

        /**
         * TESFullName::CompareComponent, TESDescription::LoadDescriptionFromFile against GetDescription
         * (tested), BGSSkinForm's statics against formSkin, TESRace::QCanUseMeleeWeapons against validEquipTypes.
         */
        Check checkComponentsOfForms(Context& ctx, RE::TESDataHandler& a_data, RE::TESObjectWEAP& a_pistol)
        {
            RE::TESFullName& name = a_pistol;
            RE::TESObjectWEAP* other = nullptr;
            for (auto* weapon : a_data.GetFormArray<RE::TESObjectWEAP>()) {
                const RE::TESFullName* otherName = weapon;
                if (weapon && weapon != &a_pistol && otherName->GetFullName() && std::strcmp(otherName->GetFullName(), name.GetFullName()) != 0) {
                    other = weapon;
                    break;
                }
            }
            if (!other) {
                return "no weapon with another name";
            }
            RE::TESDescription& pistolDescription = a_pistol;
            // the engine casts the other component's complete object to TESFullName: the pistol's own description gives
            // the pistol's name (false), another weapon's its name (true)
            RE::TESDescription& otherDescription = *other;
            if (name.CompareComponent(&name) || !name.CompareComponent(static_cast<RE::TESFullName*>(other)) || name.CompareComponent(&pistolDescription) ||
                !name.CompareComponent(&otherDescription)) {
                return "CompareComponent isn't false for the same name (or the same form's other component) and true for another form's";
            }

            bool described = false;
            for (auto* book : a_data.GetFormArray<RE::TESObjectBOOK>()) {
                if (!book) {
                    continue;
                }
                RE::TESDescription& description = *book;
                RE::BSStringT<char> formatted;
                description.GetDescription(formatted, book);
                if (formatted.empty()) {
                    continue;
                }
                RE::BSStringT<char> raw;
                description.LoadDescriptionFromFile(raw, book);
                const std::string_view rawText = raw;
                const std::string_view formattedText = formatted;
                ctx.note("description", std::format("book {:08X}: {} characters raw, {} formatted", book->GetFormID(), rawText.size(), formattedText.size()));
                if (rawText.empty() || (formattedText.find('<') == std::string_view::npos && rawText.find('<') == std::string_view::npos && rawText != formattedText)) {
                    return std::format("book {:08X}: LoadDescriptionFromFile's text isn't GetDescription's", book->GetFormID());
                }
                described = true;
                break;
            }
            if (!described) {
                return "no book with a description";
            }

            auto* npc = RE::TESForm::GetFormByID<RE::TESNPC>(PLAYER_BASE);
            auto* race = RE::TESForm::GetFormByID<RE::TESRace>(HUMAN_RACE);
            if (!npc || !race) {
                return "no player base or human race";
            }
            const RE::BGSSkinForm& npcSkin = *npc;
            const RE::BGSSkinForm& raceSkin = *race;
            const char* skinID = RE::BGSSkinForm::GetFormSkinEditorID(npc);
            ctx.note("skins",
                std::format("player base {:08X} '{}', human race {:08X}",
                    npcSkin.formSkin ? npcSkin.formSkin->GetFormID() : 0,
                    text(skinID),
                    raceSkin.formSkin ? raceSkin.formSkin->GetFormID() : 0));
            if (RE::BGSSkinForm::QFormSkin(npc) != npcSkin.formSkin || RE::BGSSkinForm::QFormSkin(race) != raceSkin.formSkin || RE::BGSSkinForm::QFormSkin(&a_pistol) ||
                !same(skinID, npcSkin.formSkin ? npcSkin.formSkin->GetFormEditorID() : "") || !same(RE::BGSSkinForm::GetFormSkinEditorID(&a_pistol), "")) {
                return "QFormSkin / GetFormSkinEditorID aren't formSkin and its editor ID (null and \"\" for a weapon)";
            }
            std::uint32_t races = 0;
            std::uint32_t melee = 0;
            for (auto* each : a_data.GetFormArray<RE::TESRace>()) {
                if (!each) {
                    continue;
                }
                ++races;
                const bool expected = (each->validEquipTypes & 0x7E) != 0;
                melee += expected ? 1 : 0;
                if (each->QCanUseMeleeWeapons() != expected) {
                    return std::format("race {:08X}: QCanUseMeleeWeapons isn't validEquipTypes & 0x7E", each->GetFormID());
                }
            }
            ctx.note("melee races", std::format("{} of {}, human {}", melee, races, race->QCanUseMeleeWeapons()));
            return std::nullopt;
        }

        std::vector<RE::TESPackage*> packages(RE::TESAIForm& a_form)
        {
            std::vector<RE::TESPackage*> list;
            for (auto* package : a_form.aiPackList.listPackages) {
                if (package) {
                    list.push_back(package);
                }
            }
            return list;
        }

        /**
         * TESAIForm's getters against the aiData bitfields on every NPC; GetConfidenceLevel's range.
         */
        Check checkAIGetters(Context& ctx, RE::TESDataHandler& a_data)
        {
            std::uint32_t npcs = 0;
            for (auto* npc : a_data.GetFormArray<RE::TESNPC>()) {
                if (!npc) {
                    continue;
                }
                ++npcs;
                const RE::TESAIForm& ai = *npc;
                const auto& data = ai.aiData;
                if (ai.GetAggression() != data.aggression || ai.GetAssistance() != data.assistance || ai.GetEnergy() != data.energy ||
                    ai.GetNoSlowApproachAggroRadius() != (data.noSlowApproach != 0)) {
                    return std::format("NPC {:08X}: an AI getter isn't its aiData bitfield", npc->GetFormID());
                }
            }
            std::string levels;
            for (std::uint8_t level = 0; level < 5; ++level) {
                const float value = RE::TESAIForm::GetConfidenceLevel(level);
                levels += std::format("{} ", value);
                if (!std::isfinite(value)) {
                    return "GetConfidenceLevel isn't a number";
                }
            }
            ctx.note("NPCs", std::to_string(npcs));
            ctx.note("confidence levels", levels);
            if (!common::fEqual(RE::TESAIForm::GetConfidenceLevel(5), 0.0f)) {
                return "GetConfidenceLevel(5) isn't 0";
            }
            return std::nullopt;
        }

        /**
         * TESAIForm's setters (not marking changed) and package list on an NPC made by its form factory, which no game
         * structure holds: the bitfields move, CopyAIPackageList copies an NPC's packages, AddPackage appends one.
         */
        Check checkAISetters(Context& ctx, RE::TESDataHandler& a_data)
        {
            auto* factory = RE::ConcreteFormFactory<RE::TESNPC>::GetFormFactory();
            auto* made = factory ? factory->Create() : nullptr;
            if (!made) {
                return "the TESNPC factory made nothing";
            }
            RE::TESAIForm& ai = *made;
            ai.SetAggression(2, false);
            ai.SetConfidence(3, false);
            ai.SetEnergy(77, false);
            if (ai.aiData.aggression != 2 || ai.aiData.confidence != 3 || ai.aiData.energy != 77 || ai.GetAggression() != 2 || ai.GetEnergy() != 77) {
                return "SetAggression / SetConfidence / SetEnergy didn't set the aiData bitfields";
            }
            ai.SetAggression(1, false);
            if (ai.aiData.aggression != 1 || ai.aiData.confidence != 3 || ai.aiData.energy != 77) {
                return "SetAggression moved another bitfield";
            }

            RE::TESNPC* source = nullptr;
            for (auto* npc : a_data.GetFormArray<RE::TESNPC>()) {
                if (npc && packages(*npc).size() >= 2) {
                    source = npc;
                    break;
                }
            }
            if (!source) {
                return "no NPC with two packages";
            }
            const auto sourceList = packages(*source);
            ai.CopyAIPackageList(source);
            if (packages(ai) != sourceList) {
                return std::format("CopyAIPackageList gave {} packages, not NPC {:08X}'s {}", packages(ai).size(), source->GetFormID(), sourceList.size());
            }
            ai.CopyAIPackageList(source);
            if (packages(ai) != sourceList) {
                return "a second CopyAIPackageList didn't replace the list";
            }
            ai.AddPackage(sourceList.front());
            const auto added = packages(ai);
            ctx.note("packages", std::format("NPC {:08X}: {} copied, {} after AddPackage", source->GetFormID(), sourceList.size(), added.size()));
            if (added.size() != sourceList.size() + 1 || added.back() != sourceList.front()) {
                return "AddPackage didn't append the package";
            }
            ai.AddPackage(nullptr);
            if (packages(ai).size() != added.size()) {
                return "AddPackage(null) changed the list";
            }
            return std::nullopt;
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> toolbox;
        };
    }

    REBENCH_PROBE("R7", "forms-form", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "TESForm's flag setters and InitItem on a placed toolbox; GetFormTypeByNumericID, the unloaded-ID set, ChunkIDToString, "
                           "GetOwnerMaster, GetHiResFirstPerson, GetFormComponentFromForm; TESBoundObject, TESModel, TESBipedModelForm, TESFullName, "
                           "TESDescription, BGSSkinForm and TESRace helpers on the game's forms",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                if (placed.toolbox) {
                    ctx.destroyRef(placed.toolbox->GetFormID(), [&] {
                        game::deleteReference(*placed.toolbox);
                    });
                }
                placed = {};
                return a_answer;
            };
            auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
            if (ctx.step() == 0) {
                placed.toolbox = place(ctx, base);
                return placed.toolbox ? Step::next() : finish(Step::fail("the toolbox wasn't placed"));
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!data || !pistol) {
                return finish(Step::fail("no data handler or 10mm pistol"));
            }
            Check bad = checkFlags(*placed.toolbox);
            if (!bad) {
                bad = checkFormHelpers(ctx, *data, *base);
            }
            if (!bad) {
                bad = checkComponents(*data);
            }
            if (!bad) {
                bad = checkModels(ctx, *pistol);
            }
            if (!bad) {
                bad = checkBiped(ctx, *data, *pistol);
            }
            if (!bad) {
                bad = checkComponentsOfForms(ctx, *data, *pistol);
            }
            return finish(bad ? Step::fail(*bad) : Step::pass("the form helpers hold on a placed toolbox and the game's forms"));
        });

    REBENCH_PROBE("R7", "forms-ai", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = {},
            .frameBudget = 60,
            .description = "TESAIForm's getters against aiData on every NPC, GetConfidenceLevel; its setters, CopyAIPackageList and AddPackage on "
                           "an NPC made by the TESNPC form factory",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return Step::fail("no data handler");
            }
            Check bad = checkAIGetters(ctx, *data);
            if (!bad) {
                bad = checkAISetters(ctx, *data);
            }
            return bad ? Step::fail(*bad) : Step::pass("TESAIForm's getters, setters and package list hold");
        });
}

// ---- area world
namespace re_bench::probe::r7_world
{
    namespace
    {
        // the map marker static, every map marker's base object
        constexpr RE::TESFormID MAP_MARKER = 0x10;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * Why a list of map marker handles isn't only map markers (references whose base is the MapMarker static), empty
         * when it is.
         */
        template <class Array>
        std::string checkMarkers(const Array& a_markers)
        {
            for (const auto& handle : a_markers) {
                const auto ref = handle.get();
                const auto* base = ref ? ref->GetObjectReference() : nullptr;
                if (!base || base->GetFormID() != MAP_MARKER) {
                    return std::format("a listed reference {:08X} isn't a map marker", ref ? ref->GetFormID() : 0);
                }
            }
            return {};
        }

        /**
         * Flips one world flag through its C++ setter and reads it back through the engine's getter, then restores it.
         * Empty when both directions read back.
         */
        template <class Get, class Set>
        std::string flipFlag(RE::TESWorldSpace& a_world, std::string_view a_name, Get a_get, Set a_set)
        {
            const bool was = a_get(a_world);
            a_set(a_world, !was);
            const bool flipped = a_get(a_world);
            a_set(a_world, was);
            const bool restored = a_get(a_world);
            return flipped != was && restored == was ? std::string{} : std::format("{}: set {} reads {}, restored reads {}", a_name, !was, flipped, restored);
        }

        /**
         * The player's cell: its 3D and marker nodes, combined objects, lock list, map markers, the critical and queued
         * reference counts (counted up and down again) and the persistent flag (flipped and restored).
         */
        Step cellStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell || !cell->loadedData) {
                return Step::fail("the player has no loaded cell");
            }
            // Get3D: the root the cell's child nodes hang under (GetChildNode is tested)
            auto* root = cell->Get3D();
            auto* actors = cell->GetChildNode(RE::TESObjectCELL::CELLNODE::kActor);
            ctx.note("3D",
                std::format("{} ({}), actor node's parent {}", className(root), static_cast<const void*>(root), actors ? static_cast<const void*>(actors->parent) : nullptr));
            if (!root || !actors || actors->parent != root) {
                return Step::fail("Get3D isn't the parent of the cell's actor node");
            }
            auto* light = cell->LightMarkerNode();
            auto* sound = cell->SoundMarkerNode();
            ctx.note("marker nodes", std::format("light {}, sound {}", className(light), className(sound)));
            if ((light && className(light) != "NiNode") || (sound && className(sound) != "NiNode")) {
                return Step::fail("a marker node isn't a NiNode");
            }
            const bool loadedCombined = cell->HasLoadedCombinedObjects();
            const bool attachedCombined = cell->HasAttachedCombinedObjects();
            ctx.note("combined objects", std::format("loaded {}, attached {}", loadedCombined, attachedCombined));
            if (attachedCombined && !loadedCombined) {
                return Step::fail("attached combined objects that aren't loaded");
            }
            ctx.note("has lock list", std::format("{}", cell->GetHasLockList()));

            RE::BSTArray<RE::ObjectRefHandle> markers;
            cell->AddMapMarkersToList(markers);
            ctx.note("cell map markers", std::format("{}", markers.size()));
            if (auto why = checkMarkers(markers); !why.empty()) {
                return Step::fail(why);
            }

            const auto critical = cell->GetCriticalQueuedRefCount();
            cell->IncCriticalQueuedRefCount();
            const auto criticalUp = cell->GetCriticalQueuedRefCount();
            cell->DecCriticalQueuedRefCount();
            const auto queued = cell->loadedData->queuedRefCount;
            cell->IncQueuedRefCount();
            const auto queuedUp = cell->loadedData->queuedRefCount;
            cell->DecQueuedRefCount();
            ctx.note("queue counts",
                std::format("critical {} -> {} -> {}, queued {} -> {} -> {}",
                    critical,
                    criticalUp,
                    cell->GetCriticalQueuedRefCount(),
                    queued,
                    queuedUp,
                    cell->loadedData->queuedRefCount));
            if (criticalUp != critical + 1 || queuedUp != queued + 1) {
                return Step::fail("a count didn't go up by one");
            }

            const bool persistent = cell->GetPersistentCell();
            cell->SetPersistentCell(!persistent);
            const bool flipped = cell->GetPersistentCell();
            cell->SetPersistentCell(persistent);
            if (flipped == persistent || cell->GetPersistentCell() != persistent) {
                return Step::fail("SetPersistentCell didn't show in GetPersistentCell");
            }
            return Step::pass();
        }

        /**
         * The player's world: the flag setters against the engine's getters, the getters against the members, the marker,
         * door, landing-zone and perch lookups, and the portal graph detached and attached again.
         */
        Step worldStep(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* world = tes ? tes->GetWorldSpace() : nullptr;
            if (!world || !player) {
                return Step::fail("needs an exterior: the player is in an interior");
            }
            if (world != tes->worldSpace) {
                return Step::fail("TES::GetWorldSpace isn't TES::worldSpace");
            }
            using W = RE::TESWorldSpace;
            for (const auto& why : {
                     flipFlag(
                         *world,
                         "no land",
                         [](W& a) {
                             return a.GetNoLand();
                         },
                         [](W& a, bool b) {
                             a.SetNoLand(b);
                         }),
                     flipFlag(
                         *world,
                         "no grass",
                         [](W& a) {
                             return a.GetNoGrass();
                         },
                         [](W& a, bool b) {
                             a.SetNoGrass(b);
                         }),
                     flipFlag(
                         *world,
                         "no LOD water",
                         [](W& a) {
                             return a.GetNoLODWater();
                         },
                         [](W& a, bool b) {
                             a.SetNoLODWater(b);
                         }),
                     flipFlag(
                         *world,
                         "no sky",
                         [](W& a) {
                             return a.GetNoSky();
                         },
                         [](W& a, bool b) {
                             a.SetNoSky(b);
                         }),
                     flipFlag(
                         *world,
                         "can't travel from",
                         [](W& a) {
                             return a.CantTravelFrom();
                         },
                         [](W& a, bool b) {
                             a.SetCantTravelFrom(b);
                         }),
                     flipFlag(
                         *world,
                         "followers can't warp",
                         [](W& a) {
                             return a.PlayerFollowersCantWarpHere();
                         },
                         [](W& a, bool b) {
                             a.SetPlayerFollowersCantWarpHere(b);
                         }),
                     flipFlag(
                         *world,
                         "can't wait",
                         [](W& a) {
                             return a.GetCantWaitHere();
                         },
                         [](W& a, bool b) {
                             a.SetCantWaitHere(b);
                         }),
                     flipFlag(
                         *world,
                         "border region",
                         [](W& a) {
                             return a.GetHasBorderRegion();
                         },
                         [](W& a, bool b) {
                             a.SetHasBorderRegion(b);
                         }),
                 }) {
                if (!why.empty()) {
                    return Step::fail(why);
                }
            }
            if (!world->parentWorld || !world->parentUseFlags.all(W::PARENT_USE_FLAG::kLand)) {
                const float height = world->defaultLandHeight;
                world->SetDefaultLandHeight(height + 64.0f);
                const float read = world->GetDefaultLandHeight();
                world->SetDefaultLandHeight(height);
                if (!common::fEqual(read, height + 64.0f)) {
                    return Step::fail("SetDefaultLandHeight didn't show in GetDefaultLandHeight");
                }
            }

            auto* zone = world->GetEncounterZone();
            auto* location = world->GetLocation();
            auto* music = world->GetMusicType();
            auto* lodWater = world->GetLODWaterType();
            ctx.note("getters",
                std::format("zone {}, location {}, music {}, LOD water {}, hide markers {}, cells {}",
                    className(zone),
                    className(location),
                    className(music),
                    className(lodWater),
                    world->GetHideMapMarkers(),
                    world->GetCellCount()));
            if ((world->encounterZone && zone != world->encounterZone) || (world->location && location != world->location) || music != world->musicType ||
                className(lodWater) != "TESWaterForm" || world->GetCellCount() != world->cellMap.size()) {
                return Step::fail("a getter disagrees with its member");
            }
            if (location) {
                auto* own = location->GetEncounterZone(false);
                auto* inherited = location->GetEncounterZone(true);
                ctx.note("location zone", std::format("own {}, with parents {}", className(own), className(inherited)));
                if (own != location->zone || (own && inherited != own) || (inherited && className(inherited) != "BGSEncounterZone")) {
                    return Step::fail("BGSLocation::GetEncounterZone disagrees with zone");
                }
            }
            const char* texture = world->GetWorldMapTextureName();
            const auto position = player->GetPosition();
            const auto& mapName = world->GetMapNameForLocation(position);
            ctx.note("map", std::format("texture '{}', name here '{}'", texture ? texture : "null", mapName.c_str() ? mapName.c_str() : "null"));
            auto* overlapped = world->GetOverlappedMultiBoundRefs(player->GetParentCell());
            ctx.note("overlapping multibound refs", overlapped ? "a list" : "none");

            RE::BSScrapArray<RE::ObjectRefHandle> markers;
            world->BuildMapMarkerList(markers, false);
            ctx.note("world map markers", std::format("{}", markers.size()));
            if (auto why = checkMarkers(markers); !why.empty()) {
                return Step::fail(why);
            }

            RE::BSTObjectArena<RE::TESObjectREFR*> doors;
            world->BuildTeleportDoorList(doors);
            RE::BSTObjectArena<RE::TESObjectREFR*> nearby;
            constexpr float RADIUS = 20000.0f;
            world->FindTeleportDoorsForLocation(position, RADIUS, nearby);
            ctx.note("teleport doors", std::format("{} in the world, {} within {}", doors.size(), nearby.size(), RADIUS));
            for (auto* door : nearby) {
                if (!door || door->GetDistanceFromPoint(position) > RADIUS + 1.0f) {
                    return Step::fail("FindTeleportDoorsForLocation gave a door out of range");
                }
            }
            for (auto* door : doors) {
                const auto* base = door ? door->GetObjectReference() : nullptr;
                if (!base || base->GetFormType() != RE::ENUM_FORM_ID::kDOOR) {
                    return Step::fail("BuildTeleportDoorList gave a reference that isn't a door");
                }
            }

            RE::TESObjectREFR* first = nullptr;
            RE::TESObjectREFR* second = nullptr;
            world->FindClosestLandingZones(position, first, second);
            auto* onlyFirst = world->FindClosestLandingZone(position, true, false);
            auto* onlySecond = world->FindClosestLandingZone(position, false, true);
            auto* perch = world->FindClosestPerch(position);
            ctx.note("landing zones", std::format("{:08X} {:08X}, perch {:08X}", first ? first->GetFormID() : 0, second ? second->GetFormID() : 0, perch ? perch->GetFormID() : 0));
            if (onlyFirst != first || onlySecond != second) {
                return Step::fail("FindClosestLandingZone disagrees with FindClosestLandingZones");
            }

            // the portal graph's nodes leave the scene and come back (their parent is the observation)
            if (auto* multibound = world->multiboundNode.get(); multibound && multibound->parent) {
                world->DetachPortalGraph();
                const bool detached = multibound->parent == nullptr;
                world->AttachPortalGraph();
                const bool attached = multibound->parent != nullptr;
                ctx.note("portal graph", std::format("detached {}, attached again {}", detached, attached));
                if (!detached || !attached) {
                    return Step::fail("the multibound node didn't leave and rejoin the scene");
                }
            }
            return Step::pass();
        }

        /**
         * TES's buffers and transition cells, the grid's state against its members, and SelectCell on the player's place.
         */
        Step gridStep(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!tes || !player) {
                return Step::fail("no TES or player");
            }
            const auto interiorBuffer = RE::TES::GetInteriorBufferSize();
            ctx.note("buffers", std::format("interior {}, exterior {}", interiorBuffer, RE::TES::GetExteriorBufferSize()));
            if (interiorBuffer == 0) {
                return Step::fail("no interior buffer");
            }
            auto* transition = RE::TES::QTransitionCellA();
            if (!transition) {
                return Step::fail("no transition cell array");
            }
            for (auto* cell : *transition) {
                if (className(cell) != "TESObjectCELL") {
                    return Step::fail("a transition cell isn't a TESObjectCELL");
                }
            }
            ctx.note("transition cells", std::format("{}", transition->size()));
            tes->QueueReferencesForAttachedCells();

            auto* world = tes->GetWorldSpace();
            auto* grid = tes->gridCells;
            if (!world || !grid) {
                return Step::fail("needs an exterior: the player is in an interior");
            }
            bool allLoaded = grid->dimension > 0;
            for (std::uint32_t x = 0; x < grid->dimension; ++x) {
                for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                    const auto* cell = grid->GetCell(x, y);
                    allLoaded = allLoaded && cell && cell->cellState.underlying() == 4;
                }
            }
            const bool pending = !grid->queuedAttach.empty() || !grid->queuedDetach.empty();
            ctx.note("grid", std::format("all loaded {} (counted {}), pending {} (counted {})", grid->HasAllCellsLoaded(), allLoaded, grid->HasPendingAttachDetach(), pending));
            if (grid->HasAllCellsLoaded() != allLoaded || grid->HasPendingAttachDetach() != pending) {
                return Step::fail("a grid query disagrees with the grid");
            }
            // Set with the cell a place has already. Not with null: the engine hands that to ClearItem (slot 06), which
            // would unload the player's cell
            const std::uint32_t middle = grid->dimension / 2;
            auto* here = grid->GetCell(middle, middle);
            grid->Set(middle, middle, here);
            if (grid->GetCell(middle, middle) != here) {
                return Step::fail("GridCellArray::Set changed the grid");
            }

            bool created = true;
            // SelectCell moves the point it is given when it makes the cell
            RE::NiPoint3 place = player->GetPosition();
            auto* selected = RE::TESDataHandler::GetSingleton()->SelectCell(place, &created, world);
            ctx.note("select cell",
                std::format("{:08X}, created {}, player's {:08X}",
                    selected ? selected->GetFormID() : 0,
                    created,
                    player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0));
            if (selected != player->GetParentCell() || created) {
                return Step::fail("SelectCell isn't the player's cell");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("R7", "world-cell", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESObjectCELL on the player's cell: Get3D and the marker nodes, HasLoadedCombinedObjects, GetHasLockList, "
                           "AddMapMarkersToList, the queue counts up and down, SetPersistentCell flipped and restored",
        },
        cellStep);

    REBENCH_PROBE("R7", "world-space", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "TESWorldSpace on the player's world (an exterior): flag setters against the getters, getters against members, "
                           "map markers, teleport doors, landing zones, the portal graph detached and attached",
        },
        worldStep);

    REBENCH_PROBE("R7", "world-grid", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "TES's buffer sizes and transition cells, the grid's HasAllCellsLoaded/HasPendingAttachDetach/Set, "
                           "TESDataHandler::SelectCell at the player (an exterior)",
        },
        gridStep);
}

// ---- area refs
namespace re_bench::probe::r7_refs
{
    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint32_t NO_INDEX = static_cast<std::uint32_t>(-1);

        // the extra data types the engine code of these members uses
        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kAnimSounds) == 0xCF);
        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kRefWeaponSounds) == 0xD2);
        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kStartingPosition) == 0x0E);
        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kTimeLeft) == 0x27);

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject* a_object, const float a_side)
        {
            if (!a_object) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(*a_object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void remove(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
        }

        bool hasExtra(const RE::TESObjectREFR& a_ref, const RE::EXTRA_DATA_TYPE a_type)
        {
            return a_ref.extraList && a_ref.extraList->HasType(a_type);
        }

        bool samePoint(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right, const float a_epsilon = 0.01f)
        {
            return common::fEqual(a_left.x, a_right.x, a_epsilon) && common::fEqual(a_left.y, a_right.y, a_epsilon) && common::fEqual(a_left.z, a_right.z, a_epsilon);
        }

        bool sameMatrix(const RE::NiMatrix3& a_left, const RE::NiMatrix3& a_right)
        {
            for (std::size_t row = 0; row < 3; ++row) {
                for (std::size_t column = 0; column < 3; ++column) {
                    if (!common::fEqual(a_left.entry[row][column], a_right.entry[row][column], 0.001f)) {
                        return false;
                    }
                }
            }
            return true;
        }

        /**
         * The index of a_object's item in a_ref's inventory, by GetInventoryItemAt (S28, tested); -1 when it isn't there.
         */
        std::uint32_t walkedIndex(const RE::TESObjectREFR& a_ref, const RE::TESBoundObject* a_object)
        {
            for (std::uint32_t i = 0; i < 10000; ++i) {
                const auto* item = a_ref.GetInventoryItemAt(i);
                if (!item) {
                    break;
                }
                if (item->object == a_object) {
                    return i;
                }
            }
            return NO_INDEX;
        }

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box; // toolbox
            RE::NiPointer<RE::TESObjectREFR> pin; // a bobby pin in the world
            RE::NiPointer<RE::TESObjectREFR> pistol; // a 10mm pistol in the world
            RE::NiPointer<RE::TESObjectREFR> light; // the first light base, placed
            std::uint32_t waited = 0;
        };

        /**
         * The model, scale, transform, orientation, bound, primitive, space, encounter zone and starting position getters
         * on the toolbox and the pin, against the base's model, the 3D, GetOrientation (tested) and the cell.
         */
        std::optional<std::string> checkPlace(Context& ctx, Placed& a_placed)
        {
            auto& box = *a_placed.box;
            const auto* base = static_cast<const RE::TESObjectCONT*>(box.data.objectReference);
            const char* baseModel = static_cast<const RE::TESModel*>(base)->GetModel();
            const char* model = box.GetModel();
            ctx.note("model", std::format("{} ({} chars), base {}", model ? model : "null", box.GetModelLength(), baseModel ? baseModel : "null"));
            if (!model || !baseModel || std::strcmp(model, baseModel) != 0 || box.GetModelLength() != std::strlen(model)) {
                return "GetModel isn't the base's model, or GetModelLength isn't its length";
            }

            auto* object = box.Get3D();
            ctx.note("scale", std::format("{} (refScale {}, 3D local scale {})", box.GetScale(), box.refScale, object->local.scale));
            if (!common::fEqual(box.GetScale(), box.refScale / 100.0f, 0.001f) || !common::fEqual(box.GetScale(), object->local.scale, 0.001f)) {
                return "GetScale isn't refScale / 100 or the 3D's scale";
            }

            RE::NiTransform transform;
            box.GetTransform(transform);
            RE::NiMatrix3 orientation;
            box.GetOrientation(orientation);
            if (!samePoint(transform.translate, box.data.location) || !common::fEqual(transform.scale, box.GetScale(), 0.001f) || !sameMatrix(transform.rotate, orientation)) {
                return "GetTransform isn't GetOrientation, data.location and GetScale";
            }

            const auto angle = box.data.angle;
            box.data.angle.z = 1.0f;
            box.GetOrientation(orientation);
            box.data.angle = { 0.0f, 0.0f, 0.0f };
            box.SetOrientation(orientation);
            ctx.note("SetOrientation", std::format("heading 1 -> 0 -> {}", box.data.angle.z));
            const bool turned = common::fEqual(box.data.angle.z, 1.0f, 0.001f);
            box.data.angle = angle;
            if (!turned) {
                return "SetOrientation(GetOrientation at heading 1) didn't give heading 1 back";
            }

            RE::NiPoint3 center;
            box.GetBoundCenter(center);
            const auto min = box.GetBoundMin();
            const auto max = box.GetBoundMax();
            const RE::NiPoint3 middle{ (min.x + max.x) / 2.0f, (min.y + max.y) / 2.0f, (min.z + max.z) / 2.0f };
            if (!samePoint(center, middle)) {
                return "GetBoundCenter isn't the middle of GetBoundMin and GetBoundMax";
            }
            if (!hasExtra(box, RE::EXTRA_DATA_TYPE::kPrimitive) && box.IsLocationInsidePrimitive(box.data.location)) {
                return "IsLocationInsidePrimitive is true for a toolbox without a primitive";
            }

            auto* cell = box.GetParentCell();
            auto* space = box.GetSpace();
            ctx.note("space", std::format("{} (cell interior {})", className(space), cell && cell->IsInterior()));
            const RE::TESForm* expected = cell && cell->IsInterior() ? static_cast<RE::TESForm*>(cell) : box.GetWorldSpace();
            if (space != expected) {
                return "GetSpace isn't the interior cell or the worldspace";
            }
            auto* zone = box.GetEncounterZone();
            ctx.note("encounter zone", std::format("{:08X}", zone ? zone->GetFormID() : 0));
            if (cell && !hasExtra(box, RE::EXTRA_DATA_TYPE::kEncounterZone) && cell->GetEncounterZone() && zone != cell->GetEncounterZone()) {
                return "GetEncounterZone isn't the cell's";
            }

            auto& pin = *a_placed.pin;
            pin.EnsureStartingPosition();
            constexpr float unset = 1.0e9f;
            RE::NiPoint3 start{ unset, unset, unset };
            pin.GetStartingPosition(start);
            ctx.note("pin's starting position",
                std::format("{}, {}, {} (extra {}; location {}, {}, {})",
                    start.x,
                    start.y,
                    start.z,
                    hasExtra(pin, RE::EXTRA_DATA_TYPE::kStartingPosition),
                    pin.data.location.x,
                    pin.data.location.y,
                    pin.data.location.z));
            if (hasExtra(pin, RE::EXTRA_DATA_TYPE::kStartingPosition) == common::fEqual(start.x, unset)) {
                return "GetStartingPosition doesn't follow ExtraStartingPosition";
            }
            return std::nullopt;
        }

        /**
         * Health, light, radio, persistence and movement getters: the player's health against its Health actor value,
         * the pistol's set health, the light's set bias and time left, a toolbox's defaults.
         */
        std::optional<std::string> checkValues(Context& ctx, Placed& a_placed)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const float health = static_cast<const RE::ActorValueOwner&>(player).GetActorValue(*RE::ActorValue::GetSingleton()->health);
            ctx.note("player health", std::format("{} (actor value {})", player.GetHealth(), health));
            if (!common::fEqual(player.GetHealth(), health, 0.01f)) {
                return "GetHealth isn't the player's Health actor value";
            }
            auto& pistol = *a_placed.pistol;
            const float pistolHealth = pistol.GetHealth();
            // the engine stores health / the base's health (ExtraDataList::SetHealth, VR 0x87A70), and nothing for a base
            // whose health is 0, as the 10mm pistol's is
            const auto formHealth = RE::TESHealthForm::GetFormHealth(pistol.data.objectReference, nullptr);
            pistol.SetHealth(0.5f);
            ctx.note("pistol health",
                std::format("{} -> {} (health percent {}, base health {})",
                    pistolHealth,
                    pistol.GetHealth(),
                    pistol.extraList ? pistol.extraList->GetHealthPercent() : -2.0f,
                    formHealth));
            if (formHealth == 0 ? !common::fEqual(pistol.GetHealth(), pistolHealth) : !common::fEqual(pistol.GetHealth(), 0.5f, 0.001f)) {
                return "SetHealth(0.5) on the pistol didn't give GetHealth 0.5 (or left it alone for a base with no health)";
            }

            auto& box = *a_placed.box;
            ctx.note("toolbox light values",
                std::format("bias {}, near clip {}, end cap {}, time left {}, receiver volume {}",
                    box.GetShadowDepthBias(),
                    box.GetLightSpotNearClip(),
                    box.GetEndDistanceCap(),
                    box.GetTimeLeft(),
                    box.GetReceiverVolume()));
            if (!common::fEqual(box.GetShadowDepthBias(), 0.0f) || !common::fEqual(box.GetLightSpotNearClip(), 0.0f) || !common::fEqual(box.GetEndDistanceCap(), 0.0f) ||
                !common::fEqual(box.GetTimeLeft(), -1.0f) || !common::fEqual(box.GetReceiverVolume(), 0.0f)) {
                return "a toolbox has light values or a radio volume";
            }
            auto& light = *a_placed.light;
            ctx.note("light",
                std::format("{:08X}: bias {}, near clip {}, end cap {}, time left {}",
                    light.data.objectReference->GetFormID(),
                    light.GetShadowDepthBias(),
                    light.GetLightSpotNearClip(),
                    light.GetEndDistanceCap(),
                    light.GetTimeLeft()));
            light.SetShadowDepthBias(0.25f);
            light.SetTimeLeft(5.0f);
            ctx.note("light set",
                std::format("bias {}, time left {} (ExtraTimeLeft {})", light.GetShadowDepthBias(), light.GetTimeLeft(), hasExtra(light, RE::EXTRA_DATA_TYPE::kTimeLeft)));
            if (!common::fEqual(light.GetTimeLeft(), 5.0f, 0.001f) || !hasExtra(light, RE::EXTRA_DATA_TYPE::kTimeLeft)) {
                return "SetTimeLeft(5) on the light didn't give ExtraTimeLeft and GetTimeLeft 5";
            }
            if (!common::fEqual(light.GetShadowDepthBias(), 0.25f, 0.001f)) {
                return "SetShadowDepthBias(0.25) on the light didn't give GetShadowDepthBias 0.25";
            }

            ctx.note("persistence",
                std::format("player flag {} temporary {}; toolbox flag {} temporary {}",
                    player.GetPersistFlagValue(),
                    player.GetTemporarilyPersistent(),
                    box.GetPersistFlagValue(),
                    box.GetTemporarilyPersistent()));
            if (!player.GetPersistFlagValue()) {
                return "the player isn't flagged persistent";
            }
            ctx.note("dynamic", std::format("player {}, toolbox {}, pin {}", player.IsDynamic(), box.IsDynamic(), a_placed.pin->IsDynamic()));
            if (player.Get3D() && !player.IsDynamic()) {
                return "IsDynamic is false for the player with 3D";
            }
            return std::nullopt;
        }

        /**
         * The inventory, alias, dismemberment, ragdoll, light-attach, talking, stencil, embedded-weapon and sound members on
         * the toolbox (most have nothing to do there and only return) and the pistol.
         */
        std::optional<std::string> checkOthers(Context& ctx, Placed& a_placed)
        {
            auto& box = *a_placed.box;
            auto* pinBase = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
            auto* pistolBase = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);
            if (box.FindInventoryItemIndex(pinBase) != NO_INDEX && !box.inventoryList) {
                return "FindInventoryItemIndex isn't -1 without an inventory list";
            }
            if (!box.MakeInventoryChanges()) {
                return "MakeInventoryChanges made no inventory list";
            }
            box.AddReferenceItem(a_placed.pin.get(), 2);
            const auto index = box.FindInventoryItemIndex(pinBase);
            ctx.note("FindInventoryItemIndex", std::format("pin {} (walked {}), pistol {}", index, walkedIndex(box, pinBase), box.FindInventoryItemIndex(pistolBase)));
            if (index != walkedIndex(box, pinBase) || index == NO_INDEX || box.FindInventoryItemIndex(pistolBase) != NO_INDEX) {
                return "FindInventoryItemIndex isn't the pin's index, or finds the missing pistol";
            }
            box.SetItemOriginalReference(box.GetHandle(), true, pinBase);
            const auto pins = box.GetInventoryObjectCount(pinBase);
            box.InitFromContainerExtra();
            box.RemoveAllFromLeveledItem(nullptr);
            box.RemoveQuestAlias(nullptr);
            ctx.note("inventory", std::format("pins {}, after InitFromContainerExtra and the no-op calls {}", pins, box.GetInventoryObjectCount(pinBase)));
            if (box.GetInventoryObjectCount(pinBase) != pins) {
                return "InitFromContainerExtra or RemoveAllFromLeveledItem(null) changed the pins";
            }

            constexpr auto limb = static_cast<RE::BGSBodyPartDefs::LIMB_ENUM>(1);
            box.SetDismembermentAppliedTo3D(limb);
            if (box.GetDismembermentAppliedTo3D(limb) || box.GetCauseofDeath() != RE::BGSBodyPartDefs::CAUSE_OF_DEATH::kCauseOfDeathNone) {
                return "a toolbox without dismembered limbs has a dismemberment or a cause of death";
            }
            box.SaveRagDollData();
            ctx.note("SaveRagDollData", std::format("ExtraRagDollData {}", hasExtra(box, RE::EXTRA_DATA_TYPE::kRagdollData)));
            const bool attach = RE::TESObjectREFR::ShouldAttachLightsFor3D(box.Get3D());
            ctx.note("ShouldAttachLightsFor3D", std::format("{}", attach));
            if (!attach) {
                return "ShouldAttachLightsFor3D is false for a toolbox's 3D in the player's cell";
            }
            box.TalkingSequenceStart();
            box.TalkingSequenceUpdate();
            box.TalkingSequenceStop();
            box.UpdateReference3DStencilRef();
            box.DetachEmbeddedWeapon(RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL));

            box.StartSavedAnimSounds();
            const RE::BSFixedString key("REBenchR7");
            box.AddAnimSound(key, RE::BSFixedString(""), 0);
            const bool added = hasExtra(box, RE::EXTRA_DATA_TYPE::kAnimSounds);
            box.RemoveAnimSound(key);
            ctx.note("anim sounds", std::format("ExtraAnimSounds after add {}, after remove {}", added, hasExtra(box, RE::EXTRA_DATA_TYPE::kAnimSounds)));
            if (!added || hasExtra(box, RE::EXTRA_DATA_TYPE::kAnimSounds)) {
                return "ExtraAnimSounds doesn't follow AddAnimSound / RemoveAnimSound";
            }

            auto& pistol = *a_placed.pistol;
            pistol.PlayWeaponFireSounds();
            ctx.note("PlayWeaponFireSounds", std::format("ExtraRefWeaponSounds {}", hasExtra(pistol, RE::EXTRA_DATA_TYPE::kRefWeaponSounds)));
            if (!hasExtra(pistol, RE::EXTRA_DATA_TYPE::kRefWeaponSounds)) {
                return "PlayWeaponFireSounds left the pistol without ExtraRefWeaponSounds";
            }
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R7", "refs-members", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "TESObjectREFR on a placed toolbox, bobby pin, pistol and light: model, scale, transform, orientation, bound, "
                           "space, encounter zone, starting position, health, light values, persistence, inventory index, anim sounds, "
                           "weapon sounds and the calls that only return on a toolbox",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, placed.box);
                remove(ctx, placed.pin);
                remove(ctx, placed.pistol);
                remove(ctx, placed.light);
                placed = {};
                return a_answer;
            };
            if (ctx.step() == 0) {
                auto& lights = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>();
                if (lights.empty()) {
                    return Step::fail("no light base form");
                }
                placed.box = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX), -60.0f);
                placed.pin = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN), 0.0f);
                placed.pistol = place(ctx, RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL), 60.0f);
                placed.light = place(ctx, lights[0], 120.0f);
                const bool all = placed.box && placed.pin && placed.pistol && placed.light;
                return all ? Step::next() : finish(Step::fail("the references weren't placed"));
            }
            if (!placed.box->Get3D() || !placed.pin->Get3D() || !placed.pistol->Get3D()) {
                return ++placed.waited > 200 ? finish(Step::fail("no 3D after 200 frames")) : Step::next();
            }
            auto error = checkPlace(ctx, placed);
            error = error ? error : checkValues(ctx, placed);
            error = error ? error : checkOthers(ctx, placed);
            return finish(error ? Step::fail(*error) : Step::pass("getters, setters and no-op calls as expected"));
        });

    namespace
    {
        /**
         * The first missile base form without an explosion, else any missile; null when the game has none.
         */
        RE::BGSProjectile* missileBase()
        {
            RE::BGSProjectile* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (base && (base->data.flags & 0x7F0000) == 0x010000) {
                    if (!base->data.explosionType) {
                        return base;
                    }
                    found = found ? found : base;
                }
            }
            return found;
        }

        /**
         * A missile far above the player, flying up, as S1's projectile probe launches them.
         */
        RE::ProjectileHandle launchMissile(RE::BGSProjectile* a_base)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::ProjectileLaunchData data;
            data.origin = { player->data.location.x + 1500.0f, player->data.location.y, player->data.location.z + 3000.0f };
            data.projectileBase = a_base;
            data.shooter = player;
            data.fromWeapon.object = pistol;
            data.fromAmmo = pistol->weaponData.ammo;
            data.equipIndex.index = 0;
            data.xAngle = -std::numbers::pi_v<float> / 2.0f;
            data.parentCell = player->GetParentCell();
            data.useOrigin = true;
            return RE::Projectile::Launch(data);
        }
    }

    REBENCH_PROBE("R7", "refs-projectile", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "Projectile::HavokDetached and MissileProjectile::ProcessImpale (no impact: it returns) on a missile launched "
                           "high above the player, then killed",
        },
        [](Context& ctx) -> Step {
            struct Shot
            {
                RE::ProjectileHandle handle;
                int launches = 0;
            };
            auto& shot = ctx.state<Shot>();
            if (ctx.step() == 0) {
                auto* base = missileBase();
                if (!base || !RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                    return Step::fail("no missile base form or no 10mm pistol");
                }
                shot.handle = launchMissile(base);
                ++shot.launches;
                return Step::next();
            }
            auto projectile = shot.handle.get();
            if (!projectile) {
                if (shot.launches >= 10) {
                    return Step::fail("the missile never lived long enough");
                }
                shot.handle = launchMissile(missileBase());
                ++shot.launches;
                return Step::next();
            }
            if (!projectile->Get3D()) {
                return ctx.step() < 300 ? Step::next() : Step::fail("the missile has no 3D after 300 frames");
            }
            if (className(projectile.get()) != "MissileProjectile") {
                return Step::fail(std::format("the projectile is a {}", className(projectile.get())));
            }
            auto& missile = static_cast<RE::MissileProjectile&>(*projectile);
            ctx.note("HavokDetached", std::format("{} (impacts {})", missile.HavokDetached(), missile.impacts.size()));
            if (missile.impacts.empty()) {
                missile.ProcessImpale();
            }
            projectile->Kill();
            return Step::pass("HavokDetached and ProcessImpale ran on a flying missile");
        });
}

// ---- area navmesh
namespace re_bench::probe::r7_navmesh
{
    namespace
    {
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;

        bool isNear(const float a_left, const float a_right, const float a_epsilon)
        {
            return common::fEqual(a_left, a_right, a_epsilon);
        }

        bool samePoint(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right, const float a_epsilon = 0.01f)
        {
            return isNear(a_left.x, a_right.x, a_epsilon) && isNear(a_left.y, a_right.y, a_epsilon) && isNear(a_left.z, a_right.z, a_epsilon);
        }

        const RE::NiPoint3& corner(const RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle, const std::int32_t a_corner)
        {
            return a_navmesh.vertices[a_navmesh.triangles[a_triangle].vertices[a_corner]].location;
        }

        /**
         * The height of the plane through a_0, a_1, a_2 at a_point's x and y.
         */
        float planeZ(const RE::NiPoint3& a_0, const RE::NiPoint3& a_1, const RE::NiPoint3& a_2, const RE::NiPoint3& a_point)
        {
            const RE::NiPoint3 u{ a_1.x - a_0.x, a_1.y - a_0.y, a_1.z - a_0.z };
            const RE::NiPoint3 v{ a_2.x - a_0.x, a_2.y - a_0.y, a_2.z - a_0.z };
            const RE::NiPoint3 n{ u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x };
            return std::abs(n.z) < 0.0001f ? a_0.z : a_0.z - (n.x * (a_point.x - a_0.x) + n.y * (a_point.y - a_0.y)) / n.z;
        }

        float distance2D(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right)
        {
            return std::hypot(a_left.x - a_right.x, a_left.y - a_right.y);
        }

        /**
         * The extraEdgeInfo index of a_triangle's edge a_edge, -1 when the edge has none (its flag bit is clear).
         */
        std::int32_t extraInfoIndex(const RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle, const std::int32_t a_edge)
        {
            const auto& triangle = a_navmesh.triangles[a_triangle];
            return (triangle.triangleFlags & (1u << a_edge)) != 0 ? triangle.triangles[a_edge] : -1;
        }

        /**
         * The navmesh and triangle under the player, through BSPathing's default filter; an error when there is none. A
         * location resolves only with its pathing cell (SetLocationAndCell fills its navmeshes): BuildRequest's goal for
         * the player's own position carries the player's, as R4/extra-navmesh takes it.
         */
        std::string resolveAtPlayer(RE::BSPathingLocation& a_location, RE::BSNavmesh*& a_navmesh)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                return "BuildRequest gave the player's own position no pathing cell";
            }
            a_location.SetLocationAndCell(position, cell);
            if (!a_location.ResolveNavMeshInfo()) {
                return "no navmesh under the player: run it in an exterior (coc SanctuaryExt)";
            }
            a_navmesh = a_location.GetNavMesh();
            if (!a_navmesh || a_location.triangle == NO_TRIANGLE || a_location.triangle >= a_navmesh->triangles.size()) {
                return "ResolveNavMeshInfo is true without a loaded navmesh and a triangle";
            }
            return "";
        }

        /**
         * The triangle's own data: GetTriangle, GetEdge, GetTriangleVertices, the circumcentre, the grid's cell count
         * and position, the bounds and the edge list against the navmesh's arrays.
         */
        std::string checkShape(Context& ctx, RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle)
        {
            const RE::BSNavmeshTriHandle handle{ a_navmesh.navmeshInfo, a_triangle };
            if (RE::BSNavmesh::GetTriangle(handle) != &a_navmesh.triangles[a_triangle]) {
                return "GetTriangle gives another triangle than triangles[index]";
            }
            const auto& corners = a_navmesh.triangles[a_triangle].vertices;
            for (std::int32_t edge = 0; edge < 3; ++edge) {
                const auto got = a_navmesh.GetEdge(a_triangle, edge);
                if (got.vertices[0] != corners[edge] || got.vertices[1] != corners[(edge + 1) % 3]) {
                    return std::format("GetEdge({}) is {}-{}, the corners are {}-{}", edge, got.vertices[0], got.vertices[1], corners[edge], corners[(edge + 1) % 3]);
                }
            }
            RE::BSNavmeshVertex* first = nullptr;
            RE::BSNavmeshVertex* second = nullptr;
            RE::BSNavmeshVertex* third = nullptr;
            a_navmesh.GetTriangleVertices(a_triangle, first, second, third);
            if (first != &a_navmesh.vertices[corners[0]] || second != &a_navmesh.vertices[corners[1]] || third != &a_navmesh.vertices[corners[2]]) {
                return "GetTriangleVertices doesn't point at the triangle's corners";
            }

            // the circumcentre is as far from each corner in x and y
            const auto center = a_navmesh.GetCircumCenter(a_triangle);
            const auto radius = distance2D(center, corner(a_navmesh, a_triangle, 0));
            for (std::int32_t i = 1; i < 3; ++i) {
                if (!isNear(distance2D(center, corner(a_navmesh, a_triangle, i)), radius, (std::max)(0.5f, radius * 0.001f))) {
                    return std::format("GetCircumCenter ({}, {}) isn't as farPoint from corner {} as from corner 0", center.x, center.y, i);
                }
            }
            RE::NiPoint3 center2D{ 1.0f, 1.0f, 1.0f };
            a_navmesh.GetCircumCenter2D(a_triangle, center2D);
            if (!isNear(center2D.x, center.x, 0.01f) || !isNear(center2D.y, center.y, 0.01f) || !isNear(center2D.z, 0.0f, 0.0001f)) {
                return "GetCircumCenter2D isn't GetCircumCenter's x and y with z 0";
            }
            const auto closest = a_navmesh.GetClosestVertex(a_triangle, a_triangle);
            ctx.note("closest vertex", std::format("({:.1f}, {:.1f}, {:.1f})", closest.x, closest.y, closest.z));

            if (a_navmesh.GetGridCellCount() != a_navmesh.meshGrid.gridSize * a_navmesh.meshGrid.gridSize) {
                return "GetGridCellCount isn't gridSize squared";
            }
            const auto& grid = a_navmesh.meshGrid;
            const auto low = grid.GetGridPosition(0, 0);
            const auto cell = grid.GetGridPosition(1, 2);
            if (!samePoint(low, grid.gridBoundsMin) ||
                !samePoint(cell, { grid.gridBoundsMin.x + grid.columnSectionLen, grid.gridBoundsMin.y + 2 * grid.rowSectionLen, grid.gridBoundsMin.z })) {
                return "GetGridPosition isn't gridBoundsMin moved by the section lengths";
            }

            // the bounds of every triangle's corners, and the edges as unordered vertex pairs
            RE::NiPoint3 low3{ 1e30f, 1e30f, 1e30f };
            RE::NiPoint3 high3{ -1e30f, -1e30f, -1e30f };
            std::set<std::pair<std::uint16_t, std::uint16_t>> edges;
            for (std::uint32_t t = 0; t < a_navmesh.triangles.size(); ++t) {
                const auto& v = a_navmesh.triangles[t].vertices;
                for (std::int32_t i = 0; i < 3; ++i) {
                    const auto& p = a_navmesh.vertices[v[i]].location;
                    low3 = { (std::min)(low3.x, p.x), (std::min)(low3.y, p.y), (std::min)(low3.z, p.z) };
                    high3 = { (std::max)(high3.x, p.x), (std::max)(high3.y, p.y), (std::max)(high3.z, p.z) };
                    edges.insert(std::minmax(v[i], v[(i + 1) % 3]));
                }
            }
            RE::NiPoint3 geometricMin;
            RE::NiPoint3 geometricMax;
            if (!a_navmesh.ComputeGeometricBounds(geometricMin, geometricMax) || !samePoint(geometricMin, low3) || !samePoint(geometricMax, high3)) {
                return "ComputeGeometricBounds isn't the box of the corners";
            }
            RE::NiPoint3 logicalMin;
            RE::NiPoint3 logicalMax;
            const bool hasLogical = a_navmesh.ComputeLogicalBounds(logicalMin, logicalMax);
            ctx.note("logical bounds",
                std::format("{} ({:.0f}, {:.0f}, {:.0f}) to ({:.0f}, {:.0f}, {:.0f})",
                    hasLogical,
                    logicalMin.x,
                    logicalMin.y,
                    logicalMin.z,
                    logicalMax.x,
                    logicalMax.y,
                    logicalMax.z));
            if (!hasLogical) {
                return "ComputeLogicalBounds is false for a navmesh with triangles";
            }
            RE::BSTArray<RE::BSNavmeshEdge> edgeList;
            a_navmesh.BuildEdgeList(&edgeList);
            if (edgeList.size() != edges.size()) {
                return std::format("BuildEdgeList gives {} edges, the triangles have {}", edgeList.size(), edges.size());
            }
            for (const auto& edge : edgeList) {
                if (!edges.contains(std::minmax(edge.vertices[0], edge.vertices[1]))) {
                    return "BuildEdgeList gives an edge no triangle has";
                }
            }

            RE::BSScrapArray<std::uint16_t> one;
            one.push_back(a_triangle);
            RE::BSScrapArray<std::uint16_t> vertices;
            a_navmesh.GetVerticesForTriangles(one, vertices);
            const std::set<std::uint16_t> cornerSet{ corners[0], corners[1], corners[2] };
            if (std::set<std::uint16_t>(vertices.begin(), vertices.end()) != cornerSet || vertices.size() != cornerSet.size()) {
                return "GetVerticesForTriangles isn't the triangle's corners, each once";
            }
            // every triangle with extra edge info, as one list
            RE::BSScrapArray<std::uint16_t> withInfo;
            std::set<std::uint16_t> infos;
            for (std::uint16_t t = 0; t < a_navmesh.triangles.size() && withInfo.size() < 64; ++t) {
                bool any = false;
                for (std::int32_t edge = 0; edge < 3; ++edge) {
                    if (const auto index = extraInfoIndex(a_navmesh, t, edge); index >= 0 && static_cast<std::uint32_t>(index) < a_navmesh.extraEdgeInfo.size()) {
                        infos.insert(static_cast<std::uint16_t>(index));
                        any = true;
                    }
                }
                if (any) {
                    withInfo.push_back(t);
                }
            }
            RE::BSScrapArray<std::uint16_t> gotInfos;
            a_navmesh.GetExtraEdgeInfoForTriangles(withInfo, gotInfos);
            if (std::set<std::uint16_t>(gotInfos.begin(), gotInfos.end()) != infos) {
                return std::format("GetExtraEdgeInfoForTriangles gives {} entries for {} triangles, their edges use {}", gotInfos.size(), withInfo.size(), infos.size());
            }
            return "";
        }

        /**
         * The heights and the searches at the player's point: ComputeNavMeshZForLocation (both) on a triangle's plane,
         * IsPointInsideNavmesh as FindTriangleForLocation, the random points on the navmesh, and the edge crossings.
         */
        std::string checkSearches(Context& ctx, RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle, const RE::NiPoint3& a_point)
        {
            auto& filter = RE::BSPathing::GetSingleton()->defaultFilter;
            if (a_navmesh.IsPointInsideNavmesh(a_point) != (a_navmesh.FindTriangleForLocation(a_point) != NO_TRIANGLE)) {
                return "IsPointInsideNavmesh disagrees with FindTriangleForLocation";
            }
            const RE::NiPoint3 above{ a_point.x, a_point.y, a_point.z + 100000.0f };
            if (a_navmesh.IsPointInsideNavmesh(above)) {
                return "IsPointInsideNavmesh is true 100000 above the player";
            }
            float z = 0.0f;
            if (!a_navmesh.ComputeNavMeshZForLocation(a_point, filter, z)) {
                return "ComputeNavMeshZForLocation(filter) finds no height where ResolveNavMeshInfo found a triangle";
            }
            // the height is the plane of some triangle of the grid cell that the point is over
            const RE::BSTArray<std::uint16_t>* cellTriangles = nullptr;
            a_navmesh.meshGrid.GetTriangleData(a_point, cellTriangles);
            bool onAPlane = false;
            for (std::uint32_t i = 0; cellTriangles && i < cellTriangles->size() && !onAPlane; ++i) {
                const auto t = (*cellTriangles)[i];
                onAPlane = isNear(planeZ(corner(a_navmesh, t, 0), corner(a_navmesh, t, 1), corner(a_navmesh, t, 2), a_point), z, 1.0f);
            }
            if (!onAPlane) {
                return std::format("ComputeNavMeshZForLocation's {} is on no plane of the cell's triangles", z);
            }
            float deltaZ = 0.0f;
            if (!a_navmesh.ComputeNavMeshZForLocation(a_point, filter.maxAbove, filter.maxBelow, deltaZ) || !isNear(deltaZ, z, 0.01f)) {
                return std::format("ComputeNavMeshZForLocation(above, below) gives {}, the filter overload {}", deltaZ, z);
            }

            const auto moved = a_navmesh.MoveAwayFromEdge(a_point, 16.0f);
            ctx.note("moved away from edge", std::format("{:.1f} away", distance2D(moved, a_point)));
            RE::NiPoint3 random;
            if (a_navmesh.FindRandomPointWithinRadius(a_point, 256.0f, &random)) {
                if (a_navmesh.FindTriangleForLocation(random) == NO_TRIANGLE || distance2D(random, a_point) > 256.0f + 64.0f) {
                    return "FindRandomPointWithinRadius gives a point off the navmesh or out of reach";
                }
            } else {
                ctx.note("within radius", "every try missed");
            }
            if (a_navmesh.FindRandomPointAroundRadius(a_point, 256.0f, &random)) {
                if (a_navmesh.FindTriangleForLocation(random) == NO_TRIANGLE || distance2D(random, a_point) > 256.0f + 64.0f) {
                    return "FindRandomPointAroundRadius gives a point off the navmesh or out of reach";
                }
            } else {
                ctx.note("around radius", "every try missed");
            }

            // a segment from the triangle's centre farPoint out leaves it through one edge, the crossing on that edge
            const auto& c0 = corner(a_navmesh, a_triangle, 0);
            const auto& c1 = corner(a_navmesh, a_triangle, 1);
            const auto& c2 = corner(a_navmesh, a_triangle, 2);
            const RE::NiPoint3 centre{ (c0.x + c1.x + c2.x) / 3, (c0.y + c1.y + c2.y) / 3, (c0.z + c1.z + c2.z) / 3 };
            const RE::NiPoint3 farPoint{ centre.x + 50000.0f, centre.y + 30000.0f, centre.z };
            const RE::NiPoint2 start{ centre.x, centre.y };
            const RE::NiPoint2 end{ farPoint.x, farPoint.y };
            RE::NiPoint2 crossing;
            const auto edge = a_navmesh.FindInterectingEdge(a_triangle, -1, start, end, &crossing);
            if (edge < 0 || edge > 2) {
                return std::format("FindInterectingEdge gives edge {} for a segment that leaves the triangle", edge);
            }
            const auto& a = corner(a_navmesh, a_triangle, edge);
            const auto& b = corner(a_navmesh, a_triangle, (edge + 1) % 3);
            const float cross = (b.x - a.x) * (crossing.y - a.y) - (b.y - a.y) * (crossing.x - a.x);
            if (std::abs(cross) / (std::max)(1.0f, std::hypot(b.x - a.x, b.y - a.y)) > 1.0f) {
                return "FindInterectingEdge's crossing is off its edge";
            }
            if (!a_navmesh.DoesSegmentCrossEdge(a_triangle, edge, start, end)) {
                return "DoesSegmentCrossEdge is false for the edge FindInterectingEdge crosses";
            }
            const auto fast = a_navmesh.FindIntersectingEdgeFast(a_triangle, -1, centre, farPoint);
            ctx.note("edges", std::format("FindInterectingEdge {}, FindIntersectingEdgeFast {}", edge, fast));
            if (fast != edge) {
                return std::format("FindIntersectingEdgeFast gives {}, FindInterectingEdge {}", fast, edge);
            }
            return "";
        }

        /**
         * The portals, doors and obstacles against the navmesh's arrays; cross-navmesh portals and obstacles only when
         * the navmesh has them.
         */
        std::string checkLinks(Context& ctx, RE::BSNavmesh& a_navmesh, const std::uint16_t a_triangle)
        {
            // the first door portal each triangle owns
            for (std::uint32_t i = 0; i < a_navmesh.doorPortals.size(); ++i) {
                const auto owner = a_navmesh.doorPortals[i].owningTriangleIndex;
                const auto index = a_navmesh.GetDoorPortalArrayIndex(owner);
                if (index < 0 || static_cast<std::uint32_t>(index) > i || a_navmesh.doorPortals[index].owningTriangleIndex != owner) {
                    return std::format("GetDoorPortalArrayIndex({}) is {}, door portal {} is the triangle's", owner, index, i);
                }
            }
            const bool ownsPortal = std::ranges::any_of(a_navmesh.doorPortals, [&](const auto& a_portal) {
                return a_portal.owningTriangleIndex == a_triangle;
            });
            if ((a_navmesh.GetDoorPortalArrayIndex(a_triangle) >= 0) != ownsPortal) {
                return "GetDoorPortalArrayIndex disagrees with doorPortals for the player's triangle";
            }

            // the navmesh's own info: what FindPortalTriangles lists, HasPortalTriangles says
            RE::BSScrapArray<std::int32_t> portalTriangles;
            const bool found = a_navmesh.FindPortalTriangles(a_navmesh.navmeshInfo, portalTriangles);
            if (found != !portalTriangles.empty() || found != a_navmesh.HasPortalTriangles(*a_navmesh.navmeshInfo)) {
                return "FindPortalTriangles and HasPortalTriangles disagree for the navmesh's own info";
            }
            // an edge portal into another navmesh: GetMatchingTri (tested) gives that navmesh, whose info both find
            bool crossChecked = false;
            for (std::uint16_t t = 0; t < a_navmesh.triangles.size() && !crossChecked; ++t) {
                for (std::int32_t edge = 0; edge < 3 && !crossChecked; ++edge) {
                    const auto index = extraInfoIndex(a_navmesh, t, edge);
                    if (index < 0 || static_cast<std::uint32_t>(index) >= a_navmesh.extraEdgeInfo.size() ||
                        a_navmesh.extraEdgeInfo[index].type != RE::EDGE_EXTRA_INFO_TYPE::kPortal) {
                        continue;
                    }
                    RE::BSTSmartPointer<RE::BSNavmesh> other;
                    std::uint16_t otherTriangle = NO_TRIANGLE;
                    if (!a_navmesh.GetMatchingTri(t, edge, other, otherTriangle) || !other || other.get() == &a_navmesh) {
                        continue;
                    }
                    RE::BSScrapArray<std::int32_t> intoOther;
                    a_navmesh.FindPortalTriangles(other->navmeshInfo, intoOther);
                    if (std::ranges::find(intoOther, static_cast<std::int32_t>(t)) == intoOther.end() || !a_navmesh.HasPortalTriangles(*other->navmeshInfo)) {
                        return std::format("triangle {}'s edge {} leads into another navmesh, but FindPortalTriangles / HasPortalTriangles don't see it", t, edge);
                    }
                    ctx.note("portal", std::format("triangle {} edge {} into navmesh {:#x}, {} portal triangles", t, edge, other->QNavmeshID(), intoOther.size()));
                    crossChecked = true;
                }
            }
            if (!crossChecked) {
                ctx.note("portal", "the navmesh has no portal into another loaded navmesh");
            }

            // closed doors: those on the player's triangle, and the nearest to the first door's triangle
            RE::BSScrapArray<RE::BSTSmartPointer<RE::BSPathingDoor>> doors;
            const bool hasDoors = a_navmesh.GetClosedDoorInfoForTriangle(a_triangle, doors);
            const bool expectDoors = std::ranges::any_of(a_navmesh.closedDoors, [&](const auto& a_door) {
                return a_door.triangleIndex == a_triangle;
            });
            if (hasDoors != expectDoors) {
                return "GetClosedDoorInfoForTriangle disagrees with closedDoors";
            }
            RE::BSTSmartPointer<RE::BSPathingDoor> door;
            RE::NiPoint3 doorCenter;
            if (a_navmesh.closedDoors.empty()) {
                const RE::NiPoint3A point{ corner(a_navmesh, a_triangle, 0).x, corner(a_navmesh, a_triangle, 0).y, corner(a_navmesh, a_triangle, 0).z };
                if (a_navmesh.GetClosedDoorClosestToPoint(point, 100000.0f, door, doorCenter)) {
                    return "GetClosedDoorClosestToPoint finds a door in a navmesh without closed doors";
                }
                ctx.note("closed doors", "none");
            } else {
                const auto doorTriangle = a_navmesh.closedDoors[0].triangleIndex;
                const auto& c0 = corner(a_navmesh, doorTriangle, 0);
                const auto& c1 = corner(a_navmesh, doorTriangle, 1);
                const auto& c2 = corner(a_navmesh, doorTriangle, 2);
                // a little under the centre: the engine wants the point below the triangle's height over it
                const RE::NiPoint3A point{ (c0.x + c1.x + c2.x) / 3, (c0.y + c1.y + c2.y) / 3, (c0.z + c1.z + c2.z) / 3 - 1.0f };
                const bool isFound = a_navmesh.GetClosedDoorClosestToPoint(point, 1000.0f, door, doorCenter);
                const bool isKnown = std::ranges::any_of(a_navmesh.closedDoors, [&](const auto& a_door) {
                    return a_door.door.get() == door.get();
                });
                if (!isFound || !isKnown || distance2D(doorCenter, { point.x, point.y, point.z }) > 1.0f) {
                    return "GetClosedDoorClosestToPoint at a closed door's triangle centre doesn't find that door";
                }
                ctx.note("closed doors", std::format("{}", a_navmesh.closedDoors.size()));
            }

            // obstacles: without undo data no obstacle has an index; with one, its triangle overlaps it. 1.10.163 lacks the function
            const bool hasUndoIndex = !REL::Module::IsF4();
            if (hasUndoIndex && a_navmesh.obstacles.empty() && a_navmesh.GetUndoDataIndexForObstacle({}) != -1) {
                return "GetUndoDataIndexForObstacle finds an index in a navmesh without obstacles";
            }
            if (a_navmesh.triangleToObstacleMap && !a_navmesh.triangleToObstacleMap->empty()) {
                const auto& [obstacleTriangle, obstacle] = *a_navmesh.triangleToObstacleMap->begin();
                const RE::NiPoint3 noPadding{};
                RE::BSTArray<std::uint16_t> heap;
                a_navmesh.GetOverlappedTriangleList(obstacle, noPadding, heap);
                RE::BSScrapArray<std::uint16_t> scrap;
                a_navmesh.GetOverlappedTriangleList(obstacle, noPadding, scrap);
                const auto index = hasUndoIndex ? a_navmesh.GetUndoDataIndexForObstacle(obstacle) : -1;
                ctx.note("obstacle",
                    std::format("triangle {}: overlapped {} / {}, overlaps itself {}, undo index {}",
                        obstacleTriangle,
                        heap.size(),
                        scrap.size(),
                        a_navmesh.IsTriangleOverlapped(obstacleTriangle, obstacle, noPadding),
                        index));
                if (heap.size() != scrap.size()) {
                    return "the two GetOverlappedTriangleList give lists of other lengths";
                }
            } else {
                ctx.note("obstacle", "the navmesh has none");
            }
            return "";
        }

        /**
         * BSPathingLocation's checks at the player against the tested bindings and the navmesh's arrays.
         */
        std::string checkLocation(Context& ctx)
        {
            RE::BSPathingLocation location;
            RE::BSNavmesh* navmesh = nullptr;
            if (auto error = resolveAtPlayer(location, navmesh); !error.empty()) {
                return error;
            }
            const auto triangle = location.triangle;
            RE::BSScrapArray<RE::BSNavmeshInfo*> infos;
            if (!location.GetNavMeshInfos(infos) || infos.size() != 1 || infos[0] != location.navMesh) {
                return "GetNavMeshInfos of a resolved location isn't its navMesh alone";
            }
            if (!location.AreAllMeshesReachable()) {
                return "AreAllMeshesReachable is false for a location with a navMesh";
            }
            float planeHeight = 0.0f;
            if (!navmesh->ComputeTriangleZForLocation(triangle, location.location, planeHeight)) {
                return "ComputeTriangleZForLocation fails on the player's triangle";
            }
            const auto offset = location.GetNavMeshHeightOffset();
            if (!isNear(offset, location.location.z - planeHeight, 0.05f)) {
                return std::format("GetNavMeshHeightOffset is {}, the point is {} over the plane", offset, location.location.z - planeHeight);
            }
            if (location.IsWaterLocation(false) != navmesh->IsWaterTriangle(triangle)) {
                return "IsWaterLocation disagrees with IsWaterTriangle";
            }
            // over its triangle, in a loaded cell: valid unless the triangle has flag 0x20
            const bool flagged = (navmesh->triangles[triangle].triangleFlags & 0x20) != 0;
            if (location.GetIsValid() == flagged) {
                return std::format("GetIsValid is {} where the player stands, the triangle's 0x20 flag {}", !flagged, flagged);
            }
            // a fresh location at the same point and pathing cell: resolving through the default filter finds the same
            // triangle
            RE::BSPathingLocation again;
            again.SetLocationAndCell(location.location, location.cell);
            again.triangle = 0;
            if (!again.ForceResolveNavMeshInfo(RE::BSPathing::GetSingleton()->defaultFilter) || again.triangle != triangle || again.navMesh != location.navMesh) {
                return "ForceResolveNavMeshInfo doesn't find the player's triangle again";
            }
            const auto traversal = navmesh->triangles[triangle].traversalFlags;
            ctx.note("traversal",
                std::format("triangle flags {:#x}: walk {}, swim {}, valid location 32 {}",
                    static_cast<std::uint8_t>(traversal),
                    location.IsTraversable(1),
                    location.IsTraversable(2),
                    location.IsValidLocation(32.0f)));
            return "";
        }

        /**
         * A grid of the probe's own: SetBoundingExtents' size rule and section lengths, GetGridPosition, Clear.
         */
        std::string checkGrid(Context& ctx)
        {
            RE::BSNavmeshGrid grid{};
            const RE::NiPoint3 low{ -1000.0f, -2000.0f, -50.0f };
            const RE::NiPoint3 high{ 3000.0f, 2000.0f, 50.0f };
            const std::array<std::pair<std::uint32_t, std::uint32_t>, 4> sizes{ { { 10, 1 }, { 100, 4 }, { 300, 8 }, { 5000, 12 } } };
            for (const auto& [count, size] : sizes) {
                grid.Clear(); // SetBoundingExtents doesn't free the cells it replaces
                grid.SetBoundingExtents(low, high, count);
                if (grid.gridSize != size || !grid.gridData || !samePoint(grid.gridBoundsMin, low) || !samePoint(grid.gridBoundsMax, high)) {
                    return std::format("SetBoundingExtents for {} triangles: grid size {} (wants {}), data {}",
                        count,
                        grid.gridSize,
                        size,
                        static_cast<const void*>(grid.gridData));
                }
                for (std::uint32_t cell = 0; cell < size * size; ++cell) {
                    if (!grid.gridData[cell].empty()) {
                        return "SetBoundingExtents leaves a cell with triangles";
                    }
                }
                const auto last = grid.GetGridPosition(size, size);
                ctx.note(std::format("grid {}", count),
                    std::format("size {}, sections {:.2f} x {:.2f}, farPoint corner ({:.1f}, {:.1f})", size, grid.columnSectionLen, grid.rowSectionLen, last.x, last.y));
                if (last.x < high.x - 1.0f || last.y < high.y - 1.0f) {
                    return "the grid's sections don't cover the bounds";
                }
            }
            grid.Clear();
            if (grid.gridData) {
                return "Clear leaves gridData";
            }
            return "";
        }

        std::string checkNavmesh(Context& ctx)
        {
            RE::BSPathingLocation location;
            RE::BSNavmesh* navmesh = nullptr;
            if (auto error = resolveAtPlayer(location, navmesh); !error.empty()) {
                return error;
            }
            ctx.note("navmesh",
                std::format("{:#x}: {} triangles, {} vertices, triangle {}", navmesh->QNavmeshID(), navmesh->triangles.size(), navmesh->vertices.size(), location.triangle));
            if (auto error = checkShape(ctx, *navmesh, location.triangle); !error.empty()) {
                return error;
            }
            if (auto error = checkSearches(ctx, *navmesh, location.triangle, location.location); !error.empty()) {
                return error;
            }
            return checkLinks(ctx, *navmesh, location.triangle);
        }
    }

    REBENCH_PROBE("R7", "navmesh-queries", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "The navmesh under the player: triangle, edge, corner, bounds, edge-list and grid queries against its arrays; heights on a triangle's plane; random "
                           "points on the navmesh; edge crossings on their edge; portals, doors and obstacles against their arrays",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkNavmesh(ctx);
            return wrong.empty() ? Step::pass("the queries agree with the navmesh's arrays") : Step::fail(wrong);
        });

    REBENCH_PROBE("R7", "navmesh-location", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "A pathing location at the player: its navmesh infos, height over the plane, water and validity against the tested bindings; a forced "
                           "resolve finds the same triangle",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkLocation(ctx);
            return wrong.empty() ? Step::pass("the location's checks agree") : Step::fail(wrong);
        });

    REBENCH_PROBE("R7", "navmesh-grid", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "A BSNavmeshGrid of the probe's own: SetBoundingExtents' grid size for 10 to 5000 triangles, empty cells, sections covering the bounds; "
                           "GetGridPosition; Clear frees the cells",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkGrid(ctx);
            return wrong.empty() ? Step::pass("the grid is laid out as the engine's rule says") : Step::fail(wrong);
        });
}

// ---- area quest
namespace re_bench::probe::r7_quest
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * A stage item's journal text as the tested bindings make it: GetJournalTextForStageItem, then ParseString with
         * the instance's aliases.
         */
        std::string journalText(RE::TESQuest& a_quest, const std::uint16_t a_stage, const std::uint8_t a_item, const std::uint32_t a_instanceID)
        {
            RE::BSStringT<char> text;
            a_quest.GetJournalTextForStageItem(text, a_stage, a_item);
            RE::BGSQuestInstanceText::ParseString(&text, &a_quest, a_instanceID);
            return text.c_str() ? std::string(text.c_str()) : std::string();
        }

        std::string str(const RE::BSStringT<char>& a_text)
        {
            return a_text.c_str() ? std::string(a_text.c_str()) : std::string();
        }

        RE::BGSQuestInstanceText* currentInstance(const RE::TESQuest& a_quest)
        {
            for (auto* instance : a_quest.instanceData) {
                if (instance && instance->id == a_quest.currentInstanceID) {
                    return instance;
                }
            }
            return nullptr;
        }

        /**
         * The journal checks over every quest; see the probe's comment.
         */
        Step questJournal(Context& ctx)
        {
            std::uint32_t quests = 0, stagesWithEntry = 0, textStages = 0, instances = 0, xp = 0;
            RE::TESQuest* sample = nullptr;
            std::uint16_t sampleStage = 0;
            std::uint8_t sampleItem = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                ++quests;
                const auto* global = quest->questCompleteXPGlobal;
                if (!common::fEqual(quest->QCompletionXP(), global ? global->GetValue() : 0.0f)) {
                    return Step::fail(std::format("{:08X}: QCompletionXP {} isn't its global's value", quest->GetFormID(), quest->QCompletionXP()));
                }
                xp += global != nullptr;
                bool anyStage = false;
                for (auto* stage : quest->stages) {
                    if (!stage) {
                        continue;
                    }
                    bool text = false;
                    for (const auto* item : stage->items) {
                        RE::BSStringT<char> entry;
                        quest->GetJournalTextForStageItem(entry, stage->data.index, item->index);
                        if (!entry.empty()) {
                            text = true;
                            if (!sample && !quest->instanceData.empty()) {
                                sample = quest;
                                sampleStage = stage->data.index;
                                sampleItem = item->index;
                            }
                        }
                    }
                    const bool has = stage->HasJournalEntry();
                    if (text && !has) {
                        return Step::fail(std::format("{:08X} stage {}: an item has log text, HasJournalEntry says none", quest->GetFormID(), stage->data.index));
                    }
                    stagesWithEntry += has;
                    textStages += text;
                    anyStage = anyStage || has;
                }
                if (quest->HasJournalEntry() != anyStage) {
                    return Step::fail(std::format("{:08X}: TESQuest::HasJournalEntry {} against its stages' {}", quest->GetFormID(), quest->HasJournalEntry(), anyStage));
                }
                if (auto* instance = currentInstance(*quest)) {
                    ++instances;
                    const auto expected = journalText(*quest, instance->journalStage, static_cast<std::uint8_t>(instance->journalStageItem), instance->id);
                    RE::BSStringT<char> current, forInstance, own;
                    quest->GetCurrentJournalText(current);
                    quest->GetJournalTextForInstance(forInstance, instance->id);
                    instance->GetJournalText(quest, own);
                    if (str(current) != expected || str(forInstance) != expected || str(own) != expected) {
                        return Step::fail(std::format("{:08X}: the current journal text isn't its stage item's parsed text", quest->GetFormID()));
                    }
                }
            }
            ctx.note("stages",
                std::format("{} with a log entry, {} with log text, of {} quests; {} current instances, {} XP globals", stagesWithEntry, textStages, quests, instances, xp));
            if (!sample) {
                return Step::fail("no quest with an instance has a stage item with log text");
            }
            // SetJournalText on an instance text of the probe's own (on the stack): GetJournalText reads what it set.
            RE::BGSQuestInstanceText mine{};
            mine.id = sample->currentInstanceID;
            mine.SetJournalText(sampleStage, sampleItem);
            RE::BSStringT<char> text;
            mine.GetJournalText(sample, text);
            if (str(text) != journalText(*sample, sampleStage, sampleItem, mine.id) || text.empty()) {
                return Step::fail(std::format("{:08X}: SetJournalText({}, {}) then GetJournalText isn't that item's text", sample->GetFormID(), sampleStage, sampleItem));
            }
            // UpdateValueForAlias adds an entry for a kStoreName alias that holds a reference.
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                auto* instance = quest ? currentInstance(*quest) : nullptr;
                if (!instance) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    if (!alias || !alias->flags.all(RE::BGSBaseAlias::FLAGS::kStoreName)) {
                        continue;
                    }
                    RE::BSPointerHandle<RE::TESObjectREFR> held;
                    quest->GetAliasedRef(&held, alias->aliasID);
                    if (!held) {
                        continue;
                    }
                    RE::BGSQuestInstanceText names{};
                    names.id = instance->id;
                    names.UpdateValueForAlias(alias, quest);
                    std::uint32_t stored = 0xFFFFFFFF, engines = 0xFFFFFFFF;
                    for (const auto& entry : names.stringData) {
                        stored = entry.aliasID == alias->aliasID ? entry.fullNameFormID : stored;
                    }
                    for (const auto& entry : instance->stringData) {
                        engines = entry.aliasID == alias->aliasID ? entry.fullNameFormID : engines;
                    }
                    if (names.stringData.empty()) {
                        return Step::fail(std::format("{:08X} alias {}: UpdateValueForAlias added no entry", quest->GetFormID(), alias->aliasID));
                    }
                    ctx.note("UpdateValueForAlias",
                        std::format("{:08X} alias {}: stored {:08X}, the quest's own instance {:08X}", quest->GetFormID(), alias->aliasID, stored, engines));
                    return Step::pass(std::format("the journal of {} quests reads right", quests));
                }
            }
            ctx.note("UpdateValueForAlias", "no filled kStoreName alias in a quest with an instance: not called");
            return Step::pass(std::format("the journal of {} quests reads right", quests));
        }

        /**
         * The alias and topic checks over every quest; see the probe's comment.
         */
        Step questAliasesTopics(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t held = 0, created = 0, createdAt = 0, fromAlias = 0, refTypes = 0, subtypes = 0, keywords = 0, searched = 0, matched = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                for (auto* base : quest->aliases) {
                    const std::string_view kind = base ? base->QType().c_str() : "";
                    if (kind != "Ref" && kind != "RefColl") {
                        continue;
                    }
                    const auto* alias = static_cast<const RE::BGSRefAlias*>(base);
                    if (alias->fillType == static_cast<std::uint16_t>(RE::BGSRefAlias::FILL_TYPE::kCreated)) {
                        ++created;
                        const auto at = alias->QCreateAtAlias();
                        createdAt += quest->GetAlias(at) != nullptr || quest->GetAlias(at | 0x80000000) != nullptr;
                    } else if (alias->QCreateAtAlias() != 0xFFFFFFFF || alias->QCreateLevelMod() != 0 || alias->QCreateInFlag()) {
                        return Step::fail(std::format("{:08X} alias {}: a created fill's getters answer for fill type {}", quest->GetFormID(), alias->aliasID, alias->fillType));
                    }
                    auto* refType = alias->QForcedRefType();
                    if (alias->fillType == static_cast<std::uint16_t>(RE::BGSRefAlias::FILL_TYPE::kFromAlias)) {
                        ++fromAlias;
                        if (refType && className(refType) != "BGSLocationRefType") {
                            return Step::fail(std::format("{:08X} alias {}: QForcedRefType is a {}", quest->GetFormID(), alias->aliasID, className(refType)));
                        }
                        refTypes += refType != nullptr;
                    } else if (refType) {
                        return Step::fail(std::format("{:08X} alias {}: QForcedRefType answers for fill type {}", quest->GetFormID(), alias->aliasID, alias->fillType));
                    }
                    RE::BSPointerHandle<RE::TESObjectREFR> handle;
                    quest->GetAliasedRef(&handle, alias->aliasID);
                    const auto reference = handle.get();
                    if (!reference) {
                        continue;
                    }
                    quest->aliasAccessLock.lock_read();
                    const auto id = quest->GetFormIDAliasID(reference->GetFormID());
                    const auto none = quest->GetFormIDAliasID(0xA); // a base object, never a reference
                    quest->aliasAccessLock.unlock_read();
                    if (id == 0xFFFFFFFF || !quest->IsAliasedRef(id, handle) || none != 0xFFFFFFFF) {
                        return Step::fail(
                            std::format("{:08X}: GetFormIDAliasID of a held {:08X} gives alias {}, which doesn't hold it", quest->GetFormID(), reference->GetFormID(), id));
                    }
                    ++held;
                }
                // topics: the first of each array by subtype, a custom player topic by keyword
                for (std::uint32_t type = 2; type < 8; ++type) {
                    auto* topics = quest->GetTopicArray(static_cast<RE::DIALOGUE_TYPE>(type), nullptr);
                    if (!topics || topics->empty() || !(*topics)[0]) {
                        continue;
                    }
                    auto* topic = (*topics)[0];
                    auto* found = quest->GetContainsDialogueOfSubtype(static_cast<RE::DIALOGUE_SUBTYPE>(topic->data.subtype), nullptr);
                    if (!found || found->data.subtype != topic->data.subtype || found->ownerQuest != quest) {
                        return Step::fail(
                            std::format("{:08X}: GetContainsDialogueOfSubtype({}) gives {:08X}", quest->GetFormID(), topic->data.subtype, found ? found->GetFormID() : 0));
                    }
                    ++subtypes;
                    if (searched < 40 && topic->numTopicInfos) {
                        ++searched;
                        RE::BSTArray<RE::TESTopicInfo*> infos;
                        bool flag = false;
                        topic->GetAllMatchingInfos(&infos, flag, player, player, false, nullptr);
                        for (auto* info : infos) {
                            if (std::find(topic->topicInfos, topic->topicInfos + topic->numTopicInfos, info) == topic->topicInfos + topic->numTopicInfos) {
                                return Step::fail(std::format("{:08X}: GetAllMatchingInfos gives an info not of the topic", topic->GetFormID()));
                            }
                        }
                        RE::BSTArray<RE::TESTopicInfo*> questInfos;
                        quest->GetAllMatchingInfos(static_cast<RE::DIALOGUE_TYPE>(type),
                            static_cast<RE::DIALOGUE_SUBTYPE>(topic->data.subtype),
                            player,
                            player,
                            &questInfos,
                            false,
                            nullptr,
                            nullptr,
                            nullptr);
                        for (auto* info : questInfos) {
                            if (className(info) != "TESTopicInfo") {
                                return Step::fail(std::format("{:08X}: TESQuest::GetAllMatchingInfos gives a {}", quest->GetFormID(), className(info)));
                            }
                        }
                        matched += static_cast<std::uint32_t>(infos.size() + questInfos.size());
                    }
                }
                for (const auto& [branch, topics] : quest->branchedDialogues[0]) {
                    if (!topics) {
                        continue;
                    }
                    for (auto* topic : *topics) {
                        if (!topic || topic->data.subtype != 0 || !topic->subtypeKeyword) {
                            continue;
                        }
                        auto* found = quest->GetContainsKeywordDialogue(topic->subtypeKeyword, nullptr);
                        if (!found || found->subtypeKeyword != topic->subtypeKeyword) {
                            return Step::fail(std::format("{:08X}: GetContainsKeywordDialogue of {:08X}'s keyword gives {:08X}",
                                quest->GetFormID(),
                                topic->GetFormID(),
                                found ? found->GetFormID() : 0));
                        }
                        ++keywords;
                        break;
                    }
                }
            }
            ctx.note("aliases",
                std::format("{} held references found by form ID; {} created ({} at a known alias), {} from an alias ({} with a ref type)",
                    held,
                    created,
                    createdAt,
                    fromAlias,
                    refTypes));
            ctx.note("topics", std::format("{} found by subtype, {} by keyword; GetAllMatchingInfos on {} topics gave {} infos", subtypes, keywords, searched, matched));
            if (!held || !subtypes) {
                return Step::fail("no held reference alias or no quest topic to check");
            }
            return Step::pass("the aliases and topics read right");
        }
    }

    // Every quest: QCompletionXP against its global; a stage with an item whose log text GetJournalTextForStageItem
    // (tested) gives has HasJournalEntry, and TESQuest::HasJournalEntry is any stage's; the current instance's journal text
    // by GetCurrentJournalText, GetJournalTextForInstance and GetJournalText is its stage item's text through ParseString
    // (tested). SetJournalText and UpdateValueForAlias on instance texts of the probe's own, on the stack.
    REBENCH_PROBE("R7", "quest-journal", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "TESQuest::QCompletionXP, HasJournalEntry, GetCurrentJournalText, GetJournalTextForInstance; TESQuestStage::"
                           "HasJournalEntry; BGSQuestInstanceText::GetJournalText, SetJournalText, UpdateValueForAlias",
        },
        [](Context& ctx) {
            return questJournal(ctx);
        });

    // Every quest's reference aliases: the created-fill getters answer only for kCreated (QCreateAtAlias naming an alias
    // GetAlias (tested) knows), QForcedRefType a BGSLocationRefType (RTTI) only for kFromAlias, GetFormIDAliasID of a held
    // reference an alias IsAliasedRef (tested) says holds it. Topics: GetContainsDialogueOfSubtype and
    // GetContainsKeywordDialogue find a topic of the subtype or keyword of one GetTopicArray (tested) lists, and both
    // GetAllMatchingInfos give only that topic's infos (TESTopicInfo by RTTI) for the player.
    REBENCH_PROBE("R7", "quest-aliases-topics", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "BGSRefAlias::QCreateAtAlias, QCreateInFlag, QCreateLevelMod, QForcedRefType; TESQuest::GetFormIDAliasID, "
                           "GetContainsDialogueOfSubtype, GetContainsKeywordDialogue, GetAllMatchingInfos; TESTopic::GetAllMatchingInfos",
        },
        [](Context& ctx) {
            return questAliasesTopics(ctx);
        });
}

// ---- area scene
namespace re_bench::probe::r7_scene
{
    namespace
    {
        constexpr std::uint32_t ID_MASK = 0x3FFFFFFF;
        constexpr std::uint8_t RUNNING = 1;
        constexpr std::uint8_t COMPLETE = 2;
        constexpr std::uint32_t QUEUE_ACTIVE = 0x100000;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        std::uint8_t statusOf(const RE::BGSSceneAction* a_action)
        {
            return a_action->status.underlying();
        }

        void setStatus(RE::BGSSceneAction* a_action, const std::uint8_t a_status)
        {
            *reinterpret_cast<std::uint8_t*>(&a_action->status) = a_status;
        }

        /**
         * The last scene of a scene's template chain, walked here.
         */
        RE::BGSScene* chainEnd(RE::BGSScene* a_scene)
        {
            auto* end = a_scene;
            for (int depth = 0; end->templateScene && depth < 16; ++depth) {
                end = end->templateScene;
            }
            return end;
        }

        /**
         * The first action of the scene's array with that ID in its low 30 bits, found by walking the array.
         */
        RE::BGSSceneAction* firstWithID(const RE::BGSScene* a_scene, const std::uint32_t a_id)
        {
            for (auto* action : a_scene->actions) {
                if (action && (action->uniqueID & ID_MASK) == a_id) {
                    return action;
                }
            }
            return nullptr;
        }

        bool anyRunning(const RE::BGSScene* a_scene)
        {
            return std::ranges::any_of(a_scene->actions, [](const RE::BGSSceneAction* a_action) {
                return a_action && (statusOf(a_action) & RUNNING);
            });
        }

        /**
         * What GetOnlyStartSceneActionActiveInPhase should give, from the actions' own virtual QActionCanEnd and status.
         */
        bool onlyStartSceneAction(const RE::BGSScene* a_scene, RE::BGSSceneAction* a_start)
        {
            for (auto* action : a_scene->actions) {
                if (!action || action == a_start || action->QActionCanEnd() || (statusOf(action) & COMPLETE)) {
                    continue;
                }
                if (action->endPhase == a_start->endPhase) {
                    return false;
                }
            }
            return true;
        }
    }

    // Every scene: GetActorFlags and GetActorProgressionFlags are the arrays of the template chain's end (walked here);
    // GetActionFromID gives the first action of the array with the ID (low 30 bits), GetSceneActionComplete its complete
    // bit, an unused ID null / false / 0; on a scene with nothing running IsScenePackageActionActive is false; and
    // GetOnlyStartSceneActionActiveInPhase of each start-scene action is what its siblings' QActionCanEnd and status give.
    // Noted: CheckStartConditions per phase, GetQuestStages' default, GetSceneActionPercent, GetDialogueActionPlayerFOV.
    REBENCH_PROBE("R7", "scene-reads", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSScene::GetActorFlags, GetActorProgressionFlags, GetActionFromID, GetSceneActionComplete, GetSceneActionPercent, "
                           "IsScenePackageActionActive, GetOnlyStartSceneActionActiveInPhase, GetQuestStages, GetDialogueActionPlayerFOV; "
                           "BGSScenePhase::CheckStartConditions",
        },
        [](Context& ctx) -> Step {
            std::uint32_t scenes = 0, actions = 0, complete = 0, startScenes = 0, onlyStart = 0, phases = 0, startable = 0, idle = 0;
            std::map<std::uint32_t, std::uint32_t> stages;
            float percents = 0.0f;
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!scene) {
                    continue;
                }
                ++scenes;
                auto* end = chainEnd(scene);
                if (scene->GetActorFlags() != &end->actorFlags || scene->GetActorProgressionFlags() != &end->actorProgressionFlags) {
                    return Step::fail(std::format("{:08X}: GetActorFlags or GetActorProgressionFlags isn't the chain end's array", scene->GetFormID()));
                }
                std::uint32_t unused = 1;
                for (auto* action : scene->actions) {
                    if (!action) {
                        continue;
                    }
                    ++actions;
                    const auto id = action->uniqueID & ID_MASK;
                    unused = (std::max)(unused, id + 1);
                    auto* found = scene->GetActionFromID(id);
                    if (found != firstWithID(scene, id)) {
                        return Step::fail(std::format("{:08X}: GetActionFromID({}) isn't the first action with that ID", scene->GetFormID(), id));
                    }
                    const bool done = statusOf(found) & COMPLETE;
                    if (scene->GetSceneActionComplete(id) != done) {
                        return Step::fail(std::format("{:08X}: GetSceneActionComplete({}) isn't the action's complete bit", scene->GetFormID(), id));
                    }
                    complete += done;
                    const float percent = scene->GetSceneActionPercent(id);
                    if (!std::isfinite(percent)) {
                        return Step::fail(std::format("{:08X}: GetSceneActionPercent({}) isn't a number", scene->GetFormID(), id));
                    }
                    percents += percent;
                    if (action->GetActionType() == RE::BGSSceneAction::kStartScene) {
                        ++startScenes;
                        const bool only = scene->GetOnlyStartSceneActionActiveInPhase(static_cast<RE::BGSSceneActionStartScene*>(action));
                        if (only != onlyStartSceneAction(scene, action)) {
                            return Step::fail(std::format("{:08X}: GetOnlyStartSceneActionActiveInPhase disagrees with the siblings", scene->GetFormID()));
                        }
                        onlyStart += only;
                    }
                }
                if (scene->GetActionFromID(unused & ID_MASK) || scene->GetSceneActionComplete(unused & ID_MASK) ||
                    !common::fEqual(scene->GetSceneActionPercent(unused & ID_MASK), 0.0f)) {
                    return Step::fail(std::format("{:08X}: an unused action ID {} found something", scene->GetFormID(), unused));
                }
                if (!anyRunning(scene)) {
                    ++idle;
                    if (scene->IsScenePackageActionActive(nullptr, player)) {
                        return Step::fail(std::format("{:08X}: IsScenePackageActionActive true with nothing running", scene->GetFormID()));
                    }
                    float fov = 0.0f;
                    if (!common::fEqual(scene->GetDialogueActionPlayerFOV(fov), 0.0f)) {
                        return Step::fail(std::format("{:08X}: GetDialogueActionPlayerFOV not 0 with nothing running", scene->GetFormID()));
                    }
                }
                std::uint16_t first = 0, second = 0;
                scene->GetQuestStages(first, second);
                ++stages[(static_cast<std::uint32_t>(second) << 16) | first];
                for (auto* phase : scene->phases) {
                    if (phase && scene->parentQuest) {
                        ++phases;
                        startable += phase->CheckStartConditions(scene);
                    }
                }
            }
            if (!startScenes) {
                ctx.note("start-scene actions", "none found: GetOnlyStartSceneActionActiveInPhase not compared");
            }
            const auto common = std::ranges::max_element(stages, {}, [](const auto& a_entry) {
                return a_entry.second;
            });
            ctx.note("scenes",
                std::format("{} ({} with nothing running), {} actions ({} complete), {} start-scene actions ({} the only one)",
                    scenes,
                    idle,
                    actions,
                    complete,
                    startScenes,
                    onlyStart));
            ctx.note("quest stages",
                common != stages.end() ? std::format("{} pairs; {:04X}/{:04X} for {} scenes", stages.size(), common->first & 0xFFFF, common->first >> 16, common->second) : "none");
            ctx.note("phases", std::format("{} phases, start conditions hold for {}; action percents sum {:.2f}", phases, startable, percents));
            return Step::pass(std::format("{} scenes read right", scenes));
        });

    // On an idle scene (not active, no template): SetQuestStages / GetQuestStages round trip and restore through the
    // engine's own map; EvaluateProgressionFlag(2, false) sets kQueueActive; StartWalkAway from phase 0 stops at the first
    // phase with phaseFlags bit 0 (found here); CompleteAllActions clears every running bit, marks the actions that don't
    // loop (QIsLooping) complete and leaves currentActivePhase 0xFFFFFFFF; StartPhase on a phase marked active returns
    // false. All state is put back. The rest are called on the idle scene for the call alone.
    REBENCH_PROBE("R7", "scene-edits", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSScene::SetQuestStages, EvaluateProgressionFlag, StartWalkAway, CompleteAllActions, StopAllActions, "
                           "CompleteActionforRef, CheckforScenePackage, SetSoundForRadioAction, EndAllSceneDialogue, ResetSpeechChallengeInfos, "
                           "SetSceneRandomDialoguePack, CanActorsRunScene; BGSScenePhase::StartPhase; BGSSceneActionPlayerDialogue::ResetSpeechChallengeInfo",
        },
        [](Context& ctx) -> Step {
            RE::BGSScene* scene = nullptr;
            RE::BGSSceneAction* talk = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!candidate || candidate->templateScene || (candidate->niFlags.flags & 0x1) || anyRunning(candidate)) {
                    continue;
                }
                for (auto* action : candidate->actions) {
                    if (!talk && action && action->GetActionType() == RE::BGSSceneAction::kPlayerDialogue) {
                        talk = action;
                    }
                }
                if (!scene && !candidate->phases.empty() && candidate->actions.size() > 1 && !(candidate->niFlags.flags & 0x20)) {
                    scene = candidate;
                }
            }
            if (!scene) {
                return Step::fail("no idle scene with phases and actions");
            }
            ctx.note("scene", std::format("{:08X}: {} phases, {} actions", scene->GetFormID(), scene->phases.size(), scene->actions.size()));

            std::uint16_t first = 0, second = 0, readFirst = 0, readSecond = 0;
            scene->GetQuestStages(first, second);
            scene->SetQuestStages(7, 9);
            scene->GetQuestStages(readFirst, readSecond);
            const bool stored = readFirst == 7 && readSecond == 9;
            scene->SetQuestStages(first, second);
            scene->GetQuestStages(readFirst, readSecond);
            if (!stored || readFirst != first || readSecond != second) {
                return Step::fail(std::format("quest stages: 7/9 read back {}, then {}/{} for {}/{}", stored, readFirst, readSecond, first, second));
            }

            const auto flags = scene->niFlags.flags;
            const auto activePhase = scene->currentActivePhase;
            std::vector<std::uint8_t> statuses;
            for (auto* action : scene->actions) {
                statuses.push_back(action ? statusOf(action) : 0);
            }
            const auto restore = [&] {
                scene->niFlags.flags = flags;
                scene->currentActivePhase = activePhase;
                for (std::uint32_t i = 0; i < statuses.size(); ++i) {
                    if (scene->actions[i]) {
                        setStatus(scene->actions[i], statuses[i]);
                    }
                }
            };

            scene->niFlags.flags &= ~QUEUE_ACTIVE;
            scene->EvaluateProgressionFlag(2, false, 0);
            const bool queued = scene->niFlags.flags & QUEUE_ACTIVE;
            restore();
            if (!queued) {
                return Step::fail("EvaluateProgressionFlag(2, false) didn't set kQueueActive");
            }

            std::uint32_t walkTo = scene->phases.size();
            for (std::uint32_t i = 0; i < scene->phases.size(); ++i) {
                if (scene->phases[i] && (scene->phases[i]->phaseFlags & 1)) {
                    walkTo = i;
                    break;
                }
            }
            scene->currentActivePhase = 0;
            scene->StartWalkAway();
            const auto walked = scene->currentActivePhase;
            restore();
            if (walked != walkTo) {
                return Step::fail(std::format("StartWalkAway moved to phase {}, expected {}", walked, walkTo));
            }

            for (auto* action : scene->actions) {
                if (action) {
                    setStatus(action, RUNNING);
                }
            }
            scene->currentActivePhase = 0;
            scene->CompleteAllActions(0xFFFF);
            std::uint32_t looping = 0;
            bool right = scene->currentActivePhase == 0xFFFFFFFF;
            for (auto* action : scene->actions) {
                if (!action || action->endPhase >= 0xFFFF) {
                    continue;
                }
                const bool loops = action->QIsLooping();
                looping += loops;
                right = right && !(statusOf(action) & RUNNING) && (loops || (statusOf(action) & COMPLETE));
            }
            restore();
            if (!right) {
                return Step::fail("CompleteAllActions left a running bit, an action that doesn't loop not complete, or the phase");
            }

            auto* phase = scene->phases[0];
            bool started = true;
            if (phase) {
                const bool wasActive = phase->active;
                phase->active = true;
                started = phase->StartPhase(scene, 0);
                phase->active = wasActive;
            }
            if (started) {
                return Step::fail("StartPhase on an active phase returned true");
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            scene->CompleteActionforRef(player);
            scene->CheckforScenePackage(player);
            scene->SetSoundForRadioAction(player, nullptr, 0);
            scene->EndAllSceneDialogue();
            scene->ResetSpeechChallengeInfos();
            scene->SetSceneRandomDialoguePack();
            const bool canRun = scene->CanActorsRunScene();
            scene->StopAllActions();
            restore();
            if (talk) {
                static_cast<RE::BGSSceneActionPlayerDialogue*>(talk)->ResetSpeechChallengeInfo();
            }
            ctx.note("calls", std::format("CanActorsRunScene {}; {} looping actions; player dialogue action {}", canRun, looping, talk ? "reset" : "none found"));
            return Step::pass();
        });

    namespace
    {
        constexpr auto LOOP_SOUND = "UIPipBoyHumLP";
        constexpr std::uint16_t QUIET = 6000;

        struct AudioState
        {
            enum class Phase
            {
                Start,
                Playing,
                Paused,
                Resumed,
                Stopped
            };

            RE::BSSoundHandle handle;
            Phase phase{ Phase::Start };
            std::uint32_t since{ 0 };
        };
    }

    // A quiet looping sound with a handle from GetSoundHandle (tested), never played by the handle: BSAudioManager::Play of
    // its sound ID makes the manager report it playing (BSSoundHandle::IsPlaying, tested, asks the manager's state);
    // paused by the handle (tested), UnPause makes it play again; FadeTo is sent (no failure), Stop makes it stop. Each
    // step waits up to 60 frames for the audio thread.
    REBENCH_PROBE("R7", "scene-audio", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "BSAudioManager::Play, UnPause, FadeTo, Stop by a sound ID, seen through the handle's IsPlaying / IsPaused",
        },
        [](Context& ctx) -> Step {
            using Phase = AudioState::Phase;
            auto& state = ctx.state<AudioState>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            auto& handle = state.handle;
            const auto wait = [&](const char* a_what) -> Step {
                if (++state.since > 60) {
                    handle.Release();
                    return Step::fail(std::format("{} didn't happen within 60 frames", a_what));
                }
                return Step::next();
            };
            switch (state.phase) {
            case Phase::Start:
                if (!manager || !manager->GetSoundHandle(handle, RE::BGSAudio::GetSoundDescriptor(LOOP_SOUND), 0.0f, 0x10) || !handle.SetStaticAttenuation(QUIET)) {
                    return Step::fail("no sound handle");
                }
                if (handle.IsPlaying()) {
                    return Step::fail("the new handle plays already");
                }
                manager->Play(handle.soundID);
                state.phase = Phase::Playing;
                return Step::next();
            case Phase::Playing:
                if (!handle.IsPlaying()) {
                    return wait("Play");
                }
                ctx.note("Play", std::format("playing after {} frames", state.since));
                handle.Pause();
                state.phase = Phase::Paused;
                state.since = 0;
                return Step::next();
            case Phase::Paused:
                if (!handle.IsPaused()) {
                    return wait("the handle's Pause");
                }
                manager->UnPause(handle.soundID);
                state.phase = Phase::Resumed;
                state.since = 0;
                return Step::next();
            case Phase::Resumed:
                if (handle.IsPaused() || !handle.IsPlaying()) {
                    return wait("UnPause");
                }
                ctx.note("UnPause", std::format("playing again after {} frames", state.since));
                manager->FadeTo(handle.soundID, QUIET + 1000, 100, 0);
                manager->Stop(handle.soundID);
                state.phase = Phase::Stopped;
                state.since = 0;
                return Step::next();
            case Phase::Stopped:
                if (handle.IsPlaying()) {
                    return wait("Stop");
                }
                ctx.note("Stop", std::format("stopped after {} frames", state.since));
                handle.Release();
                return Step::pass();
            }
            return Step::fail("no phase");
        });

    // The player's active effects through the declared vtable: ShouldDispelOnDeath (slot 13) is the effect
    // setting's !kNoDeathDispel read here, for each; CanFinish (slot 18) is only noted, with each effect's class (RTTI).
    REBENCH_PROBE("R7", "scene-effects", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ActiveEffect::ShouldDispelOnDeath, CanFinish on the player's active effects",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* list = static_cast<RE::MagicTarget*>(player)->GetActiveEffectList();
            if (!list || list->data.empty()) {
                return Step::fail("the player has no active effects");
            }
            std::uint32_t effects = 0, dispel = 0, finish = 0;
            std::map<std::string, std::uint32_t> classes;
            for (const auto& pointer : list->data) {
                auto* effect = pointer.get();
                if (!effect || !effect->effect || !effect->effect->effectSetting) {
                    continue;
                }
                ++effects;
                ++classes[className(effect)];
                const bool expected = !effect->effect->effectSetting->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kNoDeathDispel);
                const bool got = effect->ShouldDispelOnDeath();
                if (got != expected) {
                    return Step::fail(std::format("{}: ShouldDispelOnDeath {} against the effect setting's {}", className(effect), got, expected));
                }
                dispel += got;
                finish += effect->CanFinish();
            }
            std::string names;
            for (const auto& [name, count] : classes) {
                names += std::format("{}{} {}", names.empty() ? "" : ", ", count, name);
            }
            ctx.note("effects", std::format("{}: {} dispel on death, {} can finish; {}", effects, dispel, finish, names));
            return effects ? Step::pass() : Step::fail("no effect with an effect setting");
        });
}

// ---- area render
namespace re_bench::probe::r7_render
{
    namespace
    {
        std::string_view nameOf(const RE::TESTexture& a_texture)
        {
            return static_cast<std::string_view>(a_texture.textureName);
        }

        std::string_view orEmpty(const char* a_text)
        {
            return a_text ? std::string_view(a_text) : std::string_view();
        }

        /**
         * TESTexture's statics against the forms' own BSFixedStrings: every eyes form (a TESTexture) and book (a
         * BGSMessageIcon); GetTextureNameLength 0 for a global (no TESTexture); CompareComponent on equal and
         * different names and on a form that isn't a TESTexture.
         */
        Step textureNamesStep(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            if (!data) {
                return Step::fail("no TESDataHandler");
            }
            RE::TESTexture* named = nullptr;
            RE::TESTexture* other = nullptr;
            std::size_t eyes = 0;
            for (auto* form : data->GetFormArray<RE::TESEyes>()) {
                if (!form) {
                    continue;
                }
                ++eyes;
                const auto& texture = static_cast<const RE::TESTexture&>(*form);
                const auto expected = nameOf(texture);
                const auto got = orEmpty(RE::TESTexture::GetTextureName(form, nullptr));
                if (got != expected) {
                    return Step::fail(std::format("GetTextureName of eyes {:08X} is '{}', its textureName '{}'", form->GetFormID(), got, expected));
                }
                const auto length = RE::TESTexture::GetTextureNameLength(form);
                if (length != expected.size()) {
                    return Step::fail(std::format("GetTextureNameLength of eyes {:08X} is {}, its name has {}", form->GetFormID(), length, expected.size()));
                }
                if (!expected.empty()) {
                    if (!named) {
                        named = form;
                    } else if (!other && expected != nameOf(*named)) {
                        other = form;
                    }
                }
            }
            // Fallout4.esm has one eyes form, without a texture name: the world spaces' map textures (TESTextures) give both
            const auto take = [&](RE::TESTexture* a_texture) {
                if (!other && !nameOf(*a_texture).empty() && (!named || nameOf(*a_texture) != nameOf(*named))) {
                    (named ? other : named) = a_texture;
                }
            };
            for (auto* form : data->GetFormArray<RE::BGSMenuIcon>()) {
                if (form) {
                    take(form);
                }
            }
            for (auto* form : data->GetFormArray<RE::TESWorldSpace>()) {
                if (form) {
                    take(form);
                }
            }
            if (!named || !other) {
                return Step::fail(std::format("{} eyes forms, the menu icons and the world spaces: not two with different texture names", eyes));
            }
            ctx.note("texture names", std::format("'{}', '{}'", nameOf(*named), nameOf(*other)));
            ctx.note("eyes", std::to_string(eyes));

            std::size_t books = 0;
            for (auto* form : data->GetFormArray<RE::TESObjectBOOK>()) {
                if (!form) {
                    continue;
                }
                ++books;
                const auto expected = static_cast<std::string_view>(static_cast<const RE::BGSMessageIcon&>(*form).GetMessageIconTextureName());
                const auto got = orEmpty(RE::TESTexture::GetMessageIconName(form, nullptr));
                if (got != expected) {
                    return Step::fail(std::format("GetMessageIconName of book {:08X} is '{}', its icon '{}'", form->GetFormID(), got, expected));
                }
            }
            ctx.note("books", std::to_string(books));

            auto& globals = data->GetFormArray<RE::TESGlobal>();
            RE::TESGlobal* global = globals.empty() ? nullptr : globals[0];
            if (!global) {
                return Step::fail("no global");
            }
            if (const auto length = RE::TESTexture::GetTextureNameLength(global); length != 0) {
                return Step::fail(std::format("GetTextureNameLength of a global is {}", length));
            }

            const auto& first = *named;
            auto* second = static_cast<RE::BaseFormComponent*>(other);
            auto* same = static_cast<RE::BaseFormComponent*>(named);
            if (first.CompareComponent(same)) {
                return Step::fail("CompareComponent says a texture differs from itself");
            }
            if (!first.CompareComponent(second)) {
                return Step::fail(std::format("CompareComponent says '{}' and '{}' are the same", nameOf(first), nameOf(*other)));
            }
            if (!first.CompareComponent(static_cast<RE::BaseFormComponent*>(global))) {
                return Step::fail("CompareComponent says a global is the same texture");
            }
            return Step::pass(std::format("names of {} eyes and {} books match their forms; CompareComponent same / different / not a texture", eyes, books));
        }

        /**
         * GetToken over Interface\FontConfig.txt against the file's first bytes read through a second stream: the
         * first token is the first run of characters that aren't spaces, tabs or line ends.
         */
        Step streamTokenStep(Context& ctx)
        {
            constexpr auto file = "Interface\\FontConfig.txt";
            constexpr auto delimiters = " \t\r\n";

            RE::BSResourceNiBinaryStream raw(file);
            if (!raw) {
                return Step::fail("Interface\\FontConfig.txt doesn't open");
            }
            std::array<char, 256> bytes{};
            const auto read = raw.binary_read(bytes.data(), bytes.size() - 1);
            const std::string_view text(bytes.data(), read);
            const auto start = text.find_first_not_of(delimiters);
            if (start == std::string_view::npos) {
                return Step::fail("FontConfig.txt starts with no token");
            }
            const auto end = text.find_first_of(delimiters, start);
            const auto expected = text.substr(start, end == std::string_view::npos ? text.size() - start : end - start);

            RE::BSResourceStreamParser file2(file);
            RE::BSStreamParser<char> parser(&file2);
            RE::BSStringT<char> token;
            if (!parser.GetToken(token, delimiters)) {
                return Step::fail("GetToken found no token");
            }
            const auto got = static_cast<std::string_view>(token);
            ctx.note("token", std::string(got));
            if (got != expected) {
                return Step::fail(std::format("GetToken gave '{}', the file starts with '{}'", got, expected));
            }
            RE::BSStringT<char> second;
            const bool more = parser.GetToken(second, delimiters);
            ctx.note("second", more ? std::string(static_cast<std::string_view>(second)) : "none");
            return Step::pass(std::format("first token '{}' as the file has it", got));
        }

        /**
         * A 2 x 2 32-bit uncompressed TGA (top-left origin) for CreateTextureFromFile, in the temp folder.
         */
        std::filesystem::path writeTga()
        {
            auto path = std::filesystem::temp_directory_path() / "rebench_r7_render.tga";
            std::array<std::uint8_t, 18 + 16> tga{};
            tga[2] = 2; // uncompressed true color
            tga[12] = 2; // width
            tga[14] = 2; // height
            tga[16] = 32; // bits per pixel
            tga[17] = 0x28; // 8 alpha bits, top-left origin
            for (std::size_t i = 18; i < tga.size(); ++i) {
                tga[i] = 0x80;
            }
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(tga.data()), static_cast<std::streamsize>(tga.size()));
            return out ? path : std::filesystem::path();
        }

        /**
         * CreateTextureFromRenderTarget on the first platform render target with a texture and a view: the new
         * texture's view shows that texture (D3D11 GetResource) and GetTextureDimensions (S21) gives its D3D11 size.
         * CreateTextureFromFile on a 2 x 2 TGA: GetTextureDimensions gives 2 x 2. The textures are left made.
         */
        Step textureMakersStep(Context& ctx)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (!renderer) {
                return Step::fail("no renderer");
            }
            // a typeless target's texture can't have a view without a format: try the targets the game views itself
            auto& targets = renderer->data.renderTargets;
            std::uint32_t index = 0;
            std::uint32_t tried = 0;
            RE::BSGraphics::Texture* texture = nullptr;
            for (std::uint32_t i = 1; i < std::size(targets) && !(texture && texture->srv); ++i) {
                if (targets[i].texture && targets[i].srView) {
                    ++tried;
                    index = i;
                    texture = renderer->CreateTextureFromRenderTarget(i);
                }
            }
            ctx.note("targetsTried", std::to_string(tried));
            if (!texture || !texture->srv) {
                return Step::fail(std::format("CreateTextureFromRenderTarget gave no texture with a view for {} targets", tried));
            }
            REX::W32::ID3D11Resource* resource = nullptr;
            texture->srv->GetResource(&resource);
            const bool same = resource == static_cast<REX::W32::ID3D11Resource*>(targets[index].texture);
            if (resource) {
                resource->Release();
            }
            if (!same) {
                return Step::fail(std::format("the view of CreateTextureFromRenderTarget({}) shows another resource", index));
            }
            REX::W32::D3D11_TEXTURE2D_DESC desc{};
            targets[index].texture->GetDesc(&desc);
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            renderer->GetTextureDimensions(texture, width, height);
            ctx.note("target", std::to_string(index));
            ctx.note("dataSize", std::to_string(renderer->GetTextureDataSize(texture)));
            ctx.note("unorderedAccess", texture->unk10 ? "made" : "none");
            if (width != desc.width || height != desc.height) {
                return Step::fail(std::format("GetTextureDimensions {}x{}, the target's texture {}x{}", width, height, desc.width, desc.height));
            }

            const auto path = writeTga();
            if (path.empty()) {
                return Step::fail("couldn't write the TGA");
            }
            auto* fromFile = renderer->CreateTextureFromFile(path.string().c_str(), RE::BSGraphics::TextureFileFormat::kTGA, false);
            std::error_code ignored;
            std::filesystem::remove(path, ignored);
            if (!fromFile || !fromFile->srv) {
                return Step::fail("CreateTextureFromFile gave no texture for a 2x2 TGA");
            }
            renderer->GetTextureDimensions(fromFile, width, height);
            ctx.note("tgaFormat", std::to_string(renderer->GetTextureFormat(fromFile)));
            if (width != 2 || height != 2) {
                return Step::fail(std::format("the TGA's texture is {}x{}", width, height));
            }
            return Step::pass(std::format("target {}: {}x{} through the new view; the TGA 2x2", index, desc.width, desc.height));
        }
    }

    REBENCH_PROBE("R7", "render-texture-names", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "TESTexture::GetTextureName / GetMessageIconName / GetTextureNameLength / CompareComponent against the forms' names",
        },
        textureNamesStep);

    REBENCH_PROBE("R7", "render-stream-token", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "BSStreamParser<char>::GetToken gives FontConfig.txt's first token, as a raw read of the file has it",
        },
        streamTokenStep);

    REBENCH_PROBE("R7", "render-texture-makers", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 3,
            .description = "Renderer::CreateTextureFromRenderTarget views the target's texture; CreateTextureFromFile loads a 2x2 TGA",
        },
        textureMakersStep);
}

// ---- area ui
namespace re_bench::probe::r7_ui
{
    namespace
    {
        using Value = RE::Scaleform::GFx::Value;

        std::string joined(const std::vector<std::string>& a_wrong)
        {
            std::string all;
            for (const auto& w : a_wrong) {
                all += (all.empty() ? "" : "; ") + w;
            }
            return all;
        }

        /**
         * Keeps the button the box was closed with; -1 while none.
         */
        class ButtonCallback final : public RE::IMessageBoxCallback
        {
        public:
            void operator()(std::uint8_t a_button) override
            {
                pressed = a_button;
            }

            std::int32_t pressed = -1;
        };

        /**
         * GetTopMenu against the stack walked here: the topmost menu whose depthPriority is below the depth.
         */
        void checkTopMenu(Context& ctx, RE::UI& a_ui, std::vector<std::string>& a_wrong)
        {
            for (const auto depth : { RE::UI_DEPTH_PRIORITY::kCursor, RE::UI_DEPTH_PRIORITY::kMessage, RE::UI_DEPTH_PRIORITY::kHUD }) {
                RE::IMenu* expected = nullptr;
                for (auto i = a_ui.menuStack.size(); i > 0; --i) {
                    auto* menu = a_ui.menuStack[i - 1].get();
                    if (menu && menu->depthPriority.get() < depth) {
                        expected = menu;
                        break;
                    }
                }
                const auto top = a_ui.GetTopMenu(depth);
                ctx.note(std::format("top below {}", static_cast<int>(depth)), top ? top->menuName.c_str() : "none");
                if (top.get() != expected) {
                    a_wrong.emplace_back(std::format("GetTopMenu({}) gave {}, the stack's walk {}",
                        static_cast<int>(depth),
                        top ? top->menuName.c_str() : "none",
                        expected ? expected->menuName.c_str() : "none"));
                }
            }
        }

        /**
         * CustomRenderHasMenus for each custom renderer a menu on the stack names, against PassesRenderConditionText
         * in image space and IsMenuDisplayEnabled asked of each menu here.
         */
        void checkCustomRenderers(Context& ctx, RE::UI& a_ui, std::vector<std::string>& a_wrong)
        {
            std::vector<RE::BSFixedString> names{ RE::BSFixedString("REBenchNoSuchRenderer") };
            for (const auto& menu : a_ui.menuStack) {
                if (menu && !menu->customRendererName.empty()) {
                    names.push_back(menu->customRendererName);
                }
            }
            for (const auto& name : names) {
                bool expected = false;
                for (const auto& menu : a_ui.menuStack) {
                    if (menu && menu->PassesRenderConditionText(RE::MENU_RENDER_CONTEXT::kRenderImagespace, name) && menu->IsMenuDisplayEnabled()) {
                        expected = true;
                    }
                }
                const bool has = a_ui.CustomRenderHasMenus(name);
                ctx.note(std::format("renderer {}", name.c_str()), has ? "has menus" : "none");
                if (has != expected) {
                    a_wrong.emplace_back(std::format("CustomRenderHasMenus({}) is {}, the menus say {}", name.c_str(), has, expected));
                }
            }
        }

        /**
         * IsNameValidUTF8 and IsNameValidANSI against IsNameValid (tested) on names of plain letters, and both false
         * for an empty name.
         */
        void checkNames(Context& ctx, std::vector<std::string>& a_wrong)
        {
            auto* manager = RE::BSScaleformManager::GetSingleton();
            for (const char* name : { "Nate", "Codsworth", "REBench 42" }) {
                const bool valid = manager->IsNameValid(name);
                const bool utf8 = manager->IsNameValidUTF8(name);
                const bool ansi = manager->IsNameValidANSI(name);
                ctx.note(std::format("name {}", name), std::format("valid {} utf8 {} ansi {}", valid, utf8, ansi));
                if (utf8 != valid || ansi != valid) {
                    a_wrong.emplace_back(std::format("\"{}\": IsNameValid {}, UTF8 {}, ANSI {}", name, valid, utf8, ansi));
                }
            }
            if (manager->IsNameValidUTF8("") || manager->IsNameValidANSI("")) {
                a_wrong.emplace_back("an empty name is valid");
            }
        }
    }

    // Reads only: the renderer draws the HUD, so it is initialized; the menu stack walked here against GetTopMenu
    // and CustomRenderHasMenus; the name checks against IsNameValid; CanShowMessage while TES runs no cell test.
    REBENCH_PROBE("R7", "ui-queries", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSScaleformRenderer::IsInitialized in play; UI::GetTopMenu and CustomRenderHasMenus as the stack walked "
                           "here; IsNameValidUTF8/ANSI as IsNameValid; CanShowMessage(kDefault) true while TES runs no cell test",
        },
        [](Context& ctx) -> Step {
            std::vector<std::string> wrong;
            auto* manager = RE::BSScaleformManager::GetSingleton();
            if (!manager || !manager->renderer) {
                return Step::fail("no BSScaleformManager or renderer");
            }
            if (!manager->renderer->IsInitialized()) {
                wrong.emplace_back("the renderer isn't initialized while the game draws its HUD");
            }
            auto* ui = RE::UI::GetSingleton();
            checkTopMenu(ctx, *ui, wrong);
            checkCustomRenderers(ctx, *ui, wrong);
            checkNames(ctx, wrong);

            const auto* tes = RE::TES::GetSingleton();
            const bool cellTests = !tes || tes->runningCellTests || tes->runningCellTests2;
            const bool canShow = RE::MessageMenuManager::GetSingleton()->CanShowMessage(RE::WARNING_TYPES::kDefault);
            ctx.note("can show", std::format("{} (cell tests {})", canShow, cellTests));
            if (!cellTests && !canShow) {
                wrong.emplace_back("CanShowMessage(kDefault) is false while TES runs no cell test");
            }
            return wrong.empty() ? Step::pass() : Step::fail(joined(wrong));
        });

    // Two OK boxes: while the first shows, GetNextMessage takes the other off the queue; once the box is closed, the
    // probe puts it back and ShowMessages queues the show message that opens it again.
    REBENCH_PROBE("R7", "ui-message", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "two CreateOKMessage boxes: GetNextMessage takes the waiting one (by its header) and empties the queue; "
                           "put back with the menu closed, ShowMessages queues MessageBoxMenu's show (HasMessage) and the box opens",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t WAIT = 300;
            struct State
            {
                std::uint32_t phase = 0;
                std::uint32_t since = 0;
                RE::BSTSmartPointer<RE::IMessageBoxCallback> first;
                RE::BSTSmartPointer<RE::IMessageBoxCallback> second;
                RE::MessageBoxData* taken = nullptr;
                std::string takenHeader;
                std::vector<std::string> wrong;
            };
            auto& state = ctx.state<State>();
            auto* ui = RE::UI::GetSingleton();
            auto* manager = RE::MessageMenuManager::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::MessageBoxMenu>();
            const RE::BSFixedString menuName{ RE::MessageBoxMenu::MENU_NAME };
            const auto fail = [&](std::string a_why) {
                if (!state.wrong.empty()) {
                    a_why += "; " + joined(state.wrong);
                }
                return Step::fail(a_why);
            };
            const auto waited = [&] {
                return ctx.frame() - state.since >= WAIT;
            };
            switch (state.phase) {
            case 0:
                if (isOpen || !manager->messages.empty()) {
                    return Step::fail("a message box is open or waiting already");
                }
                state.first.reset(new ButtonCallback());
                state.second.reset(new ButtonCallback());
                manager->CreateOKMessage("RE Bench one", "RE Bench: box one", state.first.get(), RE::WARNING_TYPES::kDefault);
                manager->CreateOKMessage("RE Bench two", "RE Bench: box two", state.second.get(), RE::WARNING_TYPES::kDefault);
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            case 1: {
                if (!isOpen) {
                    return waited() ? fail("the first box didn't open") : Step::next();
                }
                const auto box = ui->GetMenu<RE::MessageBoxMenu>();
                const auto* shown = box->GetCurrentMessage();
                const std::string shownHeader = shown ? shown->headerText.c_str() : "";
                const auto waiting = manager->messages.size();
                state.taken = manager->GetNextMessage();
                state.takenHeader = state.taken ? state.taken->headerText.c_str() : "";
                ctx.note("shown first", shownHeader);
                ctx.note("taken", state.takenHeader);
                if (waiting != 1 || !state.taken) {
                    return fail(std::format("{} boxes waited, GetNextMessage gave {}", waiting, state.taken ? "one" : "none"));
                }
                if (!state.takenHeader.starts_with("RE Bench") || state.takenHeader == shownHeader) {
                    state.wrong.emplace_back(std::format("GetNextMessage gave \"{}\" while \"{}\" shows", state.takenHeader, shownHeader));
                }
                if (!manager->messages.empty()) {
                    state.wrong.emplace_back("the queue isn't empty after GetNextMessage");
                }
                box->OnButtonPress(0);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                if (isOpen) {
                    return waited() ? fail("the box didn't close") : Step::next();
                }
                auto* queue = RE::UIMessageQueue::GetSingleton();
                if (queue->HasMessage(menuName, RE::UI_MESSAGE_TYPE::kShow)) {
                    return fail("a show message for MessageBoxMenu waits already: nothing to tell ShowMessages' apart");
                }
                {
                    RE::BSAutoWriteLock lock{ manager->messageRWLock };
                    manager->messages.push_back(state.taken);
                }
                manager->ShowMessages();
                if (!queue->HasMessage(menuName, RE::UI_MESSAGE_TYPE::kShow)) {
                    state.wrong.emplace_back("ShowMessages queued no show message for MessageBoxMenu");
                }
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            }
            case 3: {
                if (!isOpen) {
                    return waited() ? fail("the box put back didn't open") : Step::next();
                }
                const auto box = ui->GetMenu<RE::MessageBoxMenu>();
                const auto* shown = box->GetCurrentMessage();
                if (!shown || state.takenHeader != shown->headerText.c_str()) {
                    state.wrong.emplace_back(std::format("the reopened box shows \"{}\", not \"{}\"", shown ? shown->headerText.c_str() : "", state.takenHeader));
                }
                box->OnButtonPress(0);
                state.phase = 4;
                state.since = ctx.frame();
                return Step::next();
            }
            default: {
                if (isOpen) {
                    return waited() ? fail("the box put back didn't close") : Step::next();
                }
                const auto one = static_cast<const ButtonCallback*>(state.first.get())->pressed;
                const auto two = static_cast<const ButtonCallback*>(state.second.get())->pressed;
                if (one != 0 || two != 0) {
                    state.wrong.emplace_back(std::format("the callbacks got {} and {}, not 0 and 0", one, two));
                }
                return state.wrong.empty() ? Step::pass() : fail("the queue");
            }
            }
        });

    namespace
    {
        std::optional<double> numberMember(const Value& a_object, const char* a_name)
        {
            Value value;
            if (!a_object.GetMember(a_name, &value)) {
                return std::nullopt;
            }
            if (value.IsInt()) {
                return value.GetInt();
            }
            if (value.IsUInt()) {
                return value.GetUInt();
            }
            if (value.IsNumber()) {
                return value.GetNumber();
            }
            return std::nullopt;
        }

        /**
         * GetMemberInt / SetMemberInt on a plain object, against Value's own reads and writes.
         */
        void checkIntMembers(RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            Value plain;
            a_movie.CreateObject(&plain);
            if (!plain.IsObject()) {
                a_wrong.emplace_back("CreateObject gave no object");
                return;
            }
            RE::BSGFxObject object(plain);
            object.SetMemberInt("i", -7);
            Value i;
            if (!plain.GetMember("i", &i) || !i.IsInt() || i.GetInt() != -7) {
                a_wrong.emplace_back("SetMemberInt: the member isn't the Int -7");
            }
            plain.SetMember("i2", Value(static_cast<std::int32_t>(-42)));
            plain.SetMember("n2", Value(-9.9));
            plain.SetMember("u2", Value(42u));
            if (object.GetMemberInt("i2") != -42 || object.GetMemberInt("n2") != -9 || object.GetMemberInt("u2") != 42) {
                a_wrong.emplace_back(
                    std::format("GetMemberInt gave {}, {}, {}, not -42, -9 (truncated), 42", object.GetMemberInt("i2"), object.GetMemberInt("n2"), object.GetMemberInt("u2")));
            }
        }

        /**
         * A clip the probe draws on the root: a 100 by 50 rectangle at half alpha.
         */
        std::optional<Value> drawClip(Value& a_root, std::vector<std::string>& a_wrong)
        {
            Value clip;
            if (!a_root.CreateEmptyMovieClip(&clip, "REBenchShaderFX") || !clip.IsDisplayObject()) {
                a_wrong.emplace_back("CreateEmptyMovieClip gave no clip");
                return std::nullopt;
            }
            Value graphics;
            if (!clip.GetMember("graphics", &graphics) || !graphics.IsObject()) {
                a_wrong.emplace_back("the clip has no graphics");
                return std::nullopt;
            }
            const Value fill(0xFF0000u);
            graphics.Invoke("beginFill", nullptr, &fill, 1);
            const Value rect[4]{ Value(10.0), Value(20.0), Value(100.0), Value(50.0) };
            graphics.Invoke("drawRect", nullptr, rect, 4);
            graphics.Invoke("endFill");
            clip.SetMember("alpha", Value(0.5));
            return clip;
        }

        /**
         * GetBlendedAlpha against the product of AS3's alpha up the parent chain.
         */
        void checkBlendedAlpha(Context& ctx, const Value& a_clip, std::vector<std::string>& a_wrong)
        {
            double expected = 1.0;
            Value node = a_clip;
            for (int depth = 0; depth < 64 && node.IsDisplayObject(); ++depth) {
                expected *= numberMember(node, "alpha").value_or(1.0);
                Value parent;
                if (!node.GetMember("parent", &parent)) {
                    break;
                }
                node = parent;
            }
            const RE::BSGFxDisplayObject object(a_clip);
            const float alpha = object.GetBlendedAlpha();
            ctx.note("blended alpha", std::format("{} (AS3 {})", alpha, expected));
            if (std::abs(alpha - expected) > 0.01) {
                a_wrong.emplace_back(std::format("GetBlendedAlpha {} isn't the AS3 product {}", alpha, expected));
            }
        }

        /**
         * A shader-FX target on the drawn clip: its background and color quads appear when they are on, carry the flags
         * the setters gave, and lie where GetScreenSpaceBounds puts the clip.
         */
        void checkShaderFX(Context& ctx, const Value& a_clip, std::vector<std::string>& a_wrong)
        {
            using Flags = RE::UIShaderColors::Flags;
            RE::BSGFxShaderFXTarget target(a_clip);
            const bool provides = target.ShouldProvideQuads();

            RE::BSTAlignedArray<RE::UIShaderFXInfo> none;
            target.GetBackgroundQuads(none);
            target.SetBackgroundEnabled(true);
            target.EnableVerticalGradient();
            target.SetUseAlphaForDropshadow(true);
            RE::BSTAlignedArray<RE::UIShaderFXInfo> background;
            target.GetBackgroundQuads(background);

            RE::BSTAlignedArray<RE::UIShaderFXInfo> color;
            target.EnableColorMultipliers(RE::NiColor(1.0f, 0.5f, 0.25f), 1.0f);
            target.GetColorQuads(color);

            const auto bounds = target.GetScreenSpaceBounds();
            ctx.note("screen bounds", std::format("{},{} to {},{}", bounds.left, bounds.top, bounds.right, bounds.bottom));
            ctx.note("quads", std::format("provides {}; background before {} after {}; color {}", provides, none.size(), background.size(), color.size()));
            if (!provides) {
                a_wrong.emplace_back("ShouldProvideQuads is false for a visible drawn clip: nothing to compare");
                return;
            }
            if (!none.empty()) {
                a_wrong.emplace_back("GetBackgroundQuads gave quads while the background was off");
            }
            if (background.empty() || color.empty()) {
                a_wrong.emplace_back("GetBackgroundQuads or GetColorQuads gave no quad with it on");
                return;
            }
            const auto& states = background[0].shaderFX.enabledStates;
            if (!states.all(Flags::kBackgroundQuad, Flags::kVerticalGradient, Flags::kUseAlphaForDropshadow)) {
                a_wrong.emplace_back(std::format("the background quad's states are {:#x}, without background, gradient and dropshadow alpha", states.underlying()));
            }
            if (!color[0].shaderFX.enabledStates.all(Flags::kColorMultiplier)) {
                a_wrong.emplace_back("the color quad hasn't kColorMultiplier");
            }
            if (!(bounds.left < bounds.right) || !(bounds.top < bounds.bottom)) {
                a_wrong.emplace_back("GetScreenSpaceBounds is empty for a drawn rectangle");
            }
            const auto& quad = background[0].renderQuad;
            ctx.note("background quad", std::format("{},{} to {},{}", quad.left, quad.top, quad.right, quad.bottom));
        }

        /**
         * The button bar: UpdateButtonBarVisibility sets isTopButtonBar to what the menu's flags and display state say,
         * also after SetIsTopButtonBar set the other value. ClearMenuHUDMode drops a mode SetMenuHUDMode gave.
         */
        void checkGameMenuBase(Context& ctx, RE::GameMenuBase& a_menu, std::vector<std::string>& a_wrong)
        {
            if (auto* bar = a_menu.buttonHintBar.get()) {
                const bool expected = a_menu.menuFlags.all(RE::UI_MENU_FLAGS::kIsTopButtonBar) && a_menu.OnStack() && a_menu.IsMenuDisplayEnabled();
                a_menu.UpdateButtonBarVisibility();
                const bool first = bar->isTopButtonBar;
                bar->SetIsTopButtonBar(!expected);
                const bool flipped = bar->isTopButtonBar;
                a_menu.UpdateButtonBarVisibility();
                ctx.note("top button bar", std::format("expected {}, update {}, set {}, update {}", expected, first, flipped, bar->isTopButtonBar));
                if (first != expected || flipped == expected || bar->isTopButtonBar != expected) {
                    a_wrong.emplace_back("UpdateButtonBarVisibility / SetIsTopButtonBar didn't give the expected isTopButtonBar");
                }
            } else {
                ctx.note("top button bar", "the menu has no button bar");
            }

            const std::optional<std::string> original = a_menu.menuHUDMode.has_value() ? std::optional<std::string>(a_menu.menuHUDMode.value().modeString.c_str()) : std::nullopt;
            a_menu.SetMenuHUDMode(RE::HUDModeType("MainMenu"));
            const bool set = a_menu.menuHUDMode.has_value();
            a_menu.ClearMenuHUDMode();
            const bool cleared = !a_menu.menuHUDMode.has_value();
            if (original) {
                a_menu.SetMenuHUDMode(RE::HUDModeType(original->c_str()));
            }
            ctx.note("HUD mode", std::format("original {}; set {}, cleared {}", original.value_or("none"), set, cleared));
            if (!set || !cleared) {
                a_wrong.emplace_back("ClearMenuHUDMode didn't drop the mode SetMenuHUDMode gave");
            }
        }

        Step checkGfx(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::PauseMenu>();
            if (!menu || !menu->uiMovie) {
                return Step::fail("PauseMenu has no movie");
            }
            auto& movie = *menu->uiMovie;
            Value root;
            if (!movie.GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return Step::fail("PauseMenu's movie has no root");
            }
            std::vector<std::string> wrong;
            checkIntMembers(movie, wrong);
            if (const auto clip = drawClip(root, wrong)) {
                checkBlendedAlpha(ctx, *clip, wrong);
                checkShaderFX(ctx, *clip, wrong);
                root.Invoke("removeChild", nullptr, &*clip, 1);
            }
            checkGameMenuBase(ctx, *menu, wrong);
            return wrong.empty() ? Step::pass() : Step::fail(joined(wrong));
        }
    }

    // Opens PauseMenu and closes it: BSGFxObject's int members through Value, GetBlendedAlpha as AS3's alphas,
    // a shader-FX target's quads, the button bar's top state and the menu's HUD mode.
    REBENCH_PROBE("R7", "ui-gfx", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 60,
            .description = "in PauseMenu: Get/SetMemberInt through Value; GetBlendedAlpha as the AS3 alpha product; a drawn clip's "
                           "background and color quads with the gradient / dropshadow flags; UpdateButtonBarVisibility and "
                           "SetIsTopButtonBar; ClearMenuHUDMode after SetMenuHUDMode",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkGfx });
        });
}

// ---- area vr
namespace re_bench::probe::r7_vr
{
    namespace
    {
        std::string classOf(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        /**
         * The player persists (an engine invariant); the player's cell gives the worldspace TESObjectREFR::GetWorldSpace
         * (tested) gives, and null exactly for an interior.
         */
        std::optional<std::string> checkCellAndRef(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->parentCell : nullptr;
            if (!cell) {
                return std::string("no player cell");
            }
            if (!player->GetRefPersists()) {
                return std::string("GetRefPersists says the player doesn't persist");
            }
            const auto* cellWorld = cell->GetWorldSpace();
            const auto* refWorld = player->GetWorldSpace();
            ctx.note("cell", std::format("{:08X} {}", cell->GetFormID(), cell->IsInterior() ? "interior" : "exterior"));
            ctx.note("worldspace", cellWorld ? std::format("{:08X}", cellWorld->GetFormID()) : "none");
            if (cell->IsInterior() ? cellWorld != nullptr : cellWorld != refWorld || !cellWorld) {
                return std::string("TESObjectCELL::GetWorldSpace disagrees with the cell's interior flag or the player's worldspace");
            }
            return std::nullopt;
        }

        /**
         * The player's fade through AIProcess: a fade alpha written to the high process data reads back through
         * GetFadeAlpha; ForceFadeToNormal restores 1.0 and kNormal; ClearCurrentPackage leaves no package running.
         */
        std::optional<std::string> checkProcess(Context& ctx)
        {
            using FADE_STATE = RE::AIProcess::FADE_STATE;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* process = player ? player->currentProcess : nullptr;
            auto* high = process ? process->high : nullptr;
            if (!high) {
                return std::string("the player has no high process data");
            }
            ctx.note("before", std::format("state {}, alpha {}", static_cast<std::uint32_t>(process->GetFadeState()), process->GetFadeAlpha()));
            if (process->GetFadeState() != high->fadeState || !f4cf::common::fEqual(process->GetFadeAlpha(), high->fadeAlpha)) {
                return std::string("GetFadeState / GetFadeAlpha don't read the high process data's fade");
            }
            high->fadeAlpha = 0.5f;
            high->fadeState = FADE_STATE::kIn;
            const bool seen = f4cf::common::fEqual(process->GetFadeAlpha(), 0.5f) && process->GetFadeState() == FADE_STATE::kIn;
            process->ForceFadeToNormal(player);
            if (!seen) {
                return std::string("GetFadeAlpha / GetFadeState missed a written fade");
            }
            if (process->GetFadeState() != FADE_STATE::kNormal || !f4cf::common::fEqual(process->GetFadeAlpha(), 1.0f)) {
                return std::string("ForceFadeToNormal left the fade");
            }
            process->ClearCurrentPackage(*player);
            if (process->GetPackageThatIsRunning()) {
                return std::string("ClearCurrentPackage left a package running");
            }
            return std::nullopt;
        }

#ifdef ENABLE_FALLOUT_VR
        bool isSource(const void* a_source, std::string_view a_event)
        {
            const auto name = classOf(a_source);
            // the C++ name, or the decorated one where the undecoration gives none (.?AV?$EventSource@V...@@@BSTGlobalEvent@@ on VR)
            return !name.starts_with("RE::") && (name.find("EventSource<") != std::string::npos || name.find("?$EventSource@") != std::string::npos) &&
                   name.find(a_event) != std::string::npos && name.find("BSTValueRequestEvent") == std::string::npos;
        }

#ifndef FALLOUT_CROSS_VR
        /**
         * A wand's caster gives its value through GetViewCasterDataRef exactly when the has-value flag sits where
         * ViewCasterUpdateData's size puts it in the wand's value source.
         */
        template <class Wand>
        std::optional<std::string> checkWandValue(Context& ctx, const char* a_name)
        {
            auto* wand = Wand::GetSingleton();
            if (!wand) {
                return std::format("no {}", a_name);
            }
            const auto* valueSource = reinterpret_cast<const std::byte*>(wand->updateEventSource);
            const auto& optional = *reinterpret_cast<const RE::BSTOptional<RE::ViewCasterUpdateData>*>(valueSource + 8);
            const auto* ref = std::addressof(wand->GetViewCasterDataRef());
            const bool inside = reinterpret_cast<const std::byte*>(ref) >= valueSource && reinterpret_cast<const std::byte*>(ref) < valueSource + sizeof(wand->updateEventSource);
            ctx.note(a_name, optional.has_value() ? "value set" : "no value");
            if (optional.has_value() ? ref != std::addressof(optional.value().data) : inside) {
                return std::format("{}'s GetViewCasterDataRef disagrees with the has-value flag", a_name);
            }
            return std::nullopt;
        }
#endif

        /**
         * The global sources are the engine's (RTTI): the secondary pick ref's, and in the VR build the two wand
         * casters', whose values fit ViewCasterUpdateData.
         */
        std::optional<std::string> checkWandEvents(Context& ctx)
        {
            const auto* pick = RE::SecondaryPlayerActivatePickRefEvent::GetEventSource();
            ctx.note("SecondaryPlayerActivatePickRefEvent source", classOf(pick));
            if (!isSource(pick, "SecondaryPlayerActivatePickRefEvent")) {
                return std::string("the source isn't BSTGlobalEvent::EventSource<SecondaryPlayerActivatePickRefEvent>");
            }
#ifndef FALLOUT_CROSS_VR
            const auto* primary = RE::PrimaryWandViewCasterUpdateEvent::GetEventSource();
            const auto* secondary = RE::SecondaryWandViewCasterUpdateEvent::GetEventSource();
            ctx.note("PrimaryWandViewCasterUpdateEvent source", classOf(primary));
            ctx.note("SecondaryWandViewCasterUpdateEvent source", classOf(secondary));
            if (!isSource(primary, "PrimaryWandViewCasterUpdateEvent") || !isSource(secondary, "SecondaryWandViewCasterUpdateEvent")) {
                return std::string("a wand caster's source isn't the engine's EventSource of its event");
            }
            if (auto error = checkWandValue<RE::ViewCasterPrimaryWand>(ctx, "primary wand")) {
                return error;
            }
            if (auto error = checkWandValue<RE::ViewCasterSecondaryWand>(ctx, "secondary wand")) {
                return error;
            }
#endif
            return std::nullopt;
        }
#endif
    }

    REBENCH_PROBE("R7", "vr-cell-refr", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESObjectREFR::GetRefPersists is true for the player; TESObjectCELL::GetWorldSpace is null for an interior, the player's worldspace outside",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkCellAndRef(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the player persists; the cell's worldspace fits");
        });

    REBENCH_PROBE("R7", "vr-process", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "AIProcess::GetFadeState / GetFadeAlpha read the player's high process fade; ForceFadeToNormal restores it; ClearCurrentPackage leaves no package",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkProcess(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the fade reads, restores, and the package clears");
        });

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("R7", "vr-wand-events", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "VR: SecondaryPlayerActivatePickRefEvent's and the wand casters' global sources are the engine's (RTTI); the wands' values fit ViewCasterUpdateData",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkWandEvents(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the VR event sources are the engine's; the wands' values fit");
        });
#endif
}
