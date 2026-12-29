// Functions that work something out from what they are given. Each is asked with inputs whose answers differ, and the
// answers are worked out here from the game's own numbers.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSSaveLoad.h"
#include "RE/Bethesda/BSRandom.h"
#include "RE/Bethesda/GamePlayFormulas.h"
#include "RE/Bethesda/ImageSpaceEffect.h"
#include "RE/Bethesda/MagicCaster.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESCondition.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESRace.h"
#include "RE/NetImmerse/NiCamera.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"

namespace re_bench::probe::r38_rules
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using r32_common::forEachForm;

        // ---------------------------------------------------------------------------------------------------------- numbers

        std::optional<float> gameSetting(const char* a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting ? std::optional(setting->GetFloat()) : std::nullopt;
        }

        /**
         * The chance to force a lock is the skill's part and the settings' base less the lock's level, in percent, between two settings.
         * Fails when skill and level are swapped (they weigh differently), and for the neighbours, which read other settings.
         */
        void lockChance(Context& ctx, Tally& a_tally)
        {
            const auto perSkill = gameSetting("fLockSkillMult");
            const auto base = gameSetting("fLockSkillBase");
            const auto least = gameSetting("fLockMinChance");
            const auto most = gameSetting("fLockMaxChance");
            if (!perSkill || !base || !least || !most) {
                ctx.note("GamePlayFormulas::GetForceLockChance", "0 ok, not judged: a setting has another name");
                return;
            }
            std::vector<float> answers;
            for (const float skill : { 0.0f, 20.0f, 55.0f, 100.0f }) {
                for (const std::int32_t level : { 0, 25, 50, 100 }) {
                    const float wanted = std::clamp((skill * *perSkill + *base - static_cast<float>(level)) * 0.01f, (std::min)(*least, *most), *most);
                    const float given = RE::GamePlayFormulas::GetForceLockChance(skill, level);
                    answers.push_back(given);
                    a_tally.check("GamePlayFormulas::GetForceLockChance", fEqual(given, wanted, 0.0005f), [&] {
                        return std::format("skill {}, lock {}: {}, not {}", skill, level, given, wanted);
                    });
                }
            }
            // a constant would pass wherever the settings clamp everything
            const auto [low, high] = std::ranges::minmax(answers);
            a_tally.check("GamePlayFormulas::GetForceLockChance", high - low > 0.05f, [&] {
                return std::format("every answer lies in {}..{}", low, high);
            });
        }

        /**
         * All six comparisons on a smaller, an equal and a larger pair. No two rows of the table are alike, so an enumerator out of order, or
         * the two numbers swapped, fails.
         */
        void comparisons(Tally& a_tally)
        {
            using enum RE::ENUM_COMPARISON_CONDITION;

            struct Row
            {
                RE::ENUM_COMPARISON_CONDITION comparison;
                std::array<bool, 3> wanted; // 1 to 2, 2 to 2, 3 to 2
            };

            constexpr std::array ROWS{ Row{ kEqual, { false, true, false } },
                Row{ kNotEqual, { true, false, true } },
                Row{ kGreaterThan, { false, false, true } },
                Row{ kGreaterThanEqual, { false, true, true } },
                Row{ kLessThan, { true, false, false } },
                Row{ kLessThanEqual, { true, true, false } } };
            for (const auto& [comparison, wanted] : ROWS) {
                for (std::size_t i = 0; i < wanted.size(); ++i) {
                    const float left = 1.0f + static_cast<float>(i);
                    a_tally.answer("TESCondition::CheckValue", RE::TESCondition::CheckValue(comparison, left, 2.0f), wanted[i], [&] {
                        return std::format("comparison {}: {} to 2", static_cast<int>(comparison), left);
                    });
                }
            }
        }

        /**
         * Many draws fill the range asked for and no more, with its middle as their mean. Fails for the generator's other functions, whose
         * ranges are 0 to 1, -1 to 1 or whole numbers, and for one that always answers the same. The two ends swapped give the same draws.
         */
        void randomNumbers(Tally& a_tally)
        {
            constexpr int DRAWS = 20000;
            const auto spread = [&](const std::string_view a_binding, const float a_low, const float a_high, const auto& a_draw) {
                float least = (std::numeric_limits<float>::max)();
                float most = std::numeric_limits<float>::lowest();
                double sum = 0.0;
                double squares = 0.0;
                const double width = static_cast<double>(a_high) - a_low;
                for (int i = 0; i < DRAWS; ++i) {
                    const float value = a_draw();
                    least = (std::min)(least, value);
                    most = (std::max)(most, value);
                    const double part = (static_cast<double>(value) - a_low) / width;
                    sum += part;
                    squares += part * part;
                }
                const double mean = sum / DRAWS;
                const double variance = squares / DRAWS - mean * mean;
                // even draws: a mean of 1/2 and a variance of 1/12, here within six standard errors
                const bool isEven = std::abs(mean - 0.5) < 0.0125 && std::abs(variance - 1.0 / 12.0) < 0.004;
                const bool isFilled = least >= a_low && most <= a_high && least < a_low + 0.01 * width && most > a_high - 0.01 * width;
                a_tally.check(a_binding, isEven && isFilled, [&] {
                    return std::format("asked for {}..{}: {}..{}, mean {:.4f}, variance {:.4f}", a_low, a_high, least, most, mean, variance);
                });
            };
            spread("BSRandom::Float0To1", 0.0f, 1.0f, [] {
                return RE::BSRandom::Float0To1();
            });
            for (const auto& [low, high] : { std::pair{ 10.0f, 14.0f }, std::pair{ -300.0f, 5.0f } }) {
                spread("BSRandom::Float", low, high, [&] {
                    return RE::BSRandom::Float(low, high);
                });
            }
        }

        // ---------------------------------------------------------------------------------------------- crimes, items, races

        /**
         * Each kind of crime. Fails when it answers for any other two kinds, or reads another member (they are all zero).
         */
        void crimes(Tally& a_tally)
        {
            using enum RE::PackageNS::CRIME_TYPE;
            for (const auto type : { kSteal, kPickpocket, kTrespass, kAttack, kMurder, kEscape }) {
                Blank<RE::Crime> crime;
                crime->type = type;
                a_tally.answer("Crime::IsCrimeViolent", crime->IsCrimeViolent(), type == kAttack || type == kMurder, [&] {
                    return std::format("crime type {}", static_cast<int>(type));
                });
            }
        }

        /**
         * An item of three stacks of our own. Fails when the index counts from 1, or when it answers the first or the last stack always; past
         * the last it gives null.
         */
        void stacks(Tally& a_tally)
        {
            using Stack = RE::BGSInventoryItem::Stack;
            std::array<Blank<Stack>, 3> made;
            Blank<RE::BGSInventoryItem> item;
            // the addresses go in as they are: a smart pointer would count, and in the end delete, what no heap gave
            const auto link = [](auto& a_pointer, Stack* a_stack) {
                static_assert(sizeof(a_pointer) == sizeof(a_stack));
                std::memcpy(static_cast<void*>(&a_pointer), &a_stack, sizeof(a_stack));
            };
            link(item->stackData, &*made[0]);
            link(made[0]->nextStack, &*made[1]);
            link(made[1]->nextStack, &*made[2]);
            for (std::uint32_t i = 0; i < 5; ++i) {
                a_tally.pointer("BGSInventoryItem::GetStackAt", item->GetStackAt(i), i < made.size() ? &*made[i] : nullptr, [&] {
                    return std::format("index {}", i);
                });
            }
        }

        /**
         * Every race with every movement type: the race's own speeds where it has some, else the type's. Fails when it gives the type's
         * speeds for a race with its own, another race's, or leaves out the name, height or gain. The answer is only whether a type was
         * given, not whether the race has speeds of its own.
         */
        void movementTypes(Context& ctx, Tally& a_tally)
        {
            constexpr std::string_view BINDING = "TESRace::GetMovementTypeDataForMovementType";
            std::vector<RE::TESRace*> races;
            std::vector<RE::BGSMovementType*> types;
            forEachForm<RE::TESRace>([&](RE::TESRace& a_race) {
                races.push_back(&a_race);
            });
            forEachForm<RE::BGSMovementType>([&](RE::BGSMovementType& a_type) {
                types.push_back(&a_type);
            });
            std::uint32_t own = 0;
            const auto isSame = [](const RE::Movement::MaxSpeeds& a_left, const RE::Movement::MaxSpeeds& a_right) {
                return std::memcmp(&a_left, &a_right, sizeof(a_left)) == 0;
            };
            for (auto* race : races) {
                for (auto* type : types) {
                    const auto& general = type->movementTypeData;
                    const auto found = std::ranges::find(race->speedOverrides, type, &RE::TESRace::MOVEMENT_SPEED_OVERRIDE::moveType);
                    const bool hasOwn = found != race->speedOverrides.end();
                    const auto& wanted = hasOwn ? found->overrideData : general.defaultData;
                    own += hasOwn && !isSame(wanted, general.defaultData) ? 1 : 0;
                    RE::Movement::TypeData given{};
                    const bool answer = race->GetMovementTypeDataForMovementType(type, given);
                    a_tally.answer(BINDING, answer, true);
                    a_tally.check(BINDING,
                        isSame(given.defaultData, wanted) && given.typeName == general.typeName && fEqual(given.floatHeight, general.floatHeight) &&
                            fEqual(given.flightAngleGain, general.flightAngleGain),
                        [&] {
                            return std::format("race {:08X}, type {:08X}: not the {} speeds", race->GetFormID(), type->GetFormID(), hasOwn ? "race's own" : "type's");
                        });
                }
            }
            if (!races.empty()) {
                RE::Movement::TypeData untouched{};
                a_tally.answer(BINDING, races.front()->GetMovementTypeDataForMovementType(nullptr, untouched), false);
            }
            ctx.note("races with other speeds than the type's", std::to_string(own));
        }

        // ------------------------------------------------------------------------------------------------------------- magic

        /**
         * Every spell and enchantment, from each caster. The three share one gate (the item spends an actor value and isn't cast by the
         * instant caster) and split on casting type and charge time, so each fails on the items the other two are right about.
         */
        void magicResources(Tally& a_tally)
        {
            using namespace RE;
            using enum MagicSystem::CastingSource;
            forEachForm<MagicItem>([&](MagicItem& a_item) {
                const auto spell = a_item.GetSpellType();
                const auto casting = a_item.GetCastingType();
                const bool charges = std::abs(a_item.GetChargeTime()) > 0.0f;
                const bool isEnchantment = spell == MagicSystem::SpellType::kEnchantment || spell == MagicSystem::SpellType::kStaffEnchantment;
                for (const auto source : { kLeftHand, kRightHand, kOther, kInstant }) {
                    const bool spends =
                        isEnchantment && source != kInstant && casting != MagicSystem::CastingType::kConstantEffect && MagicUtilities::GetAssociatedResource(&a_item, source);
                    const bool isOnce = casting == MagicSystem::CastingType::kFireAndForget;
                    const auto seen = [&] {
                        return std::format("{:08X}: spell type {}, casting type {}, charge time {}, caster {}",
                            a_item.GetFormID(),
                            static_cast<int>(spell),
                            static_cast<int>(casting),
                            a_item.GetChargeTime(),
                            static_cast<int>(source));
                    };
                    a_tally.answer("MagicUtilities::UsesResourceWhileCharging", MagicUtilities::UsesResourceWhileCharging(&a_item, source), spends && isOnce && charges, seen);
                    a_tally.answer("MagicUtilities::UsesResourceWhileCasting",
                        MagicUtilities::UsesResourceWhileCasting(&a_item, source),
                        spends && casting == MagicSystem::CastingType::kConcentration,
                        seen);
                    a_tally.answer("MagicUtilities::UsesResourceOnRelease", MagicUtilities::UsesResourceOnRelease(&a_item, source), spends && isOnce && !charges, seen);
                }
            });
        }

        // ------------------------------------------------------------------------------------------------- shaders, head parts

        /**
         * Two groups of different sizes, each constant written with four different numbers, read at the members. Fails when the sizes are
         * swapped, when either setter writes the other group, when x, y, z and w are out of order, or when an index counts floats.
         */
        void shaderConstants(Tally& a_tally)
        {
            constexpr std::int32_t VERTEX = 3;
            constexpr std::int32_t PIXEL = 5;
            Blank<RE::ImageSpaceShaderParam> param;
            param->ResizeConstantGroup(VERTEX, PIXEL);
            const bool isSized = param->vertexSize == VERTEX && param->pixelSize == PIXEL && param->vertexConstantGroup && param->pixelConstantGroup &&
                                 param->vertexConstantGroup != param->pixelConstantGroup;
            a_tally.check("ImageSpaceShaderParam::ResizeConstantGroup", isSized, [&] {
                return std::format("asked for {} and {}, has {} and {}", VERTEX, PIXEL, param->vertexSize, param->pixelSize);
            });
            if (!isSized) {
                return;
            }
            const auto number = [](const float a_group, const std::int32_t a_index, const std::int32_t a_part) {
                return a_group + static_cast<float>(a_index * 10 + a_part);
            };
            // the last index first, so a setter that ignores the index overwrites it
            for (std::int32_t i = VERTEX - 1; i >= 0; --i) {
                param->SetVertexConstant(i, number(1000.0f, i, 0), number(1000.0f, i, 1), number(1000.0f, i, 2), number(1000.0f, i, 3));
            }
            for (std::int32_t i = PIXEL - 1; i >= 0; --i) {
                param->SetPixelConstant(i, number(2000.0f, i, 0), number(2000.0f, i, 1), number(2000.0f, i, 2), number(2000.0f, i, 3));
            }
            const auto compare = [&](const std::string_view a_binding, const float* a_group, const float a_base, const std::int32_t a_size) {
                for (std::int32_t i = 0; i < a_size * 4; ++i) {
                    const float wanted = number(a_base, i / 4, i % 4);
                    a_tally.check(a_binding, fEqual(a_group[i], wanted), [&] {
                        return std::format("constant {} part {} is {}, not {}", i / 4, i % 4, a_group[i], wanted);
                    });
                }
            };
            compare("ImageSpaceShaderParam::SetVertexConstant", param->vertexConstantGroup, 1000.0f, VERTEX);
            compare("ImageSpaceShaderParam::SetPixelConstant", param->pixelConstantGroup, 2000.0f, PIXEL);
            // frees both groups; it leaves the two pointers as they were, and nothing reads the object after this
            param->ResizeConstantGroup(0, 0);
        }

        /**
         * Two groups of head parts appended to an array of our own. Fails when source and target are swapped, when the count isn't added, or
         * when the second call drops what the first one put there.
         */
        void headParts(Tally& a_tally)
        {
            std::vector<RE::BGSHeadPart*> parts;
            forEachForm<RE::BGSHeadPart>([&](RE::BGSHeadPart& a_part) {
                if (parts.size() < 5) {
                    parts.push_back(&a_part);
                }
            });
            if (parts.size() < 5) {
                return;
            }
            Blank<RE::TESNPC> npc;
            RE::BGSHeadPart** grown = nullptr;
            std::uint32_t count = 0;
            npc->CopyHeadPartsFrom(parts.data(), 3, grown, count);
            const bool first = grown && count == 3 && std::equal(grown, grown + 3, parts.begin());
            npc->CopyHeadPartsFrom(parts.data() + 3, 2, grown, count);
            const bool both = grown && count == 5 && std::ranges::equal(std::span(grown, count), parts);
            npc->CopyHeadPartsFrom(parts.data(), 0, grown, count);
            a_tally.check("TESNPC::CopyHeadPartsFrom", first && both && count == 5, [&] {
                return std::format("three parts then two: {} in the array ({}, {})",
                    count,
                    first ? "the three came" : "the three didn't",
                    both ? "all five in order" : "not the five");
            });
            RE::free(grown);
        }

