// Round 17b (r17b), misc: functions the 1.11.221 PDB names that FO4-CommonLib lacked: BSGFxDisplayObjectScopedUpdate's
// setters, pure CombatFormulas / GamePlayFormulas, BSAudioUtil / BSResource / BSGraphics helpers, BSRandom::Init and
// ExtraLevCreaModifier's getters. Each is checked through something its own code doesn't use: the Flash properties and
// bounds (tested bindings), the formulas' closed forms over the game's settings, the DDS format's own table, Windows'
// module path, the tested GetSurfaceInfo / UnsignedInt / SetLevCreaModifier.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t BOBBY_PIN = 0xA;

        /**
         * A game setting's float, NaN when it is missing or not a float (read by type: the getters assert on a wrong one).
         */
        float gmst(const char* a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting->GetFloat() : std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * A game setting's int, nullopt when it is missing or not an int.
         */
        std::optional<std::int32_t> gmstInt(const char* a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kInt ? std::optional(setting->GetInt()) : std::nullopt;
        }

        bool approx(float a_got, float a_want, float a_tolerance = 1e-4f)
        {
            return std::fabs(a_got - a_want) <= a_tolerance * (std::max)(1.0f, std::fabs(a_want));
        }

        // ---- BSGFxDisplayObjectScopedUpdate on the pause menu's main panel ------------------------------------------------

        /**
         * A display object's Flash property as a number, read through the movie (not through DisplayInfo).
         */
        std::optional<double> number(RE::BSGFxObject& a_object, const char* a_name)
        {
            RE::Scaleform::GFx::Value value;
            if (!a_object.GetMember(a_name, &value) || !value.IsNumber()) {
                return std::nullopt;
            }
            return value.GetNumber();
        }

        std::optional<bool> boolean(RE::BSGFxObject& a_object, const char* a_name)
        {
            RE::Scaleform::GFx::Value value;
            if (!a_object.GetMember(a_name, &value) || !value.IsBoolean()) {
                return std::nullopt;
            }
            return value.GetBoolean();
        }

        struct Shown
        {
            double x, y, rotation, scaleX, scaleY, alpha;
            bool visible;
        };

        std::optional<Shown> shown(RE::BSGFxObject& a_object)
        {
            const auto x = number(a_object, "x");
            const auto y = number(a_object, "y");
            const auto r = number(a_object, "rotation");
            const auto sx = number(a_object, "scaleX");
            const auto sy = number(a_object, "scaleY");
            const auto a = number(a_object, "alpha");
            const auto v = boolean(a_object, "visible");
            if (!x || !y || !r || !sx || !sy || !a || !v) {
                return std::nullopt;
            }
            return Shown{ *x, *y, *r, *sx, *sy, *a, *v };
        }

        /**
         * Puts every property the checks change back to a_original through one scoped update.
         */
        void restore(RE::BSGFxDisplayObject& a_panel, const Shown& a_original)
        {
            RE::BSGFxDisplayObjectScopedUpdate update(a_panel);
            update.SetX(static_cast<float>(a_original.x));
            update.SetY(static_cast<float>(a_original.y));
            update.SetRotation(static_cast<float>(a_original.rotation));
            update.SetXScale(static_cast<float>(a_original.scaleX * 100.0));
            update.SetYScale(static_cast<float>(a_original.scaleY * 100.0));
            update.SetAlpha(static_cast<float>(a_original.alpha * 100.0));
            update.SetVisible(a_original.visible);
        }

        /**
         * One alignment against GetBounds in the space the engine names, when the panel has that member; without it the
         * alignment isn't called (the engine's GetBounds would dereference the missing member) and is noted "not judged".
         */
        std::optional<std::string> checkAlign(Context& ctx, RE::BSGFxDisplayObject& a_panel, const Shown& a_original, bool a_horizontal)
        {
            using H = RE::BSGFxDisplayObjectScopedUpdate::HORIZONTAL_ALIGNMENT;
            using V = RE::BSGFxDisplayObjectScopedUpdate::VERTICAL_ALIGNMENT;
            const char* space = a_horizontal ? "_parent" : "parent";
            const char* axis = a_horizontal ? "x" : "y";
            const double start = a_horizontal ? a_original.x : a_original.y;
            const auto align = [&](int a_mode, float a_position) {
                {
                    RE::BSGFxDisplayObjectScopedUpdate update(a_panel);
                    if (a_horizontal) {
                        update.AlignHorizontal(static_cast<H>(a_mode), a_position);
                    } else {
                        update.AlignVertical(static_cast<V>(a_mode), a_position);
                    }
                }
                const auto moved = number(a_panel, axis);
                restore(a_panel, a_original);
                return moved;
            };
            const char* name = a_horizontal ? "AlignHorizontal" : "AlignVertical";
            if (a_panel.HasMember(space)) {
                const auto bounds = a_panel.GetBounds(space);
                const float low = a_horizontal ? bounds.left : bounds.bottom; // mode 0: left / the bounds' largest y
                const float high = a_horizontal ? bounds.right : bounds.top; // mode 2: right / the bounds' smallest y
                const auto first = align(0, low + 20.0f);
                const float center = a_horizontal ? (bounds.left + bounds.right) * 0.5f : (bounds.top + bounds.bottom) * 0.5f;
                const auto middle = align(1, center + 15.0f);
                const auto last = align(2, high - 6.0f);
                ctx.note(name,
                    std::format("bounds in {} {:.2f} {:.2f} {:.2f} {:.2f}; {} {:.2f} -> {:.2f} / {:.2f} / {:.2f}",
                        space,
                        bounds.left,
                        bounds.right,
                        bounds.top,
                        bounds.bottom,
                        axis,
                        start,
                        first.value_or(-1),
                        middle.value_or(-1),
                        last.value_or(-1)));
                if (!first || std::fabs(*first - (start + 20.0)) > 0.1 || !middle || std::fabs(*middle - (start + 15.0)) > 0.1 || !last || std::fabs(*last - (start - 6.0)) > 0.1) {
                    return std::format("{} didn't put the edge at the position by {}'s bounds", name, space);
                }
                return std::nullopt;
            }
            // the engine's GetBounds reads the member's object unchecked: aligning a panel without it crashes the game
            ctx.note(name, std::format("not judged: the panel has no member {} (the engine's GetBounds would read garbage)", space));
            return std::nullopt;
        }

        /**
         * AlignHorizontal on a clip of the probe's own, for a panel without "_parent" (AS3 clips have "parent"; the
         * engine's AlignHorizontal reads "_parent" unchecked): a dynamic flash.display.MovieClip with a 40 x 30 rectangle,
         * added to the panel, whose "_parent" member is set to the panel. Judged as checkAlign judges, then removed.
         */
        std::optional<std::string> alignOwnClip(Context& ctx, RE::IMenu& a_menu, RE::BSGFxDisplayObject& a_panel)
        {
            using Value = RE::Scaleform::GFx::Value;
            if (!a_menu.uiMovie) {
                return "the menu has no movie for the probe's clip";
            }
            Value clip;
            a_menu.uiMovie->CreateObject(&clip, "flash.display.MovieClip");
            Value graphics;
            if (!clip.IsDisplayObject() || !clip.GetMember("graphics", &graphics) || !graphics.IsObject()) {
                return "CreateObject(flash.display.MovieClip) gave no clip with graphics";
            }
            const std::array<Value, 1> fill{ Value(0x808080u) };
            const std::array<Value, 4> rect{ Value(0.0), Value(0.0), Value(40.0), Value(30.0) };
            graphics.Invoke("beginFill", nullptr, fill.data(), fill.size());
            graphics.Invoke("drawRect", nullptr, rect.data(), rect.size());
            graphics.Invoke("endFill");
            Value panelValue(static_cast<const Value&>(a_panel));
            const bool added = panelValue.Invoke("addChild", nullptr, &clip, 1);
            clip.SetMember("x", Value(10.0));
            const bool named = clip.SetMember("_parent", panelValue);
            std::optional<std::string> outcome;
            {
                RE::BSGFxDisplayObject own(clip);
                const auto original = shown(own);
                ctx.note("AlignHorizontal's clip", std::format("added {}, _parent set {}, has _parent {}", added, named, own.HasMember("_parent")));
                if (!added || !named || !own.HasMember("_parent") || !original) {
                    outcome = "the probe's clip wasn't added to the panel or took no _parent member";
                } else {
                    outcome = checkAlign(ctx, own, *original, true);
                }
            }
            panelValue.Invoke("removeChild", nullptr, &clip, 1);
            return outcome;
        }

        Step checkScopedUpdate(Context& ctx)
        {
            const auto ui = RE::UI::GetSingleton();
            const auto menu = ui->GetMenuOpen<RE::PauseMenu>() ? ui->GetMenu<RE::PauseMenu>() : nullptr;
            if (!menu) {
                return Step::fail("PauseMenu isn't open");
            }
            auto* panel = menu->GetMember(&RE::StartMenuBase::mainPanel).get();
            if (!panel) {
                return Step::fail("PauseMenu has no main panel");
            }
            const auto original = shown(*panel);
            if (!original) {
                return Step::fail("the main panel lacks one of x, y, rotation, scaleX, scaleY, alpha, visible");
            }
            ctx.note("panel",
                std::format("x {:.2f} y {:.2f} rotation {:.2f} scale {:.3f} {:.3f} alpha {:.3f} visible {}",
                    original->x,
                    original->y,
                    original->rotation,
                    original->scaleX,
                    original->scaleY,
                    original->alpha,
                    original->visible));
            const auto fail = [&](std::string a_why) {
                restore(*panel, *original);
                return Step::fail(std::move(a_why));
            };

            // position and rotation
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                update.SetX(static_cast<float>(original->x + 12.0));
                update.SetY(static_cast<float>(original->y - 7.0));
                update.SetRotation(static_cast<float>(original->rotation + 5.0));
            }
            auto now = shown(*panel);
            restore(*panel, *original);
            if (!now || std::fabs(now->x - (original->x + 12.0)) > 0.1 || std::fabs(now->y - (original->y - 7.0)) > 0.1 ||
                std::fabs(now->rotation - (original->rotation + 5.0)) > 0.05) {
                return fail("SetX(+12) / SetY(-7) / SetRotation(+5) didn't reach the Flash x, y, rotation");
            }

            // scales, in percent
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                update.SetXScale(static_cast<float>(original->scaleX * 125.0));
                update.SetYScale(static_cast<float>(original->scaleY * 80.0));
            }
            now = shown(*panel);
            restore(*panel, *original);
            if (!now || std::fabs(now->scaleX - original->scaleX * 1.25) > 0.01 || std::fabs(now->scaleY - original->scaleY * 0.8) > 0.01) {
                return fail("SetXScale / SetYScale in percent didn't reach scaleX / scaleY");
            }

            // visibility
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                update.SetVisible(!original->visible);
            }
            now = shown(*panel);
            restore(*panel, *original);
            if (!now || now->visible == original->visible) {
                return fail("SetVisible didn't flip the Flash visible");
            }

            // ModifyAlpha: the original alpha in 0..100 plus the delta, clamped, set and returned
            float returned = -1.0f;
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                returned = update.ModifyAlpha(-30.0f);
            }
            now = shown(*panel);
            restore(*panel, *original);
            const float wantAlpha = std::clamp(static_cast<float>(original->alpha * 100.0) - 30.0f, 0.0f, 100.0f);
            ctx.note("ModifyAlpha(-30)", std::format("returned {:.2f}, Flash alpha {:.3f}", returned, now ? now->alpha : -1.0));
            if (!approx(returned, wantAlpha, 1e-3f) || !now || std::fabs(now->alpha - wantAlpha / 100.0) > 0.01) {
                return fail("ModifyAlpha(-30) didn't return or set the clamped alpha");
            }

            // ScaleToHeight: both scales to height / the original height, in percent
            const float originalHeight = panel->initialState.originalHeight;
            if (originalHeight > 1.0f) {
                {
                    RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                    update.ScaleToHeight(originalHeight * 0.5f);
                }
                now = shown(*panel);
                restore(*panel, *original);
                ctx.note("ScaleToHeight(half)", std::format("original height {:.2f}: scale {:.3f} {:.3f}", originalHeight, now ? now->scaleX : -1.0, now ? now->scaleY : -1.0));
                if (!now || std::fabs(now->scaleX - 0.5) > 0.01 || std::fabs(now->scaleY - 0.5) > 0.01) {
                    return fail("ScaleToHeight(half the original height) didn't set both scales to 0.5");
                }
            } else {
                return fail("the panel's original height isn't positive: ScaleToHeight can't be judged");
            }

            for (const bool horizontal : { true, false }) {
                if (horizontal && !panel->HasMember("_parent")) {
                    if (const auto why = alignOwnClip(ctx, *menu, *panel)) {
                        return fail(*why);
                    }
                    continue;
                }
                if (const auto why = checkAlign(ctx, *panel, *original, horizontal)) {
                    return fail(*why);
                }
            }
            const auto back = shown(*panel);
            if (!back || std::fabs(back->x - original->x) > 0.1 || std::fabs(back->alpha - original->alpha) > 0.01 || back->visible != original->visible) {
                return Step::fail("the panel wasn't put back");
            }
            return Step::pass();
        }

        Step scopedUpdate(Context& ctx)
        {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkScopedUpdate });
        }

        // ---- formulas --------------------------------------------------------------------------------------------------

        Step formulas(Context& ctx)
        {
            using namespace RE::CombatFormulas;
            std::string bad;
            const auto expect = [&](std::string_view a_what, float a_got, float a_want) {
                if (!approx(a_got, a_want)) {
                    bad += std::format("{}: {} not {}; ", a_what, a_got, a_want);
                }
            };

            // GetArrowWeaponSpeedMult: 1 at the slow mult, fArrowMinBowVelocity at the fast one, linear and clamped between
            const float slow = gmst("fArrowBowSlowMult"), fast = gmst("fArrowBowFastMult"), minVelocity = gmst("fArrowMinBowVelocity");
            if (std::isnan(slow) || std::isnan(fast) || std::isnan(minVelocity) || common::fEqual(slow, fast)) {
                bad += "arrow speed settings missing or equal; ";
            } else {
                const float k = (1.0f - minVelocity) / (fast - slow);
                for (const float v : { slow - 1.0f, slow, (slow + fast) * 0.5f, fast, fast + 1.0f }) {
                    const float c = (std::max)((std::min)(v, fast), slow);
                    expect(std::format("GetArrowWeaponSpeedMult({})", v), GetArrowWeaponSpeedMult(v), (slow - c) * k + 1.0f);
                }
            }

            // CalcArrowPower
            const float minTime = gmst("fArrowBowMinTime"), drawTime = gmst("fBowDrawTime"), minPower = gmst("fArrowMinPower");
            for (const float speed : { 0.0f, 1.0f, 2.0f }) {
                const float full = (drawTime - minTime) / (speed > 0.0f ? speed : 1.0f);
                for (const float past : { -0.1f, 0.5f, 2.0f }) {
                    const float t = minTime + (past < 0.0f ? past : past * full);
                    const float x = t - minTime;
                    const float want = x <= 0.0f ? minPower : (x >= full ? 1.0f : minPower + (x / full) * (1.0f - minPower));
                    expect(std::format("CalcArrowPower({}, {})", t, speed), CalcArrowPower(t, speed), want);
                }
            }

            // GetScreenSplatterCount: base + damage base + damage x mult, within the random margin, never below 0
            const float splatter = gmst("fBloodSplatterCountBase") + gmst("fBloodSplatterCountDamageBase") + 50.0f * gmst("fBloodSplatterCountDamageMult");
            const float margin = gmst("fBloodSplatterCountRandomMargin");
            const auto low = (std::max)(0, static_cast<std::int32_t>(splatter - margin) - 1);
            const auto high = (std::max)(0, static_cast<std::int32_t>(splatter + margin) + 1);
            for (int i = 0; i < 64; ++i) {
                const auto count = GetScreenSplatterCount(50.0f);
                if (count < low || count > high) {
                    bad += std::format("GetScreenSplatterCount(50) {} outside {}..{}; ", count, low, high);
                    break;
                }
            }
            ctx.note("splatter at 50", std::format("{:.2f} +- {:.2f}", splatter, margin));

            // CalcBlock
            const float ratingBase = gmst("fArmorRatingBase"), ratingMax = gmst("fArmorRatingMax");
            const float m = (ratingMax - ratingBase) * 40.0f * 0.01f + ratingBase;
            const float shield = (m + 10.0f) * 1.5f * gmst("fShieldScalingFactor") + gmst("fShieldBaseFactor");
            const float weapon = m * 1.5f * gmst("fBlockWeaponScaling") + gmst("fBlockWeaponBase");
            const float power = gmst("fBlockPowerAttackMult");
            expect("CalcBlock shield", CalcBlock(1.5f, 40.0f, 10.0f, false, false, false), shield);
            expect("CalcBlock weapon", CalcBlock(1.5f, 40.0f, 10.0f, true, false, false), weapon);
            expect("CalcBlock weapon 2", CalcBlock(1.5f, 40.0f, 10.0f, false, true, false), weapon);
            expect("CalcBlock shield power", CalcBlock(1.5f, 40.0f, 10.0f, false, false, true), shield * power);

            // CalcArmorSkillFactor: the player's settings for the player's owner, the others for null
            expect("CalcArmorSkillFactor(null, 50)", CalcArmorSkillFactor(nullptr, 50.0f), ratingBase + (ratingMax - ratingBase) * 0.5f);
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                const float pcBase = gmst("fArmorRatingPCBase"), pcMax = gmst("fArmorRatingPCMax");
                expect("CalcArmorSkillFactor(player, 50)", CalcArmorSkillFactor(static_cast<RE::ActorValueOwner*>(player), 50.0f), pcBase + (pcMax - pcBase) * 0.5f);
            }

            // GetKnockbackSpeed, GetGrenadeBounceTime
            expect("GetKnockbackSpeed(20)",
                GetKnockbackSpeed(nullptr, 20),
                (20.0f * gmst("fKnockbackDamageMult") + gmst("fKnockbackDamageBase")) * (gmst("fKnockbackAgilMult") * 50.0f + gmst("fKnockbackAgilBase")));
            const float bounceMin = gmst("fCombatGrenadeBounceTimeMin");
            expect("GetGrenadeBounceTime", GetGrenadeBounceTime(nullptr), bounceMin + (gmst("fCombatGrenadeBounceTimeMax") - bounceMin) * 0.5f);

            // GetInitialTargetValue
            {
                const float d = (std::max)(600.0f - gmst("fCombatDistanceMin"), 0.0f) * 0.01f + 1.0f;
                const float want =
                    std::pow(1.0f / d, gmst("fCombatDamageScale")) * ((10.0f - 4.0f) * gmst("fCombatVulnerabilityMod") + (8.0f / 5.0f) * gmst("fCombatRelativeDamageMod"));
                expect("GetInitialTargetValue", GetInitialTargetValue(10.0f, 4.0f, 5.0f, 8.0f, 600.0f), want);
            }

            // GetVATSKillCamera: how often it says yes, against the odds the settings give
            if (const auto offset = gmstInt("iKillCamLevelOffset")) {
                const std::array<std::array<std::uint16_t, 2>, 3> pairs{ { { 10, 10 }, { 1, 30 }, { 50, 1 } } };
                for (const auto& [a, b] : pairs) {
                    const float raw = (std::max)(static_cast<float>(a) * gmst("fKillCamLevelFactor"), static_cast<float>(*offset)) - static_cast<float>(a - b);
                    const float odds = (std::min)((std::max)(raw, 0.0f) * gmst("fKillCamLevelBias"), gmst("fKillCamLevelMaxBias")) + gmst("fKillCamBaseOdds");
                    int yes = 0;
                    constexpr int tries = 400;
                    for (int i = 0; i < tries; ++i) {
                        yes += GetVATSKillCamera(a, b) ? 1 : 0;
                    }
                    const float rate = static_cast<float>(yes) / tries;
                    const float want = std::clamp(odds, 0.0f, 1.0f);
                    ctx.note(std::format("kill camera {} {}", a, b), std::format("odds {:.3f}, {} of {}", odds, yes, tries));
                    if (std::fabs(rate - want) > 0.1f) {
                        bad += std::format("GetVATSKillCamera({}, {}) said yes {} of {} at odds {}; ", a, b, yes, tries, odds);
                    }
                }
            } else {
                bad += "no iKillCamLevelOffset; ";
            }

            // GamePlayFormulas::CalculateEnchantmentCost
            expect("CalculateEnchantmentCost(0, 5, 5)", RE::GamePlayFormulas::CalculateEnchantmentCost(0.0f, 5.0f, 5.0f), 0.0f);
            expect("CalculateEnchantmentCost(10, 3, 4)",
                RE::GamePlayFormulas::CalculateEnchantmentCost(10.0f, 3.0f, 4.0f),
                10.0f + 3.0f * gmst("fEnchantmentPointsMult") + 4.0f * gmst("fEnchantmentEffectPointsMult"));

            if (!bad.empty()) {
                return Step::fail(bad);
            }
            return Step::pass("each formula gives its closed form over the game's settings; the random ones stay in range and say yes at their odds");
        }

        // ---- helpers ---------------------------------------------------------------------------------------------------

        Step helpers(Context& ctx)
        {
            std::string bad;
            for (const float v : { 0.0f, 0.25f, 0.5f, 1.0f }) {
                const float got = RE::BSAudioUtil::AudioVolumeToSlider(v);
                if (!approx(got, std::log10(9.0f * v + 1.0f), 1e-4f)) {
                    bad += std::format("AudioVolumeToSlider({}) {}; ", v, got);
                }
            }
            if (RE::BSResource::QPathSeparator() != '\\') {
                bad += "QPathSeparator isn't a backslash; ";
            }

            // GetModulePath: Windows' path of the executable up to its last backslash
            char exe[520]{};
            char got[520]{};
            REX::W32::GetModuleFileNameA(nullptr, exe, sizeof(exe));
            RE::BSResource::GetModulePath(got, sizeof(got));
            std::string_view path(exe);
            const auto folder = path.substr(0, path.rfind('\\') + 1);
            const bool isFolder = !folder.empty() && std::string_view(got) == folder;
            // not the path itself: the results go into the public repo
            ctx.note("module path", isFolder ? "the executable's folder" : "another");
            if (!isFolder) {
                bad += "GetModulePath isn't the executable's folder; ";
            }

            // GetDXGIFormat: the DDS format's own table (DirectX's DDS documentation)
            using P = RE::BSGraphics::DDS_PIXELFORMAT;
            constexpr auto fourCC = [](char a, char b, char c, char d) {
                return static_cast<std::uint32_t>(a) | (static_cast<std::uint32_t>(b) << 8) | (static_cast<std::uint32_t>(c) << 16) | (static_cast<std::uint32_t>(d) << 24);
            };
            const std::array<std::pair<P, std::uint32_t>, 6> dds{ {
                { P{ 32, 0x41, 0, 32, 0xFF, 0xFF00, 0xFF0000, 0xFF000000 }, 28 }, // RGBA masks: R8G8B8A8_UNORM
                { P{ 32, 0x41, 0, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000 }, 87 }, // BGRA masks: B8G8R8A8_UNORM
                { P{ 32, 0x4, fourCC('D', 'X', 'T', '1'), 0, 0, 0, 0, 0 }, 71 }, // BC1_UNORM
                { P{ 32, 0x4, fourCC('D', 'X', 'T', '5'), 0, 0, 0, 0, 0 }, 77 }, // BC3_UNORM
                { P{ 32, 0x4, fourCC('A', 'T', 'I', '2'), 0, 0, 0, 0, 0 }, 83 }, // BC5_UNORM
                { P{ 32, 0x4, fourCC('Z', 'Z', 'Z', 'Z'), 0, 0, 0, 0, 0 }, 0 }, // unknown
            } };
            for (const auto& [format, want] : dds) {
                const auto result = static_cast<std::uint32_t>(RE::BSGraphics::GetDXGIFormat(format));
                if (result != want) {
                    bad += std::format("GetDXGIFormat (fourCC {:08X}, masks {:X}) {} not {}; ", format.fourCC, format.RBitMask, result, want);
                }
            }

            // GetMipSizes against the tested GetSurfaceInfo, mip by mip
            for (const std::uint8_t format : { std::uint8_t(28), std::uint8_t(71), std::uint8_t(77) }) {
                RE::BSGraphics::TextureHeader header{};
                header.height = 64;
                header.width = 256;
                header.mipCount = 9;
                header.format = format;
                std::array<std::uint32_t, 16> sizes{};
                RE::BSGraphics::GetMipSizes(sizes.data(), header);
                std::uint32_t w = header.width, h = header.height;
                for (std::uint32_t mip = 0; mip < header.mipCount; ++mip) {
                    std::uint32_t total = 0, row = 0;
                    RE::BSGraphics::GetSurfaceInfo(w, h, static_cast<REX::W32::DXGI_FORMAT>(format), &total, &row);
                    if (sizes[mip] != total) {
                        bad += std::format("GetMipSizes format {} mip {}: {} not {}; ", format, mip, sizes[mip], total);
                        break;
                    }
                    w = (std::max)(1u, w / 2);
                    h = (std::max)(1u, h / 2);
                }
            }
            if (!bad.empty()) {
                return Step::fail(bad);
            }
            return Step::pass("the slider is log10(9v + 1); the path separator and module path are Windows'; the DDS table and the mip sizes agree");
        }

        // ---- BSRandom::Init ----------------------------------------------------------------------------------------------

        Step randomInit(Context& ctx)
        {
            const auto draw = [] {
                std::array<std::uint32_t, 8> values{};
                for (auto& value : values) {
                    value = RE::BSRandom::UnsignedInt();
                }
                return values;
            };
            RE::BSRandom::Init(1234);
            const auto first = draw();
            RE::BSRandom::Init(1234);
            const auto again = draw();
            RE::BSRandom::Init(4321);
            const auto other = draw();
            RE::BSRandom::Init(0);
            const auto zero = draw();
            RE::BSRandom::Init(1);
            const auto one = draw();
            // the generator goes on from a seed of the clock: the session isn't left on a fixed sequence
            RE::BSRandom::Init(static_cast<std::uint32_t>(std::chrono::steady_clock::now().time_since_epoch().count()));
            ctx.note("first values", std::format("{:08X} {:08X}, seed 4321 {:08X}", first[0], first[1], other[0]));
            if (first != again) {
                return Step::fail("Init(1234) twice didn't give the same sequence");
            }
            if (first == other) {
                return Step::fail("Init(1234) and Init(4321) gave the same sequence");
            }
            if (zero != one) {
                return Step::fail("Init(0) isn't Init(1)");
            }
            return Step::pass("a seed repeats its sequence through UnsignedInt, two seeds differ, 0 seeds as 1");
        }

        // ---- ExtraLevCreaModifier ----------------------------------------------------------------------------------------

        Step levCrea(Context& ctx)
        {
            struct Placed
            {
                RE::ObjectRefHandle handle;
            };

            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return a_answer;
            };
            if (!placed.handle) {
                auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 100.0f;
                position.y += std::cos(player.data.angle.z) * 100.0f;
                placed.handle = pin ? f4cf::game::placeInWorld(*pin, position, 0.0f) : RE::ObjectRefHandle();
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no bobby pin placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = placed.handle.get();
            auto* list = reference ? reference->extraList.get() : nullptr;
            if (!list) {
                return finish(Step::fail("the placed pin or its extra list is gone"));
            }
            constexpr std::array<const char*, 4> names{ "fLeveledActorMultEasy", "fLeveledActorMultMedium", "fLeveledActorMultHard", "fLeveledActorMultVeryHard" };
            constexpr std::array<std::int32_t, 4> force{ 1, -1, -1, 2 };
            std::string bad;
            for (std::int32_t m = 0; m < 4; ++m) {
                const float want = gmst(names[m]);
                if (!approx(RE::ExtraLevCreaModifier::GetMultiplier(m), want)) {
                    bad += std::format("GetMultiplier({}) isn't {}; ", m, names[m]);
                }
                list->SetLevCreaModifier(m);
                const auto* extra = list->GetByType<RE::ExtraLevCreaModifier>();
                if (!extra || extra->modifier != m) {
                    bad += std::format("SetLevCreaModifier({}) left no extra holding it; ", m);
                    continue;
                }
                if (!approx(extra->GetMultiplier(), want)) {
                    bad += std::format("the extra's GetMultiplier at {} isn't {}; ", m, names[m]);
                }
                if (extra->GetAllBelowForce() != force[m]) {
                    bad += std::format("GetAllBelowForce at {} gave {}; ", m, extra->GetAllBelowForce());
                }
            }
            list->SetLevCreaModifier(4);
            if (!common::fEqual(RE::ExtraLevCreaModifier::GetMultiplier(7), 1.0f)) {
                bad += "GetMultiplier(7) isn't 1; ";
            }
            ctx.note("multipliers", std::format("{} {} {} {}", gmst(names[0]), gmst(names[1]), gmst(names[2]), gmst(names[3])));
            if (!bad.empty()) {
                return finish(Step::fail(bad));
            }
            return finish(
                Step::pass("the multipliers are the four settings, statically and through the extra SetLevCreaModifier made; GetAllBelowForce maps 0..3 to 1, -1, -1, 2"));
        }
    }

    REBENCH_PROBE("R17b", "misc-scoped-update", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "BSGFxDisplayObjectScopedUpdate's setters on the pause menu's panel reach the Flash x, y, rotation, scales, visible and alpha; the alignments put the "
                           "edge at the position by GetBounds (AlignHorizontal on a clip of the probe's own given a _parent when the panel has none)" },
        scopedUpdate);

    REBENCH_PROBE("R17b", "misc-formulas", Safety::Safe,
        { .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Ten CombatFormulas / GamePlayFormulas functions give their closed forms over the game's settings; the random ones stay in range and keep their odds" },
        formulas);

    REBENCH_PROBE("R17b", "misc-helpers", Safety::Safe,
        { .kind = Kind::Read,
            .frameBudget = 5,
            .description =
                "AudioVolumeToSlider is log10(9v + 1), QPathSeparator and GetModulePath are Windows', GetDXGIFormat follows the DDS table, GetMipSizes the tested GetSurfaceInfo" },
        helpers);

    REBENCH_PROBE("R17b", "misc-random-init", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSRandom::Init: one seed repeats its UnsignedInt sequence, two seeds differ, 0 seeds as 1; reseeded from the clock after" },
        randomInit);

    REBENCH_PROBE("R17b", "misc-levcrea", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraLevCreaModifier's GetMultiplier (static and member) give the fLeveledActorMult settings and GetAllBelowForce its mapping, on an extra "
                           "SetLevCreaModifier made on a placed pin" },
        levCrea);
}
