// Globals the engine changes on command: each is seen to follow what makes the engine write it, or to be what another place says it is.

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <format>
#include <set>
#include <span>
#include <string>
#include <string_view>

#include "RE/Bethesda/BSAudio.h"
#include "RE/Bethesda/BSAudioManager.h"
#include "RE/Bethesda/CRC.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/ImageSpaceModifier.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/SkyObject.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/UI.h"
#include "RE/Bethesda/bhkCharacterController.h"

#include "core/probes/R32_common.h"
#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        // ----------------------------------------------------------------------------------------------------- sounds and menus

        struct PauseCounts
        {
            std::uint32_t menus = RE::TESAudio::GetMenuPauseCount();
            std::int32_t regionSounds = RE::TESAudio::GetRegionSoundBlockCount();
            std::uint32_t voice = RE::TESAudio::GetPlayerVoicePauseCount();
        };

        /**
         * Tells the game's listeners that a menu that counts for the menu mode opened or closed, as UI does.
         */
        void sendMenuCount(const char* a_menu, const bool a_opens)
        {
            RE::MenuModeCounterChangedEvent event{ .menuName = RE::BSFixedString(a_menu), .incrementing = a_opens };
            static_cast<RE::BSTEventSource<RE::MenuModeCounterChangedEvent>*>(RE::UI::GetSingleton())->Notify(event);
        }

        /**
         * Three menus that TESAudio counts differently: the console pauses everything, the barter menu leaves the player's voice and the radio
         * alone, the main menu counts for nothing. Two counts swapped, or a neighbour of one, can't follow all three.
         */
        void judgeMenuCounts(Tally& a_tally)
        {
            struct Case
            {
                const char* menu;
                bool isCounted;
                bool pausesVoiceAndRadio;
            };

            constexpr std::array CASES{ Case{ "Console", true, true }, Case{ "BarterMenu", true, false }, Case{ "MainMenu", false, false } };
            for (const auto& one : CASES) {
                const PauseCounts before;
                const bool radioBefore = RE::TESAudio::QRadioCategoryPaused();
                sendMenuCount(one.menu, true);
                const PauseCounts during;
                const bool radioDuring = RE::TESAudio::QRadioCategoryPaused();
                sendMenuCount(one.menu, false);
                const PauseCounts after;
                const std::uint32_t added = one.isCounted ? 1 : 0;
                a_tally.check("TESAudio::GetMenuPauseCount", during.menus == before.menus + added && after.menus == before.menus, [&] {
                    return std::format("{}: {}, {}, {}", one.menu, before.menus, during.menus, after.menus);
                });
                // only the first menu that pauses blocks them
                const std::int32_t blocked = one.isCounted && before.menus == 0 ? 1 : 0;
                a_tally.check("TESAudio::GetRegionSoundBlockCount", during.regionSounds == before.regionSounds + blocked && after.regionSounds == before.regionSounds, [&] {
                    return std::format("{}: {}, {}, {}", one.menu, before.regionSounds, during.regionSounds, after.regionSounds);
                });
                const std::uint32_t voices = one.pausesVoiceAndRadio ? 1 : 0;
                a_tally.check("TESAudio::GetPlayerVoicePauseCount", during.voice == before.voice + voices && after.voice == before.voice, [&] {
                    return std::format("{}: {}, {}, {}", one.menu, before.voice, during.voice, after.voice);
                });
                if (!radioBefore) {
                    a_tally.answer("TESAudio::QRadioCategoryPaused", radioDuring, one.pausesVoiceAndRadio, [&] {
                        return std::string(one.menu);
                    });
                }
            }
        }

        /**
         * The two fade times against their settings, in milliseconds, and the paused categories against the forms' own flag.
         */
        void judgeSoundData(Tally& a_tally)
        {
            const auto milliseconds = [](const char* a_setting) {
                const auto* setting = RE::GetINISetting(a_setting);
                return setting ? setting->GetFloat() * 1000.0F : -1.0F;
            };
            const float out = milliseconds("fMenuModeFadeOutTime:Audio");
            const float in = milliseconds("fMenuModeFadeInTime:Audio");
            a_tally.check("TESAudio::GetMenuPauseFadeOutTime", isNear(RE::TESAudio::GetMenuPauseFadeOutTime(), out, 1.0F), [&] {
                return std::format("{}, the setting {}", RE::TESAudio::GetMenuPauseFadeOutTime(), out);
            });
            a_tally.check("TESAudio::GetMenuPauseFadeInTime", isNear(RE::TESAudio::GetMenuPauseFadeInTime(), in, 1.0F), [&] {
                return std::format("{}, the setting {}", RE::TESAudio::GetMenuPauseFadeInTime(), in);
            });

            constexpr std::uint32_t PAUSES_IN_MENUS = 0x40;
            const auto& paused = RE::TESAudio::GetMenuPausedCategories();
            r32_common::forEachForm<RE::BGSSoundCategory>([&](RE::BGSSoundCategory& a_category) {
                a_tally.answer("TESAudio::GetMenuPausedCategories", paused.contains(&a_category), (a_category.appFlags & PAUSES_IN_MENUS) != 0, [&] {
                    return std::format("{:08X}", a_category.GetFormID());
                });
            });
        }

        Step judgeSound(Context& a_ctx)
        {
            Tally tally;
            judgeMenuCounts(tally);
            judgeSoundData(tally);
            return tally.result(a_ctx);
        }

        // ------------------------------------------------------------------------------------------------------------- tables

        std::string lower(std::string a_text)
        {
            std::ranges::transform(a_text, a_text.begin(), [](const unsigned char a_letter) {
                return static_cast<char>(std::tolower(a_letter));
            });
            return a_text;
        }

        /**
         * Every archive the game has registered is a file of the Data folder. The list has the plugins' own, not the ones the INI files name.
         */
        void judgeArchives(Tally& a_tally)
        {
            std::set<std::string> files;
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator("Data", error)) {
                // 1.11.x and VR register the compressed geometry's archives too
                const auto extension = lower(entry.path().extension().string());
                if (extension == ".ba2" || extension == ".csg") {
                    files.insert(lower(entry.path().filename().string()));
                }
            }
            RE::BSAutoLock lock(RE::TESDataHandler::ArchiveRegistrationListener::GetArchivesLock());
            const auto& archives = RE::TESDataHandler::ArchiveRegistrationListener::GetArchives();
            for (const auto& [name, stream] : archives) {
                const auto file = lower(std::filesystem::path(name.c_str()).filename().string());
                // R17a/load-additional-archives leaves its own registered, which is in a folder of its own there
                const bool isFile = files.contains(file) || std::filesystem::is_regular_file(std::filesystem::path("Data") / name.c_str(), error);
                a_tally.check("TESDataHandler::ArchiveRegistrationListener::GetArchives", stream && isFile, [&] {
                    return std::format("\"{}\" isn't an archive of the Data folder", name.c_str());
                });
            }
            a_tally.check("TESDataHandler::ArchiveRegistrationListener::GetArchives", !archives.empty(), [] {
                return std::string("the list is empty");
            });
        }

        /**
         * The checksum the game makes of a material's name in upper case, tried on the names and IDs of its material forms first.
         */
        void judgeBumperMaterial(Tally& a_tally)
        {
            const auto checksum = [](const std::string_view a_name, int (*a_case)(int)) {
                std::vector<std::uint8_t> letters;
                for (const unsigned char letter : a_name) {
                    letters.push_back(static_cast<std::uint8_t>(a_case(letter)));
                }
                return RE::detail::GenerateCRC32(letters);
            };
            const auto wanted = std::array{ checksum("CharacterBumper", std::toupper), checksum("CharacterBumper", std::tolower) };
            // which of the two cases the game folds to, by its own forms
            std::array<std::uint32_t, 2> matches{};
            r32_common::forEachForm<RE::BGSMaterialType>([&](RE::BGSMaterialType& a_material) {
                if (!a_material.materialName.empty()) {
                    matches[0] += checksum(a_material.materialName.c_str(), std::toupper) == a_material.materialID ? 1 : 0;
                    matches[1] += checksum(a_material.materialName.c_str(), std::tolower) == a_material.materialID ? 1 : 0;
                }
            });
            const auto fold = matches[0] >= matches[1] ? 0U : 1U;
            a_tally.check("bhkCharacterController::GetBumperMaterial", matches[fold] > 10 && RE::bhkCharacterController::GetBumperMaterial() == wanted[fold], [&] {
                return std::format("{:08X}, not {:08X} ({} materials have the checksum of their name)",
                    RE::bhkCharacterController::GetBumperMaterial(),
                    wanted[fold],
                    matches[fold]);
            });
        }

        void judgeDegradeDistances(Tally& a_tally)
        {
            const auto distances = RE::TextureUpdateStage::GetDegradeDistances();
            constexpr std::array SETTINGS{ "iTextureDegradeDistance0:General", "iTextureDegradeDistance1:General" };
            for (std::size_t i = 0; i < SETTINGS.size(); ++i) {
                const auto* setting = RE::GetINISetting(SETTINGS[i]);
                a_tally.check("TextureUpdateStage::GetDegradeDistances", setting && isNear(distances[i], static_cast<float>(setting->GetInt()), 0.5F), [&] {
                    return std::format("{} is {}, the setting {}", i, distances[i], setting ? setting->GetInt() : -1);
                });
            }
        }

        /**
         * A monitor made and released through the audio's own virtual functions: its entry is filled under the ID that was given, then empty,
         * and the released one waits among the inactive.
         */
        void judgeMonitors(Tally& a_tally)
        {
            auto* audio = RE::BSAudioManager::GetPlatformSingleton();
            if (!audio || className(audio) != "BSXAudio2Audio") {
                return;
            }
            auto& active = RE::BSXAudio2Audio::GetActiveMonitors();
            auto& inactive = RE::BSXAudio2Audio::GetInactiveMonitors();
            const auto id = audio->CreateMonitor(0.25F);
            const auto isFilled = [&] {
                const RE::BSAutoLock lock(RE::BSXAudio2Audio::GetMonitorLock());
                return id < active.size() && active[id].effectAPO && active[id].voice;
            };
            const auto waiting = [&] {
                const RE::BSAutoLock lock(RE::BSXAudio2Audio::GetMonitorLock());
                return inactive.size();
            };
            const bool filled = isFilled();
            const auto before = waiting();
            audio->ReleaseMonitor(id);
            a_tally.check("BSXAudio2Audio::GetActiveMonitors", filled && !isFilled(), [&] {
                return std::format("monitor {} is {} after it was made and {} after its release", id, filled ? "there" : "missing", isFilled() ? "there" : "gone");
            });
            a_tally.check("BSXAudio2Audio::GetInactiveMonitors", waiting() == before + 1, [&] {
                return std::format("{} before the release, {} after", before, waiting());
            });
        }

        /**
         * The frame's limit of path requests follows its setting, which the game copies into the meter each frame that begins with nothing
         * refused, and the count of detection updates stops at the meter's limit.
         */
        void judgeMeter(Tally& a_tally)
        {
            auto* meter = RE::BGSAIOperationsMeter::GetSingleton();
            auto* setting = RE::GetINISetting("iPathRequestsAllowedPerFrame:Pathfinding");
            if (!meter || !setting) {
                a_tally.check("BGSAIOperationsMeter::GetSingleton", false, [] {
                    return std::string("no meter, or no setting");
                });
                return;
            }
            constexpr std::int32_t ODD = 777;
            const auto limit = meter->operationLimit;
            const auto wanted = setting->GetInt();
            const Swapped<std::uint32_t> refused(meter->refused, 0);
            const Swapped<std::uint32_t> operations(meter->operations, meter->operations);
            const Swapped<std::uint32_t> detections(meter->detectionUpdates, meter->detectionUpdates);
            setting->SetInt(ODD);
            meter->NewFrame();
            const auto followed = meter->operationLimit;
            setting->SetInt(wanted);
            meter->operationLimit = limit;
            a_tally.check("BGSAIOperationsMeter::GetSingleton", followed == static_cast<std::uint32_t>(ODD), [&] {
                return std::format("its limit is {} with the setting at {}", followed, ODD);
            });
            const auto* detectionSetting = RE::GetINISetting("iUpdateDetectionsAllowedPerFrame:General");
            a_tally.check("BGSAIOperationsMeter::GetSingleton", detectionSetting && meter->detectionUpdateLimit == static_cast<std::uint32_t>(detectionSetting->GetInt()), [&] {
                return std::format("its limit of detection updates is {}", meter->detectionUpdateLimit);
            });
        }

        Step judgeTables(Context& a_ctx)
        {
            Tally tally;
            judgeArchives(tally);
            judgeBumperMaterial(tally);
            judgeDegradeDistances(tally);
            judgeMonitors(tally);
            judgeMeter(tally);
            return tally.result(a_ctx);
        }

        // ------------------------------------------------------------------------------------------------- the console's switch

        /**
         * SetImageSpaceModifiersEnable (sisme) sets the switch to what it is told: 0, 1, then what it was. The console runs a command in a later
         * frame.
         */
        Step judgeModifierSwitch(Context& a_ctx)
        {
            struct State
            {
                Phase phase;
                bool before = false;
                Tally tally;
            };

            constexpr std::uint32_t MOST = 30;
            auto& state = a_ctx.state<State>();
            const bool now = RE::ImageSpaceModifierInstance::GetEnabled();
            if (state.phase.at == 0) {
                state.before = now;
            }
            const std::array wanted{ false, true, state.before };
            if (state.phase.at > 0) {
                const bool last = wanted[state.phase.at - 1];
                if (now != last && state.phase.waited(a_ctx) < MOST) {
                    return Step::next();
                }
                state.tally.answer("ImageSpaceModifierInstance::GetEnabled", now, last);
            }
            if (state.phase.at == wanted.size()) {
                return state.tally.result(a_ctx);
            }
            RE::Console::ExecuteCommand(wanted[state.phase.at] ? "sisme 1" : "sisme 0");
            return state.phase.to(a_ctx, state.phase.at + 1);
        }

        // ------------------------------------------------------------------------------------------------------------ the sun

        /**
         * The sun's place is the one Update gives the sun's root and glare under the sky, and its color the sky's own blend for the sun.
         */
        Step judgeSun(Context& a_ctx)
        {
            Tally tally;
            const auto* sky = RE::Sky::GetSingleton();
            const auto* sun = sky ? sky->sun : nullptr;
            if (!sun || !sun->root || !sun->sunGlareNode) {
                return Step::skip("no sun here");
            }
            constexpr std::size_t SUN_COLOR = 5;
            const auto& place = RE::Sun::GetPosition();
            tally.check("Sun::GetPosition",
                place.Length() > 1.0F && isNear(place, sun->root->local.translate, 0.5F) && isNear(place, sun->sunGlareNode->local.translate, 0.5F),
                [&] {
                    return std::format("{}, its root {}, its glare {}", text(place), text(sun->root->local.translate), text(sun->sunGlareNode->local.translate));
                });
            const auto& color = RE::Sun::GetDiscColor();
            const auto& wanted = sky->skyColor[SUN_COLOR];
            tally.check("Sun::GetDiscColor",
                isNear(color.r, wanted.r, 0.01F) && isNear(color.g, wanted.g, 0.01F) && isNear(color.b, wanted.b, 0.01F) && color.r + color.g + color.b > 0.0F,
                [&] {
                    return std::format("({}, {}, {}), the sky's ({}, {}, {})", color.r, color.g, color.b, wanted.r, wanted.g, wanted.b);
                });
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R40", "sound-menu-counts", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "TESAudio's counts of the menus that pause sounds, for three menus it treats differently; the fade times and the paused categories",
            },
            judgeSound);

        REBENCH_PROBE("R40", "globals-tables", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the archives against the Data folder, the bumper's material, the texture distances, the sound monitors, the AI meter against its settings",
            },
            judgeTables);

        REBENCH_PROBE("R40", "globals-console-switch", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the console's SetImageSpaceModifiersEnable turns the image space modifiers' switch",
            },
            judgeModifierSwitch);

        REBENCH_PROBE("R40", "globals-sun", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "exterior" },
                .description = "the sun's place and its disc's color against the sun's own nodes and the sky's colors",
            },
            judgeSun);
    }
}