#ifdef ENABLE_FALLOUT_VR
        // ---------------------------------------------------------------------------------------------------------- VR only

        /**
         * The three ways an impact's effect is turned, on both faces, for a slanted shot. Fails when direction and normal are swapped, when
         * the two later ways are, or when the back face is turned like the front one.
         */
        void impactOrientation(Tally& a_tally)
        {
            using enum RE::BGSImpactData::ORIENTATION;
            const RE::NiPoint3A direction{ 0.6f, 0.0f, -0.8f };
            const RE::NiPoint3A normal{ 0.0f, 0.28f, 0.96f };
            const float along = direction.x * normal.x + direction.y * normal.y + direction.z * normal.z;
            const std::array<float, 3> thrown{ direction.x - 2.0f * along * normal.x, direction.y - 2.0f * along * normal.y, direction.z - 2.0f * along * normal.z };

            struct Case
            {
                RE::BGSImpactData::ORIENTATION orientation;
                bool isBack;
                std::array<float, 3> wanted;
            };

            const std::array<float, 3> on{ direction.x, direction.y, direction.z };
            const std::array<float, 3> up{ normal.x, normal.y, normal.z };
            const std::array cases{ Case{ kSurfaceNormal, false, up },
                Case{ kSurfaceNormal, true, up },
                Case{ kProjVector, false, { -on[0], -on[1], -on[2] } },
                Case{ kProjVector, true, on },
                Case{ kProjReflect, false, thrown },
                Case{ kProjReflect, true, on } };
            for (const auto& [orientation, isBack, wanted] : cases) {
                RE::NiPoint3A given{};
                RE::BGSImpactData::CalculateOrientationVector(orientation, direction, normal, isBack, given);
                a_tally.check("BGSImpactData::CalculateOrientationVector",
                    fEqual(given.x, wanted[0], 0.001f) && fEqual(given.y, wanted[1], 0.001f) && fEqual(given.z, wanted[2], 0.001f),
                    [&] {
                        return std::format("way {} on the {} face: ({}, {}, {}), not ({}, {}, {})",
                            static_cast<int>(orientation),
                            isBack ? "back" : "front",
                            given.x,
                            given.y,
                            given.z,
                            wanted[0],
                            wanted[1],
                            wanted[2]);
                    });
            }
        }

        /**
         * A form with one flag at a time. Fails for any other flag, or when it needs both.
         */
        void disabledOrDeleted(Tally& a_tally)
        {
            constexpr std::uint32_t DISABLED = 1u << 11;
            constexpr std::uint32_t DELETED = 1u << 5;
            for (std::uint32_t bit = 0; bit < 32; ++bit) {
                Blank<RE::TESForm> form;
                form->formFlags = 1u << bit;
                a_tally.answer("TESForm::GetDisabledOrDeleted", form->GetDisabledOrDeleted(), (form->formFlags & (DISABLED | DELETED)) != 0, [&] {
                    return std::format("flag {:#x}", form->formFlags);
                });
            }
        }

        // a frustum's near and far planes as numbers of it: windows.h makes empty macros of the members' names
        constexpr std::size_t NEAR_PLANE = 4;
        constexpr std::size_t FAR_PLANE = 5;

        float& planeOf(RE::NiFrustum& a_frustum, const std::size_t a_index)
        {
            return reinterpret_cast<float*>(&a_frustum)[a_index];
        }

        /**
         * Three frusta: a plain one, one whose near plane is closer than the camera allows, and one so deep that the depth range pushes the
         * near plane out. Fails when the two are swapped (the first would change), or when either limit is left out. The camera's own near
         * plane takes the frustum's too: it is put back.
         */
        void combinedFrustum(Tally& a_tally)
        {
            auto* camera = RE::Main::WorldRootCamera();
            if (!camera || !camera->viewFrustum) {
                return;
            }
            auto before = *camera->viewFrustum;
            const float least = camera->minNearPlaneDist;
            const float deepest = camera->maxFarNearRatio;

            struct Planes
            {
                float nearPlane;
                float farPlane;
            };

            for (const auto& [nearPlane, farPlane] :
                { Planes{ least * 4.0f, least * 8.0f }, Planes{ least * 0.25f, least * 8.0f }, Planes{ least * 2.0f, least * 8.0f * deepest } }) {
                RE::NiFrustum asked = before;
                asked.left = -0.3f;
                asked.right = 0.4f;
                asked.top = 0.5f;
                asked.bottom = -0.6f;
                planeOf(asked, NEAR_PLANE) = nearPlane;
                planeOf(asked, FAR_PLANE) = farPlane;
                RE::NiFrustum combined{};
                camera->SetCombinedFrustum(asked, combined);
                const float wanted = (std::max)({ nearPlane, farPlane / deepest, least });
                const bool isSame = fEqual(combined.left, -0.3f) && fEqual(combined.right, 0.4f) && fEqual(combined.top, 0.5f) && fEqual(combined.bottom, -0.6f);
                a_tally.check("NiCamera::SetCombinedFrustum",
                    isSame && fEqual(planeOf(combined, FAR_PLANE), farPlane) && fEqual(planeOf(combined, NEAR_PLANE), wanted, wanted * 0.0001f),
                    [&] {
                        return std::format("near {}, far {} give near {}, far {}; wanted near {}",
                            nearPlane,
                            farPlane,
                            planeOf(combined, NEAR_PLANE),
                            planeOf(combined, FAR_PLANE),
                            wanted);
                    });
            }
            planeOf(*camera->viewFrustum, NEAR_PLANE) = planeOf(before, NEAR_PLANE);
        }
