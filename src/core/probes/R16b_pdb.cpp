// Round 16b (r16b), pdb: functions the 1.11.221 PDB names that FO4-CommonLib lacked: the interned menu names, the DDS
// format helpers, the power armor default objects and the pure combat formulas. Each is checked through something its
// own code doesn't use: the string pool, the DXGI format rules, RTTI and the formulas' closed forms.

#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * The name RTTI gives a form's class, "null" for none and "?" when RTTI doesn't name it.
         */
        std::string classOf(const void* a_object)
        {
            if (!a_object) {
                return "null";
            }
            const auto name = re::rttiName(a_object);
            return name ? name->name : "?";
        }

        Step interfaceStrings(Context& ctx)
        {
            using Getter = const RE::BSFixedString& (*)();
            const std::pair<Getter, std::string_view> menus[] = {
                { &RE::InterfaceStrings::QCursorMenu, "CursorMenu" },
                { &RE::InterfaceStrings::QHUDMenu, "HUDMenu" },
                { &RE::InterfaceStrings::QLoadingMenu, "LoadingMenu" },
                { &RE::InterfaceStrings::QMessageBoxMenu, "MessageBoxMenu" },
                { &RE::InterfaceStrings::QPauseMenu, "PauseMenu" },
                { &RE::InterfaceStrings::QPlayBinkMenu, "PlayBinkMenu" },
            };
            std::string bad;
            for (const auto& [get, text] : menus) {
                const auto& first = get();
                const auto& again = get();
                // the pool interns a string once: a BSFixedString made here from the text is the same entry
                const RE::BSFixedString ours{ text };
                const std::string_view got = first.c_str() ? std::string_view{ first.c_str() } : std::string_view{};
                ctx.note(std::string{ text }, std::format("'{}'{}", got, first.data() == ours.data() ? ", the pool's entry" : ""));
                if (&first != &again || got != text || first.data() != ours.data()) {
                    bad += std::format("{} ", text);
                }
            }
            if (!bad.empty()) {
                return Step::fail("not the interned menu name: " + bad);
            }
            return Step::pass("each getter returns one kept string, the menu's name, the same pool entry FO4-CommonLib's BSFixedString makes");
        }

        Step ddsFormats(Context& ctx)
        {
            using enum REX::W32::DXGI_FORMAT;

            struct Case
            {
                REX::W32::DXGI_FORMAT format;
                std::uint32_t bits; // per pixel, DXGI's own rules (a block format's bytes per 4x4 block x 8 / 16)
                std::uint32_t srgb; // the sRGB twin, the format itself without one
                std::uint32_t rowBytes; // of 256 x 128
                std::uint32_t numBytes;
            };

            const Case cases[] = {
                { DXGI_FORMAT_R8G8B8A8_UNORM, 32, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, 256 * 4, 256 * 4 * 128 },
                { DXGI_FORMAT_B8G8R8A8_UNORM, 32, DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, 256 * 4, 256 * 4 * 128 },
                { DXGI_FORMAT_R16G16B16A16_FLOAT, 64, DXGI_FORMAT_R16G16B16A16_FLOAT, 256 * 8, 256 * 8 * 128 },
                { DXGI_FORMAT_R8_UNORM, 8, DXGI_FORMAT_R8_UNORM, 256, 256 * 128 },
                { DXGI_FORMAT_BC1_UNORM, 4, DXGI_FORMAT_BC1_UNORM_SRGB, 64 * 8, 64 * 8 * 32 },
                { DXGI_FORMAT_BC3_UNORM, 8, DXGI_FORMAT_BC3_UNORM_SRGB, 64 * 16, 64 * 16 * 32 },
                { DXGI_FORMAT_BC5_UNORM, 8, DXGI_FORMAT_BC5_UNORM, 64 * 16, 64 * 16 * 32 },
            };
            std::string bad;
            for (const auto& c : cases) {
                const auto bits = RE::BSGraphics::BitsPerPixel(c.format);
                const auto srgb = RE::BSGraphics::MakeSRGB(c.format);
                std::uint32_t numBytes = 0;
                std::uint32_t rowBytes = 0;
                RE::BSGraphics::GetSurfaceInfo(256, 128, c.format, &numBytes, &rowBytes);
                const auto f = std::to_underlying(c.format);
                ctx.note(std::format("format {}", f), std::format("{} bits, sRGB {}, row {} of {}", bits, std::to_underlying(srgb), rowBytes, numBytes));
                if (bits != c.bits || static_cast<std::uint32_t>(std::to_underlying(srgb)) != c.srgb || rowBytes != c.rowBytes || numBytes != c.numBytes) {
                    bad += std::format("{} ", f);
                }
            }
            if (!bad.empty()) {
                return Step::fail("DXGI's sizes or sRGB twin differ for format " + bad);
            }
            return Step::pass("bits per pixel, the sRGB twin and the 256x128 surface sizes are DXGI's for plain and block formats");
        }

        Step powerArmorDefaults(Context& ctx)
        {
            using namespace RE::PowerArmor;
            const std::pair<const void*, std::string_view> forms[] = {
                { GetLinkedFurnitureKeyword(), "BGSKeyword" },
                { GetFurnitureKeyword(), "BGSKeyword" },
                { GetPipboyLightOverrideKeyword(), "BGSKeyword" },
                { GetFrameKeyword(), "BGSKeyword" },
                { GetPreventCoreStealingKeyword(), "BGSKeyword" },
                { GetPreventArmorDamageKeyword(), "BGSKeyword" },
                { GetPreventExitTriggerKeyword(), "BGSKeyword" },
                { GetBatteryCriticalSound(), "BGSSoundDescriptorForm" },
                { GetBatteryRechargeSound(), "BGSSoundDescriptorForm" },
                { GetBatteryDrainSound(), "BGSSoundDescriptorForm" },
                { GetBatteryMaximumSound(), "BGSSoundDescriptorForm" },
                { GetBatteryDepletedSound(), "BGSSoundDescriptorForm" },
                { GetInteriorHumSound(), "BGSSoundDescriptorForm" },
                { GetBatteryAutoLoadSound(), "BGSSoundDescriptorForm" },
                { GetPowerArmorRace(), "TESRace" },
                { GetPipboyLightOverride(), "TESObjectLIGH" },
                { GetDefaultFrame(), "TESObjectARMO" },
                { GetDefaultFrameFurniture(), "TESFurniture" },
                { GetBatteryDamageRateValue(), "ActorValueInfo" },
                { GetCombatStyle(), "TESCombatStyle" },
                { GetInteriorSoundCategorySnapshot(), "BGSSoundCategorySnapshot" },
                { GetFusionCoreLaunchPerk(), "BGSPerk" },
                { GetFusionCoreLaunchWeapon(), "TESObjectWEAP" },
            };
            std::string bad;
            int empty = 0;
            int i = 0;
            for (const auto& [form, want] : forms) {
                const auto got = classOf(form);
                ctx.note(std::format("{:02}", i++), std::format("{} {}", got, form ? std::format("{:08X}", static_cast<const RE::TESForm*>(form)->GetFormID()) : ""));
                if (!form) {
                    ++empty;
                } else if (got != want) {
                    bad += std::format("{}:{} ", i - 1, got);
                }
            }
            if (!bad.empty()) {
                return Step::fail("a getter returned another class: " + bad);
            }
            // Fallout4.esm fills these default objects; a wrong address would read some other global, rarely a form of the right class
            if (empty > 3) {
                return Step::fail(std::format("{} of {} empty", empty, std::size(forms)));
            }
            return Step::pass(std::format("each form is of its getter's class by RTTI ({} empty)", empty));
        }

        Step combatFormulas(Context& ctx)
        {
            using namespace RE::CombatFormulas;
            std::string bad;
            for (int i = 0; i < 64; ++i) {
                const float r = GetRandomBetween(10.0f, 2.0f);
                if (r < 2.0f || r > 10.0f) {
                    bad += std::format("random {} ", r);
                    break;
                }
            }
            if (!common::fEqual(GetRandomBetween(3.5f, 3.5f), 3.5f)) {
                bad += "random of equal values ";
            }
            // the closed forms the code computes, with the 1.0 it loads
            const auto power = [](float a, float b, float d) {
                return d <= a ? 1.0f : (d > b ? 0.0f : 1.0f - ((d - a) / (b - a)) * ((d - a) / (b - a)));
            };
            const float cases[][3] = { { 100, 400, 50 }, { 100, 400, 100 }, { 100, 400, 250 }, { 100, 400, 399 }, { 100, 400, 500 } };
            for (const auto& c : cases) {
                const float got = CalcExplosionPower(c[0], c[1], c[2]);
                ctx.note(std::format("power at {}", c[2]), std::format("{}", got));
                if (std::fabs(got - power(c[0], c[1], c[2])) > 1e-4f) {
                    bad += std::format("power {} ", c[2]);
                }
            }
            for (const float p : { 0.0f, 0.25f, 0.75f, 1.0f }) {
                const float d = CalcExplosionPowerDistance(100, 400, p);
                const float want = 100 + std::sqrt(1 - p) * 300;
                // the inverse: the power at that distance is p again
                if (std::fabs(d - want) > 1e-3f || std::fabs(CalcExplosionPower(100, 400, d) - p) > 1e-3f) {
                    bad += std::format("distance {} ", p);
                }
                const float dd = CalcExplosionDamageDistance(100, 400, 80, 80 * p);
                if (std::fabs(dd - want) > 1e-3f) {
                    bad += std::format("damage distance {} ", p);
                }
            }
            if (!common::fEqual(CalcExplosionPowerDistance(100, 400, 1.5f), 0.0f) || !common::fEqual(CalcExplosionDamageDistance(100, 400, 80, 120), 0.0f)) {
                bad += "past full power ";
            }
            const float reach1 = CalcWeaponReach(1.0f);
            const float reach3 = CalcWeaponReach(3.0f);
            ctx.note("reach factor", std::format("{}", reach1));
            if (!(reach1 > 0.0f) || std::fabs(reach3 - 3.0f * reach1) > 1e-3f * reach3) {
                bad += "reach not a positive factor ";
            }
            if (!bad.empty()) {
                return Step::fail(bad);
            }
            return Step::pass("random values stay between the bounds; explosion power and its two inverse distances follow their closed forms; reach is a positive factor");
        }
    }

    REBENCH_PROBE("R16b", "pdb-interface-strings", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "InterfaceStrings' six new menu-name getters return the interned names (the string pool's own entries)" },
        interfaceStrings);

    REBENCH_PROBE("R16b", "pdb-dds-formats", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "BSGraphics::BitsPerPixel / MakeSRGB / GetSurfaceInfo give DXGI's own sizes and sRGB twins" }, ddsFormats);

    REBENCH_PROBE("R16b", "pdb-power-armor-defaults", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "PowerArmor's 23 new default-object getters return forms of their classes by RTTI" }, powerArmorDefaults);

    REBENCH_PROBE("R16b", "pdb-combat-formulas", Safety::Safe,
        { .kind = Kind::Read,
            .frameBudget = 5,
            .description = "CombatFormulas' random range, explosion power, its inverse distances and the reach factor follow the code's closed forms" },
        combatFormulas);
}
