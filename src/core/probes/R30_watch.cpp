// Round 30 (R30), the rest seen: the round's bindings that the engine calls by itself. Their watches
// are written at plugin load, so they see its calls while the session loads and the other probes play their scenes.

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSScript/Object.h"
#include "RE/Bethesda/BSScript/ObjectTypeInfo.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r30_watch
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

        std::string answersClass(const Call& a_call, const std::string_view a_class)
        {
            const auto name = className(reinterpret_cast<const void*>(a_call.result));
            return name == a_class ? "" : std::format("its answer is a {}, not a {}", name, a_class);
        }

        std::string endsIn(const Call& a_call, const std::size_t a_index, const std::string_view a_end)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name.ends_with(a_end) ? "" : std::format("argument {} is a {}, no {}", a_index, name, a_end);
        }

        std::string isReference(const Call& a_call, const std::size_t a_index)
        {
            const auto name = className(arg<void>(a_call, a_index));
            static constexpr std::array REFERENCES{ "TESObjectREFR", "Actor", "PlayerCharacter", "Hazard", "Explosion" };
            const bool is = name.ends_with("Projectile") || std::ranges::any_of(REFERENCES, [&](const char* a_class) {
                return name == a_class;
            });
            return is ? "" : std::format("argument {} is a {}, not a reference", a_index, name);
        }

        std::string is(const Call& a_call, const std::size_t a_index, const void* a_want, const std::string_view a_what)
        {
            return arg<void>(a_call, a_index) == a_want ? "" : std::format("argument {} isn't {}", a_index, a_what);
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string isPoint(const Call& a_call, const std::size_t a_index)
        {
            const auto* point = arg<RE::NiPoint3>(a_call, a_index);
            return point && std::isfinite(point->x) && std::abs(point->x) < 1.0e7F && std::abs(point->z) < 1.0e7F ? "" : std::format("argument {} is no place", a_index);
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

        std::string isActor(const Call& a_call, const std::size_t a_index)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == "Actor" || name == "PlayerCharacter" ? "" : std::format("argument {} is a {}, not an actor", a_index, name);
        }

        std::string given(const Call& a_call, const std::size_t a_index)
        {
            return a_call.args[a_index] ? "" : std::format("argument {} is null", a_index);
        }

        std::string isAmount(const float a_value)
        {
            return a_value >= 0.0F && a_value < 1.0e9F ? "" : std::format("{} is no amount", a_value);
        }

        /**
         * A float that came on the stack or in an integer's slot.
         */
        float stackFloat(const Call& a_call, const std::size_t a_index)
        {
            return std::bit_cast<float>(static_cast<std::uint32_t>(a_call.args[a_index]));
        }

        /**
         * A call whose first argument is a_call's answer, for the checks of arguments.
         */
        Call answerOf(const Call& a_call)
        {
            return Call{ .args = { a_call.result } };
        }

        /**
         * A call whose first argument points at a_offset bytes into the object at argument a_index.
         */
        Call pointerTo(const Call& a_call, const std::size_t a_index, const std::uint64_t a_offset)
        {
            return Call{ .args = { a_call.args[a_index] + a_offset } };
        }

        /**
         * Argument a_index must be a handle: an empty one, a stale one, or a reference's.
         */
        std::string isHandle(const Call& a_call, const std::size_t a_index)
        {
            const auto* handle = arg<RE::ObjectRefHandle>(a_call, a_index);
            if (!handle) {
                return std::format("argument {} is no handle", a_index);
            }
            const auto reference = handle->get();
            return reference ? isReference(Call{ .args = { reinterpret_cast<std::uint64_t>(reference.get()) } }, 0) : "";
        }

        std::string isName(const Call& a_call, const std::size_t a_index)
        {
            const auto* name = arg<RE::BSFixedString>(a_call, a_index);
            if (!name) {
                return std::format("argument {} is no name", a_index);
            }
            const std::string_view text = name->c_str() ? name->c_str() : "";
            const bool printable = text.size() < 1024 && std::ranges::all_of(
                                                             text,
                                                             [](const char a_char) {
                                                                 return static_cast<unsigned char>(a_char) >= 0x20;
                                                             });
            return printable ? "" : std::format("argument {} is no name", a_index);
        }

        /**
         * Argument a_index must hold a script object, whose script has a name.
         */
        std::string hasObject(const Call& a_call, const std::size_t a_index)
        {
            const auto* object = arg<RE::BSTSmartPointer<RE::BSScript::Object>>(a_call, a_index);
            if (!object || !*object) {
                return std::format("argument {} holds no script object", a_index);
            }
            const auto* type = (*object)->GetTypeInfo();
            return type && type->GetName() && *type->GetName() ? "" : std::format("argument {} holds an object without a script", a_index);
        }

        std::string isQuest(const Call& a_call, const std::size_t a_index)
        {
            const auto* form = RE::TESForm::GetFormByID(static_cast<std::uint32_t>(a_call.args[a_index]));
            return form && form->GetFormType() == RE::ENUM_FORM_ID::kQUST ? "" : std::format("argument {} is no quest's form ID", a_index);
        }

        /**
         * The range SetLoadedRange gets: a rectangle on flat, on VR its middle and half its width and height.
         */
        std::string isRange(const Call& a_call)
        {
#ifdef ENABLE_FALLOUT_VR
            const auto* middleAndHalf = arg<RE::NiColorA>(a_call, 0);
            return middleAndHalf && middleAndHalf->b >= 0.0F && middleAndHalf->a >= 0.0F ? "" : "half its width or height is below 0";
#else
            const auto* range = arg<REX::W32::RECT>(a_call, 0);
            return range && range->x1 <= range->x2 && range->y1 >= range->y2 ? "" : "its range isn't west to east and north to south";
#endif
        }

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "TimerEventHandler::StartTimer",
                      .function = address(REL::VariantID(1285247, 2254896, 0x14F2F00)),
                      .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::TimerEventHandler"), hasObject(c, 3), isAmount(c.floats[0]) });
                    } },
                { { .binding = "TimerEventHandler::CancelTimer",
                      .function = address(REL::VariantID(20523, 2254897, 0x14F31C0)),
                      .prologues = { "4055564157", "405641544156", "405641544156", "4055564157" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::TimerEventHandler"), hasObject(c, 2) });
                    } },
                { { .binding = "TimerEventHandler::CancelAllTimers",
                      .function = address(REL::RelocationID(539426, 2254898)),
                      .prologues = { "4055564883EC28", "405641564883EC38", "405641564883EC38", "4055564883EC28" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::TimerEventHandler"), hasObject(c, 1) });
                    } },
                { { .binding = "TimerEventHandler::StartTimerGameTime",
                      .function = address(REL::VariantID(618829, 2254899, 0x14F3330)),
                      .prologues = { "48894C2408", "4C8BDC4D894B20", "4C8BDC4D894B20", "48894C2408" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::TimerEventHandler"), hasObject(c, 3), isAmount(c.floats[0]) });
                    } },
                { { .binding = "TimerEventHandler::CancelTimerGameTime",
                      .function = address(REL::VariantID(1375222, 2254900, 0x14F3600)),
                      .prologues = { "4055564157", "405641544156", "405641544156", "4055564157" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::TimerEventHandler"), hasObject(c, 2) });
                    } },
                { { .binding = "LOSEventHandler::RegisterForDetectionLOSGain",
                      .function = address(REL::VariantID(948242, 2250657, 0x13B52D0)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::LOSEventHandler"), hasObject(c, 1), c.args[2] && c.args[3] ? "" : "a VM handle is empty" });
                    } },
                { { .binding = "LOSEventHandler::RegisterForDetectionLOSLost",
                      .function = address(REL::VariantID(1466630, 2250658, 0x13B5390)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::LOSEventHandler"), hasObject(c, 1), c.args[2] && c.args[3] ? "" : "a VM handle is empty" });
                    } },
                { { .binding = "LOSEventHandler::RegisterForDirectLOSGain",
                      .function = address(REL::VariantID(402367, 2250659, 0x13B5450)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::LOSEventHandler"), hasObject(c, 1), isName(c, 3), isName(c, 5) });
                    } },
                { { .binding = "LOSEventHandler::RegisterForDirectLOSLost",
                      .function = address(REL::VariantID(216144, 2250660, 0x13B5530)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::LOSEventHandler"), hasObject(c, 1), isName(c, 3), isName(c, 5) });
                    } },
                { { .binding = "LOSEventHandler::UnregisterForLOSEvents",
                      .function = address(REL::RelocationID(29115, 2250661)),
                      .prologues = { "48895C2408", "4C894C2420", "4C894C2420", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::LOSEventHandler"), hasObject(c, 1) });
                    } },
                { { .binding = "DistanceEventHandler::RegisterForDistanceLessThanEvent",
                      .function = address(REL::VariantID(696242, 2255020, 0x14FFD60)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::DistanceEventHandler"), hasObject(c, 1), isAmount(stackFloat(c, 4)) });
                    } },
                { { .binding = "DistanceEventHandler::RegisterForDistanceGreaterThanEvent",
                      .function = address(REL::VariantID(70734, 2255021, 0x14FFE30)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::DistanceEventHandler"), hasObject(c, 1), isAmount(stackFloat(c, 4)) });
                    } },
                { { .binding = "DistanceEventHandler::UnregisterForDistanceEvents",
                      .function = address(REL::RelocationID(1027443, 2255022)),
                      .prologues = { "48895C2408", "4C894C2420", "4C894C2420", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameScript::DistanceEventHandler"), hasObject(c, 1) });
                    } },
                { { .binding = "GameScript::AddItemToContainer",
                      .function = address(REL::VariantID(991278, 2253996, 0x1480D30)),
                      .prologues = { "48895C2408", "48895C2418", "48895C2418", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), given(c, 1), isBool(c.args[3], "its fourth argument") });
                    } },
                { { .binding = "GameVM::UpdateTime",
                      .function = address(REL::VariantID(1304916, 2251301, 0x13F6BE0)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "GameVM") });
                    } },
                { { .binding = "BGSConveyorBelt::Add",
                      .function = address(REL::RelocationID(311089, 2189347)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isName(c, 1), isBool(c.args[3], "its fourth argument"), isBool(c.args[4], "its last argument") });
                    } },
                { { .binding = "BGSConveyorBelt::SetOn",
                      .function = address(REL::VariantID(1493174, 2189352, 0x57F30)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[1], "its argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSConveyorBelt::ContainsConveyorBelt",
                      .function = address(REL::RelocationID(1468553, 2189345)),
                      .prologues = { "4883EC2841B101", "4883EC2841B101", "4883EC2841B101", "4883EC2841B101" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "WorkshopMenu::UpdateRequirements",
                      .function = address(REL::VariantID(931840, 2225003, 0xC063C0)),
                      .prologues = { "488BC455488DA8F8FCFFFF", "488BC455488DA8E8FCFFFF", "488BC455488DA8E8FCFFFF", "488BC455488DA848FDFFFF" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "WorkshopMenu"), isBool(c.args[1], "its argument") });
                    } },
                { { .binding = "WorkshopMenu::ResetInput",
                      .function = address(REL::VariantID(1078490, 2224988, 0xC02880)),
                      .prologues = { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "WorkshopMenu") });
                    } },
                { { .binding = "WorkshopMenu::GetPickRef",
                      .function = address(REL::VariantID(706207, 2225011, 0xC08490)),
                      .sites = callsOf(address(REL::VariantID(706207, 2225011, 0xC08490))) },
                    [](const Call& c) -> std::string {
                        return first({ c.result ? isReference(answerOf(c), 0) : "" });
                    } },
                { { .binding = "Workshop::UpdateItemPositions",
                      .function = address(REL::VariantID(920562, 2194901, 0x1FE6B0)),
                      .prologues = { "40554883EC40", "40554883EC20", "40554883EC20", "40554883EC40" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "Workshop::RepairItem",
                      .function = address(REL::VariantID(243380, 2194899, 0x1FE490)),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0) });
                    } },
                { { .binding = "Workshop::ExtraData::UseDeletedItem",
                      .function = address(REL::VariantID(237835, 2195009, 0x207760)),
                      .prologues = { "4889742410", "48896C2410", "48896C2410", "4889742410" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::ExtraData::IsPowered",
                      .function = address(REL::RelocationID(399664, 2195001)),
                      .prologues = { "48897C2420", "48895C2408", "48895C2408", "48897C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Workshop::GetBudgetFraction",
                      .function = address(REL::RelocationID(1282871, 2194881)),
                      .shape = re::WatchShape::FloatResult,
                      .sites = callsOf(address(REL::RelocationID(1282871, 2194881))) },
                    [](const Call& c) -> std::string {
                        return first({ isAmount(c.floats[0]) });
                    } },
                { { .binding = "Workshop::CanScrapPlacementRef",
                      .function = address(REL::RelocationID(552874, 2195191)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isBool(c.args[2], "its last argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "ExamineMenu::ScrapItem",
                      .function = address(REL::VariantID(1016080, 2223003, 0xB39680)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ExamineMenu") });
                    } },
                { { .binding = "ContainerMenu::StoreAllJunk",
                      .function = address(REL::VariantID(73456, 2248620, 0)),
                      .prologues = { "48895C2418", "488BC44155", "488BC44155", "" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ContainerMenu") });
                    } },
                { { .binding = "ContainerMenu::ShouldPlantExplosiveWeapon",
                      .function = address(REL::RelocationID(177585, 2248623)),
                      .prologues = { "405741564883EC48", "4056574883EC48", "4056574883EC48", "405741564883EC48" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ContainerMenu"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PauseMenu::CheckIfSaveLoadPossible",
                      .function = address(REL::VariantID(425422, 2223965, 0xB8ACC0)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PauseMenu") });
                    } },
                { { .binding = "HUDRollover::SetRolloverName",
                      .function = address(REL::VariantID(93253, 2222000, 0xAB7870)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "HUDCrosshair::UpdateAlpha",
                      .function = address(REL::VariantID(807159, 2220265, 0xA27740)),
                      .prologues = { "40534881ECF0010000", "40534881ECF0010000", "40534881ECF0010000", "40534881ECF0010000" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDCrosshair") });
                    } },
                { { .binding = "HUDMessagesModel::UpdateHUDModel",
                      .function = address(REL::RelocationID(7397, 2220746)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDMessagesModel") });
                    } },
                { { .binding = "HUDExplosivesDataModel::UpdateHUDModel",
                      .function = address(REL::RelocationID(1454466, 2220406)),
                      .prologues = { "4055535657", "4055535657", "4055535657", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDExplosivesDataModel") });
                    } },
                { { .binding = "HUDQuickContainerDataModel::TakeSelectedItem",
                      .function = address(REL::VariantID(1401485, 2221653, 0xA951D0)),
                      .prologues = { "40554156488DAC2458FFFFFF", "48894C2408", "48894C2408", "40554156488DAC2458FFFFFF" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDQuickContainerDataModel"), isHandle(pointerTo(c, 0, 0xD0), 0) });
                    } },
                { { .binding = "HUDQuickContainerDataModel::SelectPrevious",
                      .function = address(REL::VariantID(334609, 2221655, 0xA95A10)),
                      .prologues = { "4883EC288B8174020000", "4883EC288B8174020000", "4883EC288B8174020000", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDQuickContainerDataModel") });
                    } },
                { { .binding = "HUDQuickContainerDataModel::SelectNext",
                      .function = address(REL::VariantID(241368, 2221656, 0xA95AB0)),
                      .prologues = { "4883EC28448B9178020000", "4883EC28448B9178020000", "4883EC28448B9178020000", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "HUDQuickContainerDataModel") });
                    } },
                { { .binding = "CalculateCompassMarkersFunctor::CalculateCompassAngle",
                      .function = address(REL::RelocationID(915287, 2220615)),
                      .prologues = { "48895C2418", "4C8BDC49895B18", "4C8BDC49895B18", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isHandle(c, 1), (c.args[2] & 0xFFFFFFFF) < 1000 ? "" : "its icon is no type" });
                    } },
                { { .binding = "FlashLocationText::ShowLocationText",
                      .function = address(REL::RelocationID(889269, 2223245)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "VATSMenu::UpdatePartInfos",
                      .function = address(REL::VariantID(1496467, 2224765, 0xBF01B0)),
                      .prologues = { "488BC45557", "4055535657", "4055535657", "488BC448895010" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "VATSMenuPrivate::VatsMenuObj"), re::runtimeIndex() == 3 ? given(c, 1) : "" });
                    } },
                { { .binding = "BGSInventoryInterface::GetStealValue",
                      .function = address(REL::RelocationID(641537, 2194019)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), c.args[3] ? isReference(c, 3) : "", isBool(c.args[5], "its last argument") });
                    } },
                { { .binding = "BGSInventoryInterface::SetPlayerHasTakenStack",
                      .function = address(REL::VariantID(95528, 2194023, 0x1ABAD0)),
                      .prologues = { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1) });
                    } },
                { { .binding = "SendUIMessage::SendInventoryUpdateMessage",
                      .function = address(REL::RelocationID(34903, 2249654)),
                      .prologues = { "48895C2408", "4053574155", "4053574155", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isHandle(c, 0) });
                    } },
                { { .binding = "UIUtils::PickScreen",
                      .function = address(REL::VariantID(315374, 2249730, 0x1346640)),
                      .prologues = { "4C8BDC49895B08", "4C8BDC49895B08", "4C8BDC49895B08", "4C8BDC49895B08" },
                      .shape = re::WatchShape::ThisIntTwoFloats },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? endsIn(c, 0, "Camera") : "", isBool(c.args[1], "its second argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PlayerCharacter::ActivatePickRef",
                      .function = address(REL::VariantID(547089, 2233037, 0xF181B0)),
                      .prologues = { "48895C2408", "405355564156", "405355564156", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCharacter"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PlayerCharacter::UpdateSprintInput",
                      .function = address(REL::VariantID(153632, 2233272, 0xF2F630)),
                      .prologues = { "4883EC58488D542468", "488BC44881EC88000000", "488BC44881EC88000000", "4883EC58488D542468" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCharacter") });
                    } },
                { { .binding = "PlayerCharacter::OnExperienceModified",
                      .function = address(REL::RelocationID(569508, 2233291)),
                      .prologues = { "48895C2410", "4053555657", "4053555657", "48895C2410" },
                      .shape = re::WatchShape::ThisFloats },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCharacter"), isAmount(c.floats[0]), std::isfinite(c.floats[1]) ? "" : "its experience is no amount" });
                    } },
                { { .binding = "PlayerCharacter::UseFurniture",
                      .function = address(REL::VariantID(1340894, 2232956, 0xF0BB30)),
                      .prologues = { "488BC4554156", "488BC45556", "488BC45556", "488BC45556" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCharacter"), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Actor::ReactToAttack",
                      .function = address(REL::VariantID(577395, 2231180, 0xE563E0)),
                      .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), c.args[1] ? isReference(c, 1) : "", given(c, 2) });
                    } },
                { { .binding = "TaskQueueInterface::QueueActorReactToAttack",
                      .function = address(REL::VariantID(302072, 2229308, 0xDB00C0)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1), c.args[2] ? isReference(c, 2) : "" });
                    } },
                { { .binding = "Actor::AddWeaponBlood",
                      .function = address(REL::VariantID(1465002, 2230118, 0xDF6B10)),
                      .prologues = { "4C8BDC5657", "4C8BDC5657", "4C8BDC5657", "4C8BDC5657" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), isAmount(c.floats[0]), c.args[3] ? isReference(c, 3) : "" });
                    } },
                { { .binding = "Actor::OnWeaponDrawn",
                      .function = address(REL::VariantID(222070, 2229545, 0xDBE590)),
                      .prologues = { "40534883EC30", "405356574883EC40", "405356574883EC40", "40534883EC30" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0) });
                    } },
                { { .binding = "Actor::ChooseCurrentPackage",
                      .function = address(REL::VariantID(1307309, 2229562, 0xDBF170)),
                      .prologues = { "4889742418", "48896C2410", "48896C2410", "4889742418" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), c.result ? endsIn(answerOf(c), 0, "Package") : "" });
                    } },
                { { .binding = "Actor::GetBloodDecalTexture",
                      .function = address(REL::VariantID(225357, 2229597, 0xDC1ED0)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), c.args[1] ? isClass(c, 1, "BGSImpactDataSet") : "", c.result ? answersClass(c, "BGSTextureSet") : "" });
                    } },
                { { .binding = "Actor::GetBloodSprayModel",
                      .function = address(REL::VariantID(1009286, 2229598, 0xDC1F60)),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), c.args[1] ? isClass(c, 1, "BGSImpactDataSet") : "" });
                    } },
                { { .binding = "Actor::GetGraphSprinting",
                      .function = address(REL::RelocationID(1516567, 2230409)),
                      .prologues = { "4883EC28488B4148", "4883EC28488B4148", "4883EC28488B4148", "4883EC28488B4148" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Actor::AddDetectionListener",
                      .function = address(REL::RelocationID(439077, 2230185)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0), isActor(c, 1), given(c, 2), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::UpdateIdleChatter",
                      .function = address(REL::VariantID(415818, 2232088, 0xE9EF10)),
                      .sites = callsOf(address(REL::VariantID(415818, 2232088, 0xE9EF10))) },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1) });
                    } },
                { { .binding = "AIProcess::IsDefaultSubGraphLoaded",
                      .function = address(REL::VariantID(1225473, 2231753, 0xE8CDF0)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::AreInitialSubGraphsLoaded",
                      .function = address(REL::RelocationID(1280327, 2231748)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::TransitionToExpression",
                      .function = address(REL::RelocationID(288458, 2232478)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1), isName(c, 2), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::OpenEyes", .function = address(REL::RelocationID(913854, 2232475)), .sites = callsOf(address(REL::RelocationID(913854, 2232475))) },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1) });
                    } },
                { { .binding = "AIProcess::CloseEyes", .function = address(REL::RelocationID(1086609, 2232476)), .sites = callsOf(address(REL::RelocationID(1086609, 2232476))) },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1) });
                    } },
                { { .binding = "AIProcess::CloseEyesInstantly",
                      .function = address(REL::RelocationID(1259491, 2232477)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 1) });
                    } },
                { { .binding = "AIProcess::ResetDeferredKillStatus",
                      .function = address(REL::RelocationID(1318960, 2232523)),
                      .prologues = { "488B41084885C0", "488B41084885C0", "488B41084885C0", "488B41084885C0" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "ActorPackage::Clear",
                      .function = address(REL::VariantID(578998, 2231436, 0xE75A20)),
                      .prologues = { "48895C2408", "405741574883EC38", "405741574883EC38", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), c.args[1] ? isActor(c, 1) : "" });
                    } },
                { { .binding = "GamePlayFormulas::CalculateDrowningDamage",
                      .function = address(REL::VariantID(642793, 2209063, 0x652AC0)),
                      .prologues = { "660F6EC10F5BC0", "660F6EC10F5BC0", "660F6EC10F5BC0", "660F6EC10F5BC0" },
                      .shape = re::WatchShape::FloatResult },
                    [](const Call& c) -> std::string {
                        return first({ isAmount(c.floats[0]) });
                    } },
                { { .binding = "GamePlayFormulas::GetDifficultyLegendaryMultipliers",
                      .function = address(REL::RelocationID(746800, 2209078)),
                      .sites = callsOf(address(REL::RelocationID(746800, 2209078))) },
                    [](const Call& c) -> std::string {
                        return first({ (c.args[0] & 0xFFFFFFFF) <= 6 ? "" : "its difficulty is none", isAmount(*arg<float>(c, 1)), isAmount(*arg<float>(c, 2)) });
                    } },
                { { .binding = "PowerArmor::RestoreAfterLoad",
                      .function = address(REL::VariantID(530371, 2219456, 0x9C2A90)),
                      .prologues = { "40534883EC30", "405341564883EC28", "405341564883EC28", "40534883EC30" } },
                    [](const Call& c) -> std::string {
                        return first({ isActor(c, 0) });
                    } },
                { { .binding = "Explosion::CreateLight",
                      .function = address(REL::VariantID(360666, 2236672, 0x1034440)),
                      .prologues = { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Explosion") });
                    } },
                { { .binding = "TESObjectREFR::QuickRelease",
                      .function = address(REL::RelocationID(833698, 2201036)),
                      .prologues = { "4883EC5833C0", "4883EC5833C0", "4883EC5833C0", "4883EC5833C0" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), given(c, 1) });
                    } },
                { { .binding = "TESNPC::CopyHeadPartsFrom",
                      .function = address(REL::RelocationID(760265, 2207459)),
                      .sites = callsOf(address(REL::RelocationID(760265, 2207459))) },
                    [](const Call& c) -> std::string {
                        return first({ (c.args[2] & 0xFFFFFFFF) < 256 ? "" : "its count is too high" });
                    } },
                { { .binding = "TESNPC::GetChargenModelName",
                      .function = address(REL::RelocationID(1493791, 2207383)),
                      .sites = callsOf(address(REL::RelocationID(1493791, 2207383))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 2), std::string_view(arg<char>(c, 0)).contains("_faceBones") ? "" : "it gives no name of a model with face bones" });
                    } },
                { { .binding = "BSFaceGenAnimationData::ResetCurrentMorphs",
                      .function = address(REL::RelocationID(1174798, 2209133)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BSFaceGenAnimationData") });
                    } },
                { { .binding = "BSFaceGenAnimationData::SetLidsFollowEyes",
                      .function = address(REL::VariantID(269877, 2209138, 0x656D30)),
                      .prologues = { "0F2E89B0020000", "0F2E89B0020000", "0F2E89B0020000", "0F2E89B0020000" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BSFaceGenAnimationData") });
                    } },
                { { .binding = "Precipitation::Update",
                      .function = address(REL::VariantID(1298357, 2208820, 0x634990)),
                      .prologues = { "488BC45355", "488BC45355", "488BC45355", "488BC45355" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isAmount(c.floats[0]) });
                    } },
                { { .binding = "BGSShaderParticleGeometryData::UpdateShaderGeometry",
                      .function = address(REL::RelocationID(664025, 2199832)),
                      .shape = re::WatchShape::ThisIntTwoFloats,
                      .sites = callsOf(address(REL::RelocationID(664025, 2199832))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), endsIn(c, 1, "Camera"), isAmount(c.floats[0]) });
                    } },
                { { .binding = "BGSSaveLoadManager::BufferScreenShot",
                      .function = address(REL::VariantID(1234898, 2228079, 0xD3A820)),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "BGSSaveLoadManager::PrepareForLoad",
                      .function = address(REL::VariantID(257955, 2228096, 0xD3B760)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "BGSSaveLoadManager::SaveGame",
                      .function = address(REL::VariantID(954817, 2228036, 0xD36910)),
                      .prologues = { "48895C2410", "48896C2410", "48896C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0),
                            static_cast<std::int32_t>(c.args[2]) == -1 ? "" : std::format("its device is {}", static_cast<std::int32_t>(c.args[2])),
                            isBool(c.args[4], "its fifth argument"),
                            isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSaveLoadManager::LoadGame",
                      .function = address(REL::RelocationID(1257922, 2228039)),
                      .prologues = { "4883EC480FB6442470", "4883EC480FB6442470", "4883EC480FB6442470", "4883EC480FB6442470" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), given(c, 1), isBool(c.args[4], "its fifth argument"), isBool(c.args[5], "its last argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSaveLoadGame::GetChangeFlags",
                      .function = address(REL::VariantID(1299339, 2227900, 0xD26890)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), given(c, 2) });
                    } },
                { { .binding = "BSGraphics::State::SetCameraViewPort",
                      .function = address(REL::VariantID(36372, 2277092, 0x1DA9200)),
                      .shape = re::WatchShape::ThisIntTwoFloats,
                      .sites = callsOf(address(REL::VariantID(36372, 2277092, 0x1DA9200))) },
                    [](const Call& c) -> std::string {
                        // VR gives a camera's near and far distance in one place, 0.1 and 50000
                        const bool areDepths = c.floats[0] >= 0.0F && c.floats[1] >= 0.0F && (c.floats[1] <= 1.0F || c.floats[1] > c.floats[0]);
                        return first({ given(c, 1), areDepths ? "" : std::format("its depths are {} and {}", c.floats[0], c.floats[1]) });
                    } },
                { { .binding = "BSShaderUtil::RenderScene",
                      .function = address(REL::VariantID(1310228, 2317576, 0x27FF820)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Camera"), c.args[1] ? endsIn(c, 1, "Accumulator") : "" });
                    } },
                { { .binding = "BSShaderUtil::SceneRenderState::SceneRenderState",
                      .function = address(REL::VariantID(0, 0, 0x2812BE0)),
                      .prologues = { "", "", "", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[1] ? endsIn(c, 1, "Camera") : "", c.args[2] ? endsIn(c, 2, "Accumulator") : "" });
                    } },
                { { .binding = "DrawWorld::End",
                      .function = address(REL::VariantID(200894, 2318323, 0x284E950)),
                      .sites = callsOf(address(REL::VariantID(200894, 2318323, 0x284E950))) },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "ImageSpaceManager::SetLUTData",
                      .function = address(REL::VariantID(1331100, 2316617, 0x27B0E60)),
                      .sites = callsOf(address(REL::VariantID(1331100, 2316617, 0x27B0E60))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "BSShaderManager::SetLoadedRange",
                      .function = address(REL::VariantID(864616, 2316561, 0x27AE360)),
                      .prologues = { "448B098B4108", "448B098B4104", "448B098B4104", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isRange(c) });
                    } },
                { { .binding = "BSGraphics::Renderer::CreateEmptyTexture",
                      .function = address(REL::VariantID(1024513, 2276912, 0x1D91390)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ (c.args[1] & 0xFFFFFFFF) <= 16384 && c.result ? "" : "it makes no texture" });
                    } },
                { { .binding = "BSTextureDB::TextureExists",
                      .function = address(REL::VariantID(421736, 2274881, 0x1D17030)),
                      .prologues = { "40534881EC50010000", "4881EC48010000", "4881EC48010000", "40534881EC50010000" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BSGraphics::Renderer::DestroyOcclusionQuery",
                      .function = address(REL::RelocationID(685800, 2276962)),
                      .sites = callsOf(address(REL::RelocationID(685800, 2276962))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1) });
                    } },
                { { .binding = "Interface3D::Renderer::RenderMain",
                      .function = address(REL::VariantID(495082, 2222567, 0xB035B0)),
                      .prologues = { "48896C2418", "48896C2418", "48896C2418", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "Interface3D::Renderer::DrawPostFX",
                      .function = address(REL::VariantID(878870, 2222569, 0xB038F0)),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "4889742418" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "Interface3D::Renderer::DrawModelForward",
                      .function = address(REL::VariantID(1525882, 2222571, 0xB04470)),
                      .prologues = { "48895C2408", "4889542410", "4889542410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), c.args[2] ? isClass(c, 2, "ShadowSceneNode") : "", c.args[3] ? endsIn(c, 3, "Camera") : "" });
                    } },
                { { .binding = "Interface3D::Renderer::UpdateLights",
                      .function = address(REL::VariantID(990334, 2222580, 0xB04D60)),
                      .prologues = { "488BC4554154", "488BC4554154", "488BC4554154", "488BC4554154" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), isClass(c, 2, "ShadowSceneNode") });
                    } },
                { { .binding = "PlayerRegionState::CurrentBorderRegionPointTest",
                      .function = address(REL::RelocationID(126515, 2233966)),
                      .prologues = { "48895C2410", "4055574883EC28", "4055574883EC28", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerRegionState"), isPoint(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "ActiveTriggers::IsRefInTrigger",
                      .function = address(REL::RelocationID(1380275, 2208740)),
                      .prologues = { "40534883EC50", "40534883EC50", "40534883EC50", "40534883EC50" } },
                    [](const Call& c) -> std::string {
                        return first({ isHandle(c, 0), isHandle(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESObjectDOOR::CanActorIgnoreLock",
                      .function = address(REL::RelocationID(983195, 2198700)),
                      .prologues = { "48895C2408", "48896C2410", "48896C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isActor(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESObjectDOOR::CanActorUnlock",
                      .function = address(REL::VariantID(185639, 2198701, 0x323F10)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isActor(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESObjectDOOR::HandlePlayerTeleport",
                      .function = address(REL::RelocationID(232839, 2198691)),
                      .prologues = { "4055535657", "4055535657", "4055535657", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESObjectDOOR"), isHandle(c, 1) });
                    } },
                { { .binding = "PlayerCamera::StartIronSightsMode",
                      .function = address(REL::VariantID(290338, 2248370, 0x12CCD50)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCamera") });
                    } },
                { { .binding = "PlayerCamera::StopIronSightsMode",
                      .function = address(REL::VariantID(636194, 2248371, 0x12CCDE0)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCamera") });
                    } },
                { { .binding = "PlayerCamera::IsInFurnitureMode",
                      .function = address(REL::VariantID(808905, 2248372, 0x12CCE20)),
                      .prologues = { "4883EC084C8B9928010000", "48895C2418", "48895C2418", "4883EC084C8B9938010000" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCamera"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "PackageLocation::SetRadius",
                      .function = address(REL::RelocationID(494097, 2211917)),
                      .prologues = { "0FB64108FEC0", "0FB64108FEC0", "0FB64108FEC0", "0FB64108FEC0" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "PipboyManager::EnableRenderer",
                      .function = address(REL::VariantID(309057, 2225468, 0xC34340)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isBool(c.args[1], "its argument") });
                    } },
                { { .binding = "PipboyManager::TriggerVScan",
                      .function = address(REL::VariantID(613441, 2225476, 0xC34720)),
                      .sites = callsOf(address(REL::VariantID(613441, 2225476, 0xC34720))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "PipboyManager::TriggerFlicker",
                      .function = address(REL::VariantID(347152, 2225477, 0xC34750)),
                      .sites = callsOf(address(REL::VariantID(347152, 2225477, 0xC34750))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "ExtraDataList::GetOpenCloseActivateRef",
                      .function = address(REL::RelocationID(980558, 2190328)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isHandle(c, 1) });
                    } },
                { { .binding = "ExtraDataList::GetLevCreaMultiplier",
                      .function = address(REL::RelocationID(1578631, 2190331)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), given(c, 2) });
                    } },
                { { .binding = "TESQueuedHandles::AddRequest",
                      .function = address(REL::RelocationID(1227170, 2192612)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), given(c, 2) });
                    } },
                { { .binding = "FragmentSystem::GetQuestFragment",
                      .function = address(REL::RelocationID(1172553, 2249900)),
                      .prologues = { "48895C2410", "48895C2420", "48895C2420", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isQuest(c, 1), isName(c, 4), isName(c, 5), isBool(c.result, "its answer") });
                    } },
                { { .binding = "MagicItem::Preload",
                      .function = address(REL::RelocationID(68426, 2189833)),
                      .prologues = { "40574883EC70", "405641574881EC88000000", "405641574881EC88000000", "40574883EC70" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Item") });
                    } },
                { { .binding = "BGSConstructibleObject::GetMenuArt",
                      .function = address(REL::RelocationID(1025891, 2197315)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        // until the forms are linked, while the files load, the answer is the art's form ID
                        return first({ isClass(c, 0, "BGSConstructibleObject"), c.result > 0xFFFFFFFF ? answersClass(c, "BGSArtObject") : "" });
                    } },
                { { .binding = "MenuTopicManager::Initialize",
                      .function = address(REL::RelocationID(323804, 2227139)),
                      .prologues = { "488BC45357", "4053574883EC48", "4053574883EC48", "488BC45357" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "MenuTopicManager"), c.args[1] ? isReference(c, 1) : "", c.args[3] ? isClass(c, 3, "TESTopicInfo") : "" });
                    } },
                { { .binding = "MapMarker::GetTrackingRef",
                      .function = address(REL::RelocationID(616987, 2222688)),
                      .prologues = { "488BC444894820", "488BC444894820", "488BC444894820", "488BC444894820" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isHandle(c, 1) });
                    } },
                { { .binding = "RadioManager::HasActiveReceiver",
                      .function = address(REL::VariantID(1019602, 2227679, 0xD0B590)),
                      .prologues = { "40534883EC20", "405341564883EC38", "405341564883EC38", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "RadioManager::GetSceneSoundState",
                      .function = address(REL::VariantID(1164994, 2227681, 0xD0B810)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[1] ? isReference(c, 1) : "" });
                    } },
                { { .binding = "Main::UpdateTexturesAndWait",
                      .function = address(REL::VariantID(567356, 2229488, 0xDBA630)),
                      .sites = callsOf(address(REL::VariantID(567356, 2229488, 0xDBA630))) },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "VatsEffectControl::AddTarget",
                      .function = address(REL::RelocationID(126855, 2194806)),
                      .prologues = { "40534883EC30", "41564883EC30", "41564883EC30", "40534883EC30" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "VatsEffectControl::RemoveTarget",
                      .function = address(REL::RelocationID(1335846, 2194808)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "VatsEffectControl::ClearTargets",
                      .function = address(REL::RelocationID(1415367, 2194809)),
                      .prologues = { "40554883EC20", "40554883EC20", "40554883EC20", "40554883EC20" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "VatsEffectControl::Enable",
                      .function = address(REL::VariantID(499745, 2194803, 0x1F5C70)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isBool(c.args[0], "its first argument"), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "VatsEffectControl::Disable",
                      .function = address(REL::RelocationID(845361, 2194804)),
                      .prologues = { "4883EC2884C9", "40564883EC20", "40564883EC20", "4883EC2884C9" } },
                    [](const Call& c) -> std::string {
                        return first({ isBool(c.args[0], "its argument") });
                    } },
                { { .binding = "VatsEffectTarget::AddTargetObject",
                      .function = address(REL::RelocationID(886596, 2194798)),
                      .sites = callsOf(address(REL::RelocationID(886596, 2194798))) },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1) });
                    } },
                { { .binding = "BGSMod::Attachment::Mod::CalculateModRank",
                      .function = address(REL::RelocationID(1021923, 2197525)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), given(c, 1), given(c, 2), isBool(c.args[3], "its last argument") });
                    } },
                { { .binding = "PipboyMapMenu::CheckFastTravel",
                      .function = address(REL::VariantID(465406, 2224072, 0xB91B80)),
                      .prologues = { "895424104883EC38", "48895C2408", "48895C2408", "895424104883EC38" } },
                    [](const Call& c) -> std::string {
                        return first({ isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSaveLoadManager::LoadMostRecentSave",
                      .function = address(REL::VariantID(1427091, 2228073, 0xD39860)),
                      .prologues = { "4883EC38488B5160", "4883EC38488B5160", "4883EC38488B5160", "4883EC38488B5160" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSaveLoadManager::QuickSave",
                      .function = address(REL::VariantID(1055666, 2228041, 0xD37690)),
                      .prologues = { "40534881EC40010000", "40534881EC40010000", "40534881EC40010000", "40534881EC60010000" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 0) });
                    } },
                { { .binding = "UIUtils::SetScreenPickGeometry",
                      .function = address(REL::VariantID(1458975, 2249729, 0x1346630)),
                      .sites = callsOf(address(REL::VariantID(1458975, 2249729, 0x1346630))) },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? endsIn(c, 0, "Shape") : "" });
                    } },
                { { .binding = "TESObjectCELL::GetVisibilityFileName",
                      .function = address(REL::VariantID(398742, 2200381, 0x3A4B60)),
                      .sites = callsOf(address(REL::VariantID(398742, 2200381, 0x3A4B60))) },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESObjectCELL"), given(c, 1) });
                    } },
                { { .binding = "WorldCameraMode::DoImmediateTransition",
                      .function = address(REL::VariantID(727257, 2214954, 0x831C20)),
                      .prologues = { "4883EC2848895C2438", "", "", "4883EC2848895C2438" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::UndoImmediateTransition",
                      .function = address(REL::VariantID(1058505, 2214955, 0x831DC0)),
                      .sites = callsOf(address(REL::VariantID(1058505, 2214955, 0x831DC0))) },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::DoCameraMoveTransition",
                      .function = address(REL::VariantID(526713, 2214956, 0x831E20)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::UndoCameraMoveTransition",
                      .function = address(REL::RelocationID(1390126, 2214957)),
                      .sites = callsOf(address(REL::RelocationID(1390126, 2214957))) },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::Update",
                      .function = address(REL::RelocationID(1110611, 2214958)),
                      .sites = callsOf(address(REL::RelocationID(1110611, 2214958))) },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::SwitchWorldToLOD",
                      .function = address(REL::RelocationID(32493, 2214961)),
                      .prologues = { "4883EC6848899C2488000000", "405356574157", "405356574157", "4883EC5848895C2478" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "WorldCameraMode::ReturnWorldToNormal",
                      .function = address(REL::RelocationID(84907, 2214962)),
                      .prologues = { "4053564883EC58", "48895C2410", "48895C2410", "4053564883EC58" } },
                    [](const Call&) -> std::string {
                        return {};
                    } },
                { { .binding = "GFx::Value::ObjectInterface::SetDisplayMatrix",
                      .function = address(REL::VariantID(22308, 2286573, 0x2159770)),
                      .prologues = { "48895C2420", "48895C2408", "48895C2408", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ given(c, 1), given(c, 2) });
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

    REBENCH_PROBE("R30", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's bindings that no other probe calls, since the game started, each judged by its arguments while it ran: run it "
                           "after the scenes that make them",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
