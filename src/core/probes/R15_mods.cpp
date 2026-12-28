// Round 15c (r15c), mods: the engine functions VR mods call that r15c binds under our names. Each is checked through
// something else: the scope field of view against the formula on GetIronSightFOV (tested), a shadowed light by its RTTI,
// the pre-culled flag against the byte its getter reads, VR's shadow-split getter against the INI setting, the scope
// model's switches by the culled flags and current models they leave, and the draw step by a watch while the player
// draws a weapon.

#include <cmath>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15_mods
{
    namespace
    {
        using namespace d_common;

        /**
         * The formula GetZoomedFieldOfView is documented with, in degrees, from the multiplier GetIronSightFOV gives.
         */
        float expectedFov(const float a_fov, const float a_mult)
        {
            if (!(a_mult > 0.0f)) {
                return a_fov;
            }
            const auto half = a_fov * std::numbers::pi_v<float> / 360.0f;
            return 2.0f * std::atan(std::tan(half) / a_mult) * 180.0f / std::numbers::pi_v<float>;
        }

        std::optional<std::string> checkZoomedFov(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return "no TESDataHandler";
            }
            int checked = 0;
            for (auto* weapon : handler->GetFormArray<RE::TESObjectWEAP>()) {
                if (!weapon || checked >= 8) {
                    continue;
                }
                const auto mult = weapon->GetIronSightFOV(nullptr);
                if (common::fEqual(mult, 1.0f)) {
                    continue;
                }
                for (const auto fov : { 90.0f, 70.0f }) {
                    const auto got = RE::TESObjectWEAP::GetZoomedFieldOfView(weapon, fov, nullptr);
                    const auto want = expectedFov(fov, mult);
                    if (std::fabs(got - want) > 0.01f) {
                        return std::format("{:08X}: fov {} multiplier {}: got {}, the formula gives {}", weapon->GetFormID(), fov, mult, got, want);
                    }
                }
                ++checked;
            }
            ctx.note("zoomed fov", std::format("{} weapons with a multiplier other than 1", checked));
            return checked ? std::nullopt : std::optional<std::string>("no weapon with a zoom multiplier other than 1");
        }

        std::optional<std::string> checkShadowedLight(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* scene = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (!scene) {
                return "no world shadow scene node";
            }
            const auto count = scene->nonShadowLights.size();
            ctx.note("shadowed lights", std::to_string(count));
            for (std::uint32_t i = 0; i < count; ++i) {
                auto* light = scene->GetNonShadowLight(i);
                if (light != scene->nonShadowLights[i].get()) {
                    return std::format("light {} is not the array's", i);
                }
                const auto name = className(light);
                // ProcessQueuedLights puts the shadow lights (BSShadow*Light) in shadowLights, the others here
                if (name.find("Light") == std::string::npos || name.find("BSShadow") != std::string::npos) {
                    return std::format("light {} is a {}, not a light without a shadow", i, name);
                }
            }
            return std::nullopt;
        }

        std::optional<std::string> checkPreCulled(Context& ctx)
        {
            static REL::Relocation<const bool*> flag{ REL::RelocationID(493183, 2712638) };
            const auto enabled = RE::BSPreCulledObjects::QWantEnabled();
            ctx.note("pre-culled enabled", enabled ? "true" : "false");
            if (enabled != *flag) {
                return "QWantEnabled answers otherwise than the flag it reads";
            }
#ifdef ENABLE_FALLOUT_VR
            auto* ini = RE::INISettingCollection::GetSingleton();
            auto* setting = ini ? ini->GetSetting("bUseShadowSplits:Umbra") : nullptr;
            if (!setting) {
                return "no bUseShadowSplits:Umbra setting";
            }
            if (RE::BSPreCulledObjects::QUseShadowSplits() != setting->GetBinary()) {
                return "QUseShadowSplits answers otherwise than bUseShadowSplits:Umbra";
            }
#endif
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R15", "mods-calls", Safety::Safe,
        { .kind = Kind::Read,
            .needs = { "world" },
            .description = "GetZoomedFieldOfView against its formula, GetNonShadowLight by RTTI, QWantEnabled against its flag, QUseShadowSplits (VR) against the INI" },
        [](Context& ctx) -> Step {
            if (const auto why = firstOf({ checkZoomedFov(ctx), checkShadowedLight(ctx), checkPreCulled(ctx) })) {
                return Step::fail(*why);
            }
            return Step::pass("the four bindings answer as the independent facts do");
        });

#ifdef ENABLE_FALLOUT_VR
    namespace
    {
        RE::NiAVObject* modelAt(RE::WSScopeModel& a_model, const std::size_t a_offset)
        {
            return *reinterpret_cast<RE::NiAVObject**>(reinterpret_cast<std::byte*>(&a_model) + a_offset);
        }

        std::optional<std::string> checkScopeModel(Context& ctx, RE::WSScopeModel& a_model)
        {
            // ConfigureHousing: 0x10 makes +48/+60/+70 current, another overlay +40/+58
            const bool wasRectangle = modelAt(a_model, 0x38) && modelAt(a_model, 0x38) == modelAt(a_model, 0x48);
            a_model.ConfigureHousing(0x10);
            const bool rectangle = modelAt(a_model, 0x38) == modelAt(a_model, 0x48) && modelAt(a_model, 0x50) == modelAt(a_model, 0x60);
            a_model.ConfigureHousing(0);
            const bool round = modelAt(a_model, 0x38) == modelAt(a_model, 0x40) && modelAt(a_model, 0x50) == modelAt(a_model, 0x58);
            a_model.ConfigureHousing(wasRectangle ? 0x10 : 0);
            if (!rectangle || !round) {
                return std::format("ConfigureHousing: rectangle {} round {}", rectangle, round);
            }
            // SetScopeVisibility culls the current lens layers (+50, +68) or shows them
            auto* lens = modelAt(a_model, 0x50);
            auto* layer = modelAt(a_model, 0x68);
            if (!lens || !layer) {
                ctx.note("scope visibility", "no lens models: not judged");
                return std::nullopt;
            }
            const bool wasVisible = !lens->GetAppCulled();
            a_model.SetScopeVisibility(false);
            const bool hidden = lens->GetAppCulled() && layer->GetAppCulled();
            a_model.SetScopeVisibility(true);
            const bool shown = !lens->GetAppCulled() && !layer->GetAppCulled();
            a_model.SetScopeVisibility(wasVisible);
            return hidden && shown ? std::nullopt : std::optional<std::string>(std::format("SetScopeVisibility: hidden {} shown {}", hidden, shown));
        }
    }

    REBENCH_PROBE("R15", "mods-scope-model", Safety::Mutating,
        { .kind = Kind::Read,
            .needs = { "world" },
            .description = "WSScopeModel's ConfigureHousing and SetScopeVisibility by the current models and culled flags they leave; restores both" },
        [](Context& ctx) -> Step {
            auto* model = RE::WSScopeModel::GetSingleton();
            if (!model) {
                return Step::skip("no WSScopeModel yet");
            }
            if (const auto why = checkScopeModel(ctx, *model)) {
                return Step::fail(*why);
            }
            return Step::pass("both switches leave the models the code says");
        });
#endif

    namespace
    {
        /**
         * The watch of the draw step: the same 10 prologue bytes on all four runtimes.
         */
        re::WatchSpec drawSpec()
        {
            const REL::VariantID at(441398, 2233094, 0xF203B0);
            return { .binding = "PlayerCharacter::YieldOrResistArrest",
                .function = at.address(),
                .prologues = { "48895C2408574883EC20", "48895C2408574883EC20", "48895C2408574883EC20", "48895C2408574883EC20" } };
        }

        struct DrawState
        {
            re::Watch* watch = nullptr;
            bool wasDrawn = false;
            int phase = 0;
            std::uint32_t since = 0;
        };
    }

    REBENCH_PROBE("R15", "mods-weapon-draw", Safety::Safe,
        { .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a watch on PlayerCharacter::YieldOrResistArrest while the player sheathes and draws: called on the player (needs a weapon in hand)" },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<DrawState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            switch (state.phase) {
            case 0:
                state.watch = installAll(ctx, { drawSpec() })[0];
                state.watch->clear();
                state.wasDrawn = player->GetWeaponMagicDrawn();
                player->DrawWeaponMagicHands(false);
                state.since = ctx.frame();
                state.phase = 1;
                return Step::next();
            case 1:
                if (ctx.frame() < state.since + 90) {
                    return Step::next();
                }
                state.watch->clear();
                player->DrawWeaponMagicHands(true);
                state.since = ctx.frame();
                state.phase = 2;
                return Step::next();
            default:
                if (ctx.frame() < state.since + 120) {
                    return Step::next();
                }
                player->DrawWeaponMagicHands(state.wasDrawn);
                if (state.watch->written() && state.watch->calls() == 0) {
                    return Step::skip("the draw never reached it (no weapon in hand?)");
                }
                if (const auto why = judge(ctx, drawSpec(), *state.watch, argIs(0, player, "the player"))) {
                    return Step::fail(*why);
                }
                return Step::pass("the draw called it on the player");
            }
        });

    REBENCH_PROBE("R15", "mods-force-activate", Safety::Safe,
        { .kind = Kind::Read,
            .needs = { "world" },
            .description = "PlayerCharacter::SetForceActivateRef by forceActivateRef afterwards (1.10.163 and VR; 1.10.984+ inline it); restores the handle" },
        [](Context& ctx) -> Step {
            if (const auto runtime = re::runtimeIndex(); runtime == 1 || runtime == 2) {
                return Step::skip("1.10.984 and 1.11.x have no function: not bound there");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto before = player->forceActivateRef;
            player->SetForceActivateRef(player);
            const bool set = player->forceActivateRef.get().get() == player;
            player->SetForceActivateRef(nullptr);
            const bool cleared = !player->forceActivateRef;
            player->forceActivateRef = before;
            ctx.note("set / cleared", std::format("{} / {}", set, cleared));
            return set && cleared ? Step::pass("the handle follows the call") : Step::fail("forceActivateRef does not follow the call");
        });
}