#endif

        // --------------------------------------------------------------------------------------------------------- the saves

        std::filesystem::path savesFolder()
        {
            std::array<char, 260> folder{};
            RE::BGSSaveLoadManager::GetSingleton()->GetSaveDirectoryPath(folder.data());
            return folder.data();
        }

        /**
         * The save format's two numbers and the version of the game that wrote a save, as the file has them.
         */
        struct SaveHead
        {
            std::uint32_t major = 0;
            std::uint32_t minor = 0;
            std::string game;
        };

        std::optional<SaveHead> readSaveHead(const std::filesystem::path& a_file)
        {
            constexpr std::string_view MAGIC = "FO4_SAVEGAME";
            constexpr std::uint32_t MOST_PIXELS = 8192;
            std::ifstream file(a_file, std::ios::binary);
            const auto read = [&]<class T>(T& a_value) {
                return static_cast<bool>(file.read(reinterpret_cast<char*>(&a_value), sizeof(a_value)));
            };
            std::array<char, 12> magic{};
            std::uint32_t headSize = 0;
            SaveHead head;
            if (!read(magic) || std::string_view(magic.data(), magic.size()) != MAGIC || !read(headSize) || !read(head.major)) {
                return std::nullopt;
            }
            // the head ends with the picture's width and height; the picture follows, then the format's minor number and the game's version
            const auto end = static_cast<std::streamoff>(magic.size() + sizeof(headSize) + headSize);
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            file.seekg(end - 8);
            if (!read(width) || !read(height) || width > MOST_PIXELS || height > MOST_PIXELS) {
                return std::nullopt;
            }
            file.seekg(end + static_cast<std::streamoff>(width) * height * 4);
            std::uint8_t minor = 0;
            std::uint16_t length = 0;
            if (!read(minor) || !read(length) || length > 32) {
                return std::nullopt;
            }
            head.minor = minor;
            head.game.resize(length);
            file.read(head.game.data(), length);
            return file ? std::optional(head) : std::nullopt;
        }

        /**
         * The two numbers against those in a save this version of the game wrote. Fails when they are swapped, or name another format.
         */
        void saveVersions(Context& ctx, Tally& a_tally)
        {
            const auto version = REL::Module::get().version();
            const auto wanted = std::format("{}.{}.{}", version[0], version[1], version[2]);
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator(savesFolder(), error)) {
                const auto head = entry.path().extension() == ".fos" ? readSaveHead(entry.path()) : std::nullopt;
                if (!head || !head->game.starts_with(wanted)) {
                    continue;
                }
                a_tally.check("BGSSaveLoadManager::GetMajorVersion", RE::BGSSaveLoadManager::GetMajorVersion() == head->major, [&] {
                    return std::format("{}, the save has {}", RE::BGSSaveLoadManager::GetMajorVersion(), head->major);
                });
                a_tally.check("BGSSaveLoadManager::GetMinorVersion", RE::BGSSaveLoadManager::GetMinorVersion() == head->minor, [&] {
                    return std::format("{}, the save has {}", RE::BGSSaveLoadManager::GetMinorVersion(), head->minor);
                });
                return;
            }
            ctx.note("saves", "none this version of the game wrote: the two versions weren't judged");
        }

        /**
         * Whether there are saves, with the folder as it is and then with the setting pointed at an empty one. Fails for a function that
         * answers from the list of saves or a flag: neither changes with the setting.
         */
        void saveFolder(Tally& a_tally)
        {
            auto* setting = RE::GetINISetting("sLocalSavePath:General");
            if (!setting) {
                return;
            }
            const auto countSaves = [] {
                std::error_code error;
                std::size_t count = 0;
                for (const auto& entry : std::filesystem::directory_iterator(savesFolder(), error)) {
                    count += entry.path().extension() == ".fos" ? 1 : 0;
                }
                return count;
            };
            a_tally.answer("BGSSaveLoadManager::HasSaveGames", RE::BGSSaveLoadManager::HasSaveGames(), countSaves() > 0);

            auto* const before = const_cast<char*>(setting->GetString().data());
            static std::string empty;
            empty = "REBenchNoSaves\\";
            setting->SetString(empty.data());
            auto folder = savesFolder();
            const bool given = RE::BGSSaveLoadManager::HasSaveGames();
            const bool isEmpty = countSaves() == 0;
            setting->SetString(before);
            folder = folder.has_filename() ? folder : folder.parent_path();
            if (folder.filename() == "REBenchNoSaves") {
                std::error_code error;
                std::filesystem::remove(folder, error);
                if (isEmpty) {
                    a_tally.answer("BGSSaveLoadManager::HasSaveGames", given, false);
                }
            }
        }

        Step numbers(Context& ctx)
        {
            Tally tally;
            lockChance(ctx, tally);
            comparisons(tally);
            randomNumbers(tally);
            crimes(tally);
            stacks(tally);
            shaderConstants(tally);
            headParts(tally);
#ifdef ENABLE_FALLOUT_VR
            impactOrientation(tally);
            disabledOrDeleted(tally);
            combinedFrustum(tally);
#endif
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "rules-numbers", Safety::Safe,
            { .kind = Kind::Call, .description = "Formulas and small questions, asked with inputs whose answers differ and are worked out in the probe" },
            [](Context& ctx) -> Step {
                return numbers(ctx);
            });

        REBENCH_PROBE("R38", "rules-forms", Safety::Safe,
            { .kind = Kind::Call, .description = "What a race's movement types and every spell's use of a resource have to be, over all the game's forms" },
            [](Context& ctx) -> Step {
                Tally tally;
                movementTypes(ctx, tally);
                magicResources(tally);
                return tally.result(ctx);
            });

        REBENCH_PROBE("R38", "rules-saves", Safety::Mutating,
            { .kind = Kind::Call, .description = "The save format's versions against a save's own, and whether there are saves with the folder's setting pointed elsewhere" },
            [](Context& ctx) -> Step {
                Tally tally;
                saveVersions(ctx, tally);
                saveFolder(tally);
                return tally.result(ctx);
            });
    }
}
