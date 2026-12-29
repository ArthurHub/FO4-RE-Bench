// Round 21 (r21), the rest seen: bindings the other R21 probes don't call. Their watches are written at plugin load, so
// they see the engine's own calls while the session loads and the other probes play their scenes.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r21_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;

        /**
         * One watched binding: why a call isn't what the binding says, or nothing. Asked right after the call, while its
         * arguments still live, for the first calls only.
         */
        struct Watched
        {
            re::WatchSpec spec;
            std::function<std::string(const Call&)> why;
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::mutex lock;
            std::string wrong;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class T>
        const T* arg(const Call& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<const T*>(a_call.args[a_index]);
        }

        std::string isClass(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == a_class ? "" : std::format("argument {} is a {}, not a {}", a_index, name, a_class);
        }

        std::string isReference(const Call& a_call, const std::size_t a_index)
        {
            const auto name = className(arg<void>(a_call, a_index));
            // the classes of TESObjectREFR and what derives from it
            static constexpr std::array REFERENCES{ "TESObjectREFR", "Actor", "PlayerCharacter", "Hazard", "Explosion" };
            const bool is = name.ends_with("Projectile") || std::ranges::any_of(REFERENCES, [&](const char* a_class) {
                return name == a_class;
            });
            return is ? "" : std::format("argument {} is a {}, not a reference", a_index, name);
        }

        /**
         * Whether an argument is a form the game has loaded.
         */
        std::string isForm(const Call& a_call, const std::size_t a_index)
        {
            const auto* form = arg<RE::TESForm>(a_call, a_index);
            const auto name = className(form);
            return form && name != "?" && RE::TESForm::GetFormByID(form->GetFormID()) == form ? "" : std::format("argument {} is a {}, not a loaded form", a_index, name);
        }

        /**
         * Whether an argument is an object of the scene graph: its NiRTTI chain ends in NiAVObject.
         */
        std::string isScene(const Call& a_call, const std::size_t a_index)
        {
            const auto* object = arg<RE::NiObject>(a_call, a_index);
            const auto name = className(object);
            if (!object || name == "?") {
                return std::format("argument {} is no object", a_index);
            }
            for (const auto* rtti = object->GetRTTI(); rtti; rtti = rtti->GetBaseRTTI()) {
                if (std::string_view(rtti->GetName()) == "NiAVObject") {
                    return "";
                }
            }
            return std::format("argument {} is a {}, not a scene object", a_index, name);
        }

        std::string is(const Call& a_call, const std::size_t a_index, const void* a_want, const std::string_view a_what)
        {
            return arg<void>(a_call, a_index) == a_want ? "" : std::format("argument {} isn't {}", a_index, a_what);
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string isUnder(const Call& a_call, const std::size_t a_index, const std::uint32_t a_end)
        {
            const auto value = static_cast<std::uint32_t>(a_call.args[a_index]);
            return value < a_end ? "" : std::format("argument {} is {}, not under {}", a_index, value, a_end);
        }

        std::string isByteCode(const Call& a_call)
        {
            return a_call.args[1] && std::memcmp(arg<void>(a_call, 1), "DXBC", 4) == 0 ? "" : "it isn't given a compiled shader";
        }

        /**
         * The first of some answers that names something wrong.
         */
        std::string first(const std::initializer_list<std::string> a_answers)
        {
            for (const auto& answer : a_answers) {
                if (!answer.empty()) {
                    return answer;
                }
            }
            return {};
        }

        std::uintptr_t at(const std::uint64_t a_og, const std::uint64_t a_ng)
        {
            return REL::Relocation<std::uintptr_t>{ REL::RelocationID(a_og, a_ng) }.address();
        }

        std::uintptr_t vrAt(const std::uint64_t a_og, const std::uint64_t a_ng, const std::uint64_t a_vr)
        {
            return REL::Relocation<std::uintptr_t>{ REL::VariantID(a_og, a_ng, a_vr) }.address();
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "Actor::SetEssentialDown", .function = at(513258, 2230033), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "Actor::SetSwimming", .function = at(987127, 2230399), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its second argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::ClearRunOncePackage", .function = at(500728, 2232345), .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), arg<RE::Actor>(c, 1)->currentProcess == arg<RE::AIProcess>(c, 0) ? "" : "it isn't the actor's own process" });
                    } },
                { { .binding = "TESNPC::AddHeadPart", .function = at(735660, 2207430), .prologues = { "4488442418", "405556574157", "405556574157", "4488442418" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESNPC"), isClass(c, 1, "BGSHeadPart") });
                    } },
                { { .binding = "TESActorBaseData::SetFactionRank", .function = at(1347036, 2192899), .prologues = { "48895C2410", "405355564155", "405355564155", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first(
                            { c.args[1] && c.args[1] <= 0xFFFFFFFF ? "" : isClass(c, 1, "TESFaction"), static_cast<std::int8_t>(c.args[2]) >= -4 ? "" : "its rank is under -4" });
                    } },
                { { .binding = "TESObjectREFR::DamageObject",
                      .function = at(771685, 2200750),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), std::isfinite(c.floats[0]) ? "" : "its damage isn't a number" });
                    } },
                { { .binding = "CombatFormulas::CalcCombatWeaponDPS",
                      .function = at(102673, 2209005),
                      .prologues = { "4889742418", "4889742418", "4889742418", "4889742418" },
                      .shape = re::WatchShape::FloatResult },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? isForm(c, 0) : "", std::isfinite(c.floats[0]) && c.floats[0] >= 0.0F ? "" : std::format("it gives {}", c.floats[0]) });
                    } },
                { { .binding = "PowerArmor::InitiatePowerArmorEnter", .function = at(1467328, 2219441), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "TESTopicInfo::GetPrompt", .function = at(1435199, 2208446), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "TESTopicInfo");
                    } },
                { { .binding = "FavoritesManager::SetQuickkeyItem",
                      .function = at(1405302, 2248747),
                      .prologues = { "44894C2420", "405541564883EC38", "405541564883EC38", "44894C2420" } },
                    [](const Call& c) -> std::string {
                        return first(
                            { is(c, 0, RE::FavoritesManager::GetSingleton(), "the favorites manager"), static_cast<std::int32_t>(c.args[3]) >= -2 ? "" : "its slot is under -2" });
                    } },
                { { .binding = "Inventory3DManager::LoadInventoryItem", .function = at(75489, 2249088), .prologues = { "44894C2420", "48895C2410", "48895C2410", "44894C2420" } },
                    [](const Call& c) -> std::string {
                        return isForm(c, 1);
                    } },
                { { .binding = "Inventory3DManager::UnloadInventoryItem",
                      .function = at(524897, 2249089),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? "" : "it has no manager";
                    } },
                { { .binding = "Inventory3DManager::RotateModel",
                      .function = at(1210026, 2249111),
                      .prologues = { "4C8BDC49897B20", "4C8BDC5556", "4C8BDC5556", "4C8BDC49897B20" } },
                    [](const Call& c) -> std::string {
                        return std::abs(arg<RE::NiPoint2>(c, 1)->x) < 1000.0F && std::abs(arg<RE::NiPoint2>(c, 1)->y) < 1000.0F ? "" : "its input isn't a turn";
                    } },
                { { .binding = "PipboyInventoryMenu::PlayHolotape",
                      .function = at(634650, 2224169),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "BGSNote");
                    } },
                { { .binding = "DialogueMenuUtils::SetButtonText", .function = at(643840, 2249662), .prologues = { "48896C2410", "48895C2408", "48895C2408", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        // R22/fix-hud-queue asks for a fifth button on purpose, with the menu closed
                        const bool isOwnCall = !RE::UI::GetSingleton()->GetMenuOpen<RE::DialogueMenu>();
                        return ((c.args[0] & 0xFF) < 4 || isOwnCall) && c.args[1] ? "" : std::format("its button is {}", c.args[0] & 0xFF);
                    } },
                { { .binding = "DialogueMenuUtils::ShowButtons",
                      .function = vrAt(191452, 2249663, 0x13395E0),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call&) -> std::string {
                        // R22/fix-hud-queue calls it once a run with the menu closed
                        static std::atomic<std::uint32_t> s_ownCalls{ 0 };
                        return RE::UI::GetSingleton()->GetMenuOpen<RE::DialogueMenu>() || ++s_ownCalls <= 3 ? "" : "the dialogue menu isn't open";
                    } },
                { { .binding = "PowerArmorGeometry::UpdatePowerArmorHUD",
                      .function = at(1511766, 2248874),
                      .prologues = { "405356574883EC70", "405356574881ECB0000000", "405356574881ECC0000000", "4055534156" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::PowerArmorGeometry::GetSingleton(), "the power armor geometry");
                    } },
                { { .binding = "RadioManager::RegisterRadioReceiver",
                      .function = at(296379, 2227664),
                      .prologues = { "405356574155", "4053555657", "4053555657", "405356574155" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[1] ? "" : "it has no receiver data" });
                    } },
                { { .binding = "RadioManager::UnregisterRadioReceiver",
                      .function = at(1146467, 2227665),
                      .prologues = { "405341564883EC28", "405341564883EC28", "405341564883EC28", "405341564883EC28" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "PlayerCamera::CollideAndFadeOutActor", .function = at(202079, 2248393), .prologues = { "488BC45553", "488BC45355", "488BC45355", "488BC45553" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::PlayerCamera::GetSingleton(), "the player's camera");
                    } },
                { { .binding = "Workshop::ExtraData::UpdateWirelessConnection",
                      .function = at(811213, 2195004),
                      .prologues = { "4055564883EC48", "48894C2408", "48894C2408", "4055564883EC48" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "Workshop::ExtraData"), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::GetAvailableCount", .function = at(1583245, 2195156), .prologues = { "48895C2408", "4053564157", "4053564157", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isUnder(c, 1, 5000), isUnder(c, 2, 5000), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::RecalculateResources",
                      .function = at(730242, 2194984),
                      .prologues = { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Workshop::CanProduce", .function = at(49501, 2194986), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::ItemNeedsRepair", .function = at(773277, 2195056), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? isReference(c, 0) : "", isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::WorkshopCanScrapRef", .function = at(431436, 2194959), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::CanStoreRef", .function = at(829383, 2195195), .prologues = { "48895C2410", "488BC448895818", "488BC448895818", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::CanStorePlacementItem",
                      .function = vrAt(1188514, 2194963, 0x204660),
                      .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.result, "its answer");
                    } },
                { { .binding = "Workshop::CanSelectPlacementRef",
                      .function = vrAt(1534132, 2194964, 0x2046E0),
                      .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.result, "its answer");
                    } },
                { { .binding = "Workshop::RequestStorePlacementItem",
                      .function = REL::Relocation<std::uintptr_t>{ REL::VariantID(494312, 2194967, 0x204CD0, 4477212) }.address(),
                      .prologues = { "488BC448895808", "48895C2418", "4055574156", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? "" : "it has no context";
                    } },
                { { .binding = "Workshop::RequestScrapRef", .function = at(1402505, 2195194), .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Workshop::MakeReferenceStatic", .function = at(641794, 2195055), .prologues = { "488BC44156", "40564883EC50", "40564883EC50", "488BC44156" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Workshop::SetIsWorkshopItem",
                      .function = vrAt(1064601, 2194972, 0x205080),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its second argument"), c.args[2] ? isReference(c, 2) : "" });
                    } },
                { { .binding = "Workshop::CancelActiveEdit",
                      .function = at(1160715, 2195151),
                      .prologues = { "40555356488D6C24B9", "4053564881EC88000000", "4053564881EC88000000", "40555356488D6C24B9" } },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? "" : "it has no context";
                    } },
                { { .binding = "Workshop::GetStoredItemCount", .function = at(7829, 2194993), .prologues = { "4055574156", "4055564883EC28", "4055564883EC28", "4055574156" } },
                    [](const Call& c) -> std::string {
                        return isForm(c, 0);
                    } },
                { { .binding = "Workshop::CollectLinkedWorkshopContainers",
                      .function = at(911327, 2195116),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no array", isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "BSFaceGenUtils::UpdateFaceCustomizationTexturesOnScene",
                      .function = at(927505, 2209541),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isScene(c, 0), isClass(c, 1, "TESNPC") });
                    } },
                { { .binding = "BSFaceGenUtils::ApplyBlendedSkinTintToObject",
                      .function = at(724640, 2209549),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isScene(c, 0);
                    } },
                { { .binding = "BGSObjectVisibilityManager::AddReference",
                      .function = at(10580, 2194272),
                      .prologues = { "4C8BDC5553", "40555356488D6C2480", "40555356488D6C2480", "4C8BDC5553" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BGSObjectVisibilityManager::GetSingleton(), "the visibility manager"), isReference(c, 1) });
                    } },
                { { .binding = "BGSObjectVisibilityManager::RemoveReference",
                      .function = at(1099652, 2194273),
                      .prologues = { "40574883EC30", "40534883EC20", "40534883EC20", "40574883EC30" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BGSObjectVisibilityManager::GetSingleton(), "the visibility manager"), isReference(c, 1) });
                    } },
                { { .binding = "bhkCharacterController::SetCollisionGroup",
                      .function = at(801609, 2278192),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ className(arg<void>(c, 0)).starts_with("bhkChar") ? "" : "it is a " + className(arg<void>(c, 0)), isUnder(c, 1, 0x10000) });
                    } },
                { { .binding = "BSGraphics::Renderer::UpdateStructuredBuffer",
                      .function = at(402301, 2276904),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        const auto* buffer = arg<RE::BSGraphics::StructuredBuffer>(c, 1);
                        if (!buffer || !c.args[2]) {
                            return "it has no buffer or no data";
                        }
                        // the call waits for the buffer's requests, so its D3D buffer is there
                        const auto count = static_cast<std::uint32_t>(c.args[4]);
                        return first({ is(c, 0, RE::BSGraphics::Renderer::GetSingleton(), "the renderer"),
                            isUnder(c, 3, 0x1000),
                            buffer->buffer && buffer->refCount > 0 ? "" : "the buffer has no D3D buffer or no reference",
                            count <= buffer->elementCount ? "" : std::format("{} elements for a buffer of {}", count, buffer->elementCount) });
                    } },
                { { .binding = "BSGraphics::Renderer::CreateVertexShaderFromBuffer",
                      .function = at(1385342, 2276944),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BSGraphics::Renderer::GetSingleton(), "the renderer"), isByteCode(c) });
                    } },
                { { .binding = "BSGraphics::Renderer::CreatePixelShaderFromBuffer",
                      .function = at(798751, 2276950),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BSGraphics::Renderer::GetSingleton(), "the renderer"), isByteCode(c) });
                    } },
                { { .binding = "bhkUtilFunctions::ScaleShape", .function = at(401718, 2278116), .prologues = { "48895C2420", "4889742418", "4889742418", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return className(arg<void>(c, 0)).starts_with("hknp") && (!c.result || className(reinterpret_cast<const void*>(c.result)).starts_with("hknp"))
                                   ? ""
                                   : "it doesn't make a shape of a shape";
                    } },
                { { .binding = "BSPrecomputedVisibility::MultiCellVisibilityData::RegisterDynamicObject",
                      .function = at(272586, 2317373),
                      .prologues = { "405641554156", "405641554156", "405641554156", "405641554156" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton(), "the visibility data"), isScene(c, 1) });
                    } },
                { { .binding = "BSPrecomputedVisibility::MultiCellVisibilityData::UnregisterDynamicObject",
                      .function = at(697930, 2317374),
                      .prologues = { "405641554156", "405641554156", "405641554156", "405641554156" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton(), "the visibility data"), isScene(c, 1) });
                    } },
                { { .binding = "BSShaderManager::SetExternalEmittanceRecurse",
                      .function = at(591313, 2316545),
                      .prologues = { "4883EC284885C9", "4883EC284885C9", "4883EC284885C9", "4883EC284885C9" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? isScene(c, 0) : "", !c.args[1] || std::isfinite(arg<RE::NiColor>(c, 1)->r) ? "" : "its color isn't one" });
                    } },
                { { .binding = "BSTempEffectParticle::Spawn",
                      .function = at(1201446, 2212101),
                      .prologues = { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? isClass(c, 0, "TESObjectCELL") : "",
                            c.result ? (className(reinterpret_cast<const void*>(c.result)) == "BSTempEffectParticle" ? "" : "it gives no particle effect") : "" });
                    } },
                { { .binding = "BSTextureSet::GetTextureFileID", .function = at(143275, 2316317), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ className(arg<void>(c, 0)).ends_with("TextureSet") ? "" : "it is a " + className(arg<void>(c, 0)), isUnder(c, 1, 12) });
                    } },
                { { .binding = "ImageSpaceManager::ResetToBaseData",
                      .function = at(1438195, 2316610),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "40534881ECD0000000" } },
                    [](const Call& c) -> std::string {
                        return RE::ImageSpaceManager::GetSingleton() ? is(c, 0, RE::ImageSpaceManager::GetSingleton(), "the image space manager") : "";
                    } },
                { { .binding = "Precipitation::RenderOcclusionMap",
                      .function = at(1114882, 2208812),
                      .prologues = { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" } },
                    [](const Call&) -> std::string {
                        return RE::Sky::GetSingleton() ? "" : "there is no sky";
                    } },
                { { .binding = "Precipitation::FlushAll", .function = at(258883, 2208821), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::Sky::GetSingleton()->precip, "the sky's precipitation");
                    } },
                { { .binding = "ProcessLists::FinishShaderEffect",
                      .function = at(631860, 2234097),
                      .prologues = { "405641554883EC48", "40564883EC40", "40564883EC40", "405641554883EC48" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::ProcessLists::GetSingleton(), "the process lists"), isReference(c, 1), c.args[2] ? isClass(c, 2, "TESEffectShader") : "" });
                    } },
                { { .binding = "ShadowSceneNode::RemoveLight(NiLight*)",
                      .function = at(1158402, 2317463),
                      .prologues = { "4C8BC24C8BC9", "4C8BC24885D2", "4C8BC24885D2", "4C8BC24C8BC9" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ShadowSceneNode"), c.args[1] ? isScene(c, 1) : "" });
                    } },
                { { .binding = "ShadowSceneNode::SetSunLight", .function = at(803964, 2317477), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ShadowSceneNode"),
                            c.args[1] ? isClass(c, 1, "NiDirectionalLight") : "",
                            c.args[1] && (!arg<RE::ShadowSceneNode>(c, 0)->sunLight || arg<RE::ShadowSceneNode>(c, 0)->sunLight->light.get() != arg<RE::NiLight>(c, 1))
                                ? "sunLight isn't around the light it was given"
                                : "" });
                    } },
                { { .binding = "Sky::PerformWeatherStateOp", .function = at(1027820, 2208834), .prologues = { "48895C2418", "4053555657", "4053555657", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::Sky::GetSingleton(), "the sky"), isUnder(c, 1, 3) });
                    } },
                { { .binding = "TESObjectLIGH::SwitchLight", .function = at(1360621, 2198253), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "TESObjectREFR::RemoveLight", .function = at(162205, 2200909), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "TESObjectREFR::AddWaterRefToWaterSystem",
                      .function = at(1524174, 2201187),
                      .prologues = { "41564883EC40", "41564883EC40", "41564883EC40", "41564883EC40" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "TESObjectREFR::RemoveWaterRefFromWaterSystem",
                      .function = at(805657, 2201188),
                      .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "TESDataHandler::CreateBarterContainer", .function = at(1006600, 2192332), .prologues = { "4C89442418", "4889542410", "4889542410", "4C89442418" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::TESDataHandler::GetSingleton(), "the data handler");
                    } },
                { { .binding = "GameVM::DumpRunningStacksToLog",
                      .function = at(308336, 2251333),
                      .prologues = { "488BC4564883EC60", "40534883EC50", "40534883EC50", "488BC4564883EC60" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::GameVM::GetSingleton(), "the VM");
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::RequestPreload",
                      .function = at(870294, 2199269),
                      .prologues = { "48895C2410", "4055535657", "4055535657", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        // an interior comes with its cell's ID and no worldspace
                        return first({ c.args[0] && !c.args[3] ? "" : isClass(c, 3, "TESWorldSpace"), isUnder(c, 5, 8) });
                    } },
                { { .binding = "TESObjectCELL::ClearPreCalcedData",
                      .function = at(1444398, 2200368),
                      .prologues = { "40564883EC20", "40564883EC20", "40564883EC20", "40564883EC20" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "TESObjectCELL");
                    } },
                { { .binding = "TESObjectCELL::LoadAllTempData", .function = at(657440, 2200376), .prologues = { "40564883EC40", "40574883EC40", "40574883EC40", "40564883EC40" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESObjectCELL"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "hkbStateMachine::setCurrentStateID",
                      .function = at(656742, 2260972),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return className(arg<void>(c, 0)) == "hkbStateMachine" ? "" : "it isn't called on a state machine";
                    } },
                { { .binding = "VATS::QuitVATSPlayback", .function = at(1522578, 2237192), .prologues = { "48895C2410", "405341544883EC48", "405341544883EC48", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no manager",
                            isBool(c.args[1], "its second argument"),
                            isBool(c.args[2], "its third argument"),
                            isBool(c.args[3], "its fourth argument") });
                    } },
                { { .binding = "SendHUDMessage::ShowPerkVaultBoyOnHUD", .function = at(1356846, 2222475), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ arg<RE::BSFixedString>(c, 0)->empty() ? "it has no clip" : "", c.args[1] ? isClass(c, 1, "BGSSoundDescriptorForm") : "" });
                    } },
                { { .binding = "ModelLoader::QueueHead", .function = at(283657, 2191866), .prologues = { "4C8BDC534156", "4C8BDC534156", "4C8BDC534156", "4C8BDC534156" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::ModelLoader::GetSingleton(), "the model loader"), isUnder(c, 3, 8) });
                    } },
                { { .binding = "LooksMenuUtils::ShowLooksMenu", .function = at(411372, 2223366), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "PlayerCamera::StartBleedoutMode",
                      .function = at(512200, 2248380),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::PlayerCamera::GetSingleton(), "the player's camera");
                    } },
                { { .binding = "PlayerCamera::StopBleedoutMode", .function = at(857699, 2248381), .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::PlayerCamera::GetSingleton(), "the player's camera"), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "PlayerCamera::Force1stPerson", .function = at(110083, 2248340), .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::PlayerCamera::GetSingleton(), "the player's camera");
                    } },
                { { .binding = "PlayerCamera::Force3rdPerson", .function = at(162201, 2248348), .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::PlayerCamera::GetSingleton(), "the player's camera");
                    } },
                { { .binding = "PowerUtils::ItemGeneratesPower",
                      .function = at(1068273, 2195079),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PowerUtils::IsWithinRadiatorRange", .function = at(453585, 2195085), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PowerUtils::ConnectToRadiator", .function = at(1516679, 2195090), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isClass(c, 2, "Workshop::ExtraData") });
                    } },
                { { .binding = "Workshop::CalculatePowerRating", .function = at(63358, 2194985), .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Workshop::ExtraData::RemoveItem",
                      .function = at(1456203, 2194997),
                      .prologues = { "4889542410", "488BC448895010", "488BC448895010", "4889542410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "Workshop::ExtraData"), isReference(c, 1) });
                    } },
                { { .binding = "Workshop::ExtraData::AreDirectlyConnected",
                      .function = at(492898, 2195000),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "Workshop::ExtraData"), isReference(c, 1), isReference(c, 2), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::ExtraData::CleanUpEmptyPowerGrids",
                      .function = at(327965, 2195016),
                      .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "Workshop::ExtraData");
                    } },
                { { .binding = "HUDComponentBase::EnableWidgetDisplayMS",
                      .function = at(308508, 2220246),
                      .prologues = { "C681F100000000", "C681F100000000", "C681F100000000", "C681F100000000" } },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? "" : "it has no component";
                    } },
                { { .binding = "TESWaterSystem::RemoveWater", .function = at(1284068, 2213937), .prologues = { "4053555657", "405356574155", "405356574155", "4053555657" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::TESWaterSystem::GetSingleton(), "the water system"), c.args[1] ? isScene(c, 1) : "", isBool(c.result, "its answer") });
                    } },
            };
        }

        std::vector<std::unique_ptr<Judged>>& judgedCalls()
        {
            static std::vector<std::unique_ptr<Judged>> judged;
            return judged;
        }

        /**
         * Writes the watches, once a session, and has each judge its first calls while they run.
         */
        std::vector<Watched>& watchAll(const bool a_atLoad)
        {
            static auto bindings = watchedBindings();
            auto& judged = judgedCalls();
            if (!judged.empty()) {
                return bindings;
            }
            for (const auto& binding : bindings) {
                auto& own = *judged.emplace_back(std::make_unique<Judged>());
                auto& watch = re::installWatch(binding.spec, a_atLoad);
                if (!watch.written()) {
                    continue;
                }
                watch.setAfter([&own, why = binding.why](const Call& a_call) {
                    if (own.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                        return;
                    }
                    const auto wrong = why(a_call);
                    const std::scoped_lock lock(own.lock);
                    if (wrong.empty()) {
                        ++own.held;
                    } else if (own.wrong.empty()) {
                        own.wrong = wrong;
                    }
                });
            }
            return bindings;
        }

        Step watch(Context& ctx)
        {
            const auto& bindings = watchAll(false);
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::uint32_t seen = 0;
            std::string wrong;
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                const auto& installed = re::installWatch(bindings[i].spec);
                const std::string name(bindings[i].spec.binding);
                if (!installed.written()) {
                    ctx.note(name, "no hook: " + installed.failure());
                    continue;
                }
                auto& judged = *judgedCalls()[i];
                const std::scoped_lock lock(judged.lock);
                ctx.note(name, std::format("{} calls", installed.calls()));
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} bindings seen, each called as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R21", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of bindings no other probe calls, since the game started, each judged by its arguments while it ran: run it after the "
                           "scenes that make them",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
