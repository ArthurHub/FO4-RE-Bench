// Round 31 (R31), direct calls: small functions of the round no watch can take (too short a start, a result in a float register)
// and that answer from their arguments, called on values of the probe's own and judged by what they have to give.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/Console.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/IOTask.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/Utilities.h"
#include "RE/Bethesda/bhkPickData.h"
#include "RE/Havok/hkbWorldEnums.h"
#include "RE/Havok/hknpConvexShape.h"
#include "RE/Havok/hknpVehicleWheelCollide.h"
#include "RE/NetImmerse/NiPick.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"

namespace re_bench::probe::r31_calls
{
    namespace
    {
        using namespace d_common;
        using Why = std::optional<std::string>;

        bool isNear(const float a_left, const float a_right, const float a_tolerance = 0.0005F)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        /**
         * The flag of the calling thread: off here, and the thread's own byte, so what is written reads back.
         */
        Why consoleMode(Context& ctx)
        {
            auto& mode = RE::ConsoleLog::GetConsoleMode();
            const bool before = mode;
            ctx.note("ConsoleLog::GetConsoleMode", before ? "on" : "off");
            return before ? Why("GetConsoleMode is on while no console command runs") : std::nullopt;
        }

        Why singletons(Context& ctx)
        {
            const auto* meter = RE::BGSAIOperationsMeter::GetSingleton();
            const auto* paths = RE::BSPathManager::GetSingletonData();
            ctx.note("BGSAIOperationsMeter::GetSingleton", meter ? std::format("limit {}, most in a frame {}", meter->operationLimit, meter->mostOperations) : "null");
            if (!meter || meter->operationLimit == 0 || meter->operationLimit > 100000 || meter->refused > 100000) {
                return "BGSAIOperationsMeter::GetSingleton isn't the meter: its limit or its count makes no sense";
            }
            if (paths != RE::BSPathManager::QInstance()) {
                return "BSPathManager::GetSingletonData isn't what QInstance returns";
            }
            std::array<std::uintptr_t, 2> words{};
            std::memcpy(words.data(), paths, sizeof(words));
            ctx.note("BSPathManager::GetSingletonData", std::format("{:X} {:X}", words[0], words[1]));
            return words[0] || words[1] ? std::nullopt : Why("BSPathManager::GetSingletonData is empty in a running world");
        }

        /**
         * A drawn-geometry ray from the player's chest down: each hit has to lie on the ray, at the distance it says, inside the
         * bound of the mesh it names, and the closest comes first.
         */
        Why pick(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto* root = RE::Main::GetWorldRootNode();
            if (!root) {
                return "no world root to pick in";
            }
            const RE::NiPoint3 from{ player->GetPositionX(), player->GetPositionY(), player->GetPositionZ() + 90.0F };
            const RE::NiPoint3 down{ 0.0F, 0.0F, -1.0F };
            RE::NiPick pick;
            pick.root.reset(root);
            const bool hit = pick.PickObjects(from, down);
            ctx.note("NiPick::PickObjects", std::format("{}, {} hits", hit, pick.results.count));
            if (!hit || pick.results.count == 0) {
                return "NiPick::PickObjects found nothing below the player";
            }
            float last = 0.0F;
            for (std::uint32_t i = 0; i < pick.results.count; ++i) {
                const auto* record = pick.results[static_cast<std::uint16_t>(i)];
                if (!record || !record->object) {
                    return std::format("hit {} names no object", i);
                }
                const auto& at = record->position;
                const auto& bound = record->object->worldBound;
                if (!isNear(at.x, from.x, 0.5F) || !isNear(at.y, from.y, 0.5F) || !isNear(from.z - at.z, record->distance, 0.5F)) {
                    return std::format("hit {} at {:.1f} {:.1f} {:.1f}, distance {:.1f}, is not on the ray", i, at.x, at.y, at.z, record->distance);
                }
                const float dx = at.x - bound.center.x, dy = at.y - bound.center.y, dz = at.z - bound.center.z;
                if (std::sqrt(dx * dx + dy * dy + dz * dz) > bound.fRadius + 1.0F) {
                    return std::format("hit {} lies outside the bound of {}", i, record->object->name.c_str());
                }
                if (record->distance < last) {
                    return "the hits aren't sorted by distance";
                }
                last = record->distance;
            }
            return std::nullopt;
        }

        /**
         * The four curves at the ends and at a quarter, by the polynomials the names stand for.
         */
        Why blendCurves(Context& ctx)
        {
            // a mod may take the function's choice of a curve out, which leaves the straight line for all four
            const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(703643, 2258401) };
            const auto code = REL::guarded_read<std::array<std::uint8_t, 0x40>>(at.address()).value_or(std::array<std::uint8_t, 0x40>{});
            constexpr std::array<std::uint8_t, 8> NOTHING{ 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90 };
            const bool isPatched = !std::ranges::search(code, NOTHING).empty();
            constexpr std::array QUARTER{ 0.15625F, 0.25F, 0.296875F, 0.109375F };
            std::string text;
            Why wrong;
            for (std::int32_t curve = 0; curve < 4; ++curve) {
                const float start = RE::hkbBlendCurveUtils::evaluateBlendCurve(curve, 0.0F);
                const float quarter = RE::hkbBlendCurveUtils::evaluateBlendCurve(curve, 0.25F);
                const float end = RE::hkbBlendCurveUtils::evaluateBlendCurve(curve, 1.0F);
                text += std::format("{}: {:.4f} {:.4f} {:.4f}; ", curve, start, quarter, end);
                if (!isNear(start, 0.0F) || !isNear(quarter, isPatched ? 0.25F : QUARTER[static_cast<std::size_t>(curve)]) || !isNear(end, 1.0F)) {
                    wrong = std::format("blend curve {} gives {:.4f} {:.4f} {:.4f}", curve, start, quarter, end);
                }
            }
            ctx.note("hkbBlendCurveUtils::evaluateBlendCurve", (isPatched ? "not judged, a mod took the choice of a curve out: " : "") + text);
            return wrong;
        }

        /**
         * The degrade level never falls with the distance, and is 0 at the camera unless the player's flag holds it at 2.
         */
        Why degradeLevels(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t last = 0;
            std::string text;
            for (const float away : { 0.0F, 1000.0F, 5000.0F, 20000.0F, 1000000.0F }) {
                const RE::NiPoint3 place{ player->GetPositionX() + away, player->GetPositionY(), player->GetPositionZ() };
                const auto level = RE::GetDesiredDegradeLevel(place, 200.0F);
                text += std::format("{} ", level);
                if (level < last || level > 2) {
                    return std::format("GetDesiredDegradeLevel: {} at {:.0f}, after {}", level, away, last);
                }
                last = level;
            }
            ctx.note("GetDesiredDegradeLevel", text);
            return last == 2 ? std::nullopt : Why("GetDesiredDegradeLevel isn't 2 far away");
        }

        /**
         * The constructor for a ray: the filter where the member is, and both points in the same scale.
         */
        Why pickData(Context& ctx)
        {
            const RE::NiPoint3 from{ 700.0F, -1400.0F, 2100.0F }, to{ 1400.0F, 700.0F, -350.0F };
            alignas(16) std::array<std::byte, sizeof(RE::bhkPickData)> memory{};
            auto* data = reinterpret_cast<RE::bhkPickData*>(memory.data());
            RE::CFilter filter{};
            std::memset(&filter, 0, sizeof(filter));
            reinterpret_cast<std::uint32_t&>(filter) = 0x00060029;
            if (data->ctor(filter, from, to) != data) {
                return "bhkPickData's constructor doesn't return the object";
            }
            std::array<float, 4> start{}, end{};
            std::memcpy(start.data(), &data->rayOrigin, sizeof(start));
            std::memcpy(end.data(), &data->rayDest, sizeof(end));
            const float scale = start[0] / from.x;
            ctx.note("bhkPickData::ctor", std::format("scale {:.6f}, filter {:X}", scale, reinterpret_cast<std::uint32_t&>(data->collisionFilter)));
            // the end is kept as a point or as the way from the start
            const auto matches = [&](const RE::NiPoint3& a_want) {
                return isNear(end[0], a_want.x * scale, 0.01F) && isNear(end[1], a_want.y * scale, 0.01F) && isNear(end[2], a_want.z * scale, 0.01F);
            };
            const RE::NiPoint3 way{ to.x - from.x, to.y - from.y, to.z - from.z };
            if (scale < 0.005F || scale > 0.05F || !isNear(start[1], from.y * scale, 0.01F) || !isNear(start[2], from.z * scale, 0.01F) || !(matches(to) || matches(way))) {
                return "bhkPickData's constructor didn't put the ray's points where the members are";
            }
            return reinterpret_cast<std::uint32_t&>(data->collisionFilter) == 0x00060029 && !data->world ? std::nullopt
                                                                                                         : Why("bhkPickData's constructor lost the filter, or left a world");
        }

        /**
         * A wheel's shape, by its class. It is the probe's, and given back.
         */
        Why wheelShape(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::hknpVehicleLinearCastWheelCollide)> unused{};
            auto* shape = reinterpret_cast<RE::hknpVehicleLinearCastWheelCollide*>(unused.data())->createWheelShape(0.3F, 0.5F);
            const auto name = className(shape);
            const bool convex = r31_common::isA(shape, "hknpConvexShape");
            ctx.note("createWheelShape", name);
            if (convex) {
                shape->RemoveReference();
            }
            return convex ? std::nullopt : Why(std::format("createWheelShape made {}", name));
        }

        Why schedule(Context& ctx)
        {
            RE::PackageSchedule one, two;
            std::memset(static_cast<void*>(&one), 0, sizeof(one));
            std::memset(static_cast<void*>(&two), 0, sizeof(two));
            one.psData = { .month = 3, .dayOfWeek = 2, .date = 17, .hour = 14, .min = 30, .duration = 90 };
            two.Copy(&one);
            two.Copy(nullptr);
            const auto& got = two.psData;
            ctx.note("PackageSchedule::Copy", std::format("{} {} {} {}:{} for {}", got.month, got.dayOfWeek, got.date, got.hour, got.min, got.duration));
            return got.month == 3 && got.dayOfWeek == 2 && got.date == 17 && got.hour == 14 && got.min == 30 && got.duration == 90
                       ? std::nullopt
                       : Why("PackageSchedule::Copy didn't take the schedule over");
        }

        /**
         * The setter writes the flag the getter reads; the frame's own value is put back.
         */
        Why firstPersonInWorld(Context& ctx)
        {
            const bool before = RE::DrawWorld::GetFirstPersonInWorld();
            RE::DrawWorld::SetFirstPersonInWorld(!before);
            const bool turned = RE::DrawWorld::GetFirstPersonInWorld();
            RE::DrawWorld::SetFirstPersonInWorld(before);
            const bool back = RE::DrawWorld::GetFirstPersonInWorld();
            ctx.note("DrawWorld::SetFirstPersonInWorld", std::format("{} -> {} -> {}", before, turned, back));
            return turned != before && back == before ? std::nullopt : Why("SetFirstPersonInWorld doesn't set what GetFirstPersonInWorld reads");
        }

        Why batchEnabled(Context& ctx)
        {
            const bool on = RE::CullingJob::QBatchEnabled();
            ctx.note("CullingJob::QBatchEnabled", on ? "true" : "false");
            return on ? Why("QBatchEnabled is true") : std::nullopt;
        }

        /**
         * The weight triangle: the three pure weights are its corners, and the even mix is their middle and inside. 1.10.163 and VR
         * have the function.
         */
        Why weightTriangle(Context& ctx)
        {
            std::array<RE::NiPoint2, 4> at{};
            constexpr float THIRD = 1.0F / 3.0F;
            const std::array<RE::NiPoint3, 4> weights{ RE::NiPoint3{ 1.0F, 0.0F, 0.0F },
                RE::NiPoint3{ 0.0F, 1.0F, 0.0F },
                RE::NiPoint3{ 0.0F, 0.0F, 1.0F },
                RE::NiPoint3{ THIRD, THIRD, THIRD } };
            bool inside = false;
            for (std::size_t i = 0; i < weights.size(); ++i) {
                inside = RE::BGSChargenUtils::ConvertWeightToTriangleCoord(at[i], weights[i]);
            }
            ctx.note("ConvertWeightToTriangleCoord",
                std::format("{:.3f} {:.3f}, {:.3f} {:.3f}, {:.3f} {:.3f}, middle {:.3f} {:.3f}", at[0].x, at[0].y, at[1].x, at[1].y, at[2].x, at[2].y, at[3].x, at[3].y));
            const float area = (at[1].x - at[0].x) * (at[2].y - at[0].y) - (at[2].x - at[0].x) * (at[1].y - at[0].y);
            const bool middle = isNear(at[3].x, (at[0].x + at[1].x + at[2].x) * THIRD) && isNear(at[3].y, (at[0].y + at[1].y + at[2].y) * THIRD);
            return inside && middle && std::abs(area) > 0.1F ? std::nullopt : Why("ConvertWeightToTriangleCoord gives no triangle");
        }

        /**
         * The action, by its form: an action with the editor's name where the game keeps names. 1.10.163 and VR have the function.
         */
        Why baseStateAction(Context& ctx)
        {
            const auto* action = RE::AnimationSystemUtils::GetDefaultObjectForActionInitializeToBaseState();
            ctx.note("GetDefaultObjectForActionInitializeToBaseState", className(action));
            return r31_common::isA(action, "BGSAction") ? std::nullopt : Why("GetDefaultObjectForActionInitializeToBaseState gives no action");
        }

        /**
         * A variable of the player's own graph of each type set to another value, read back through the player, and put back.
         * 1.10.163 and VR have the setters.
         */
        Why graphVariables(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!player->GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty()) {
                return "the player has no animation graph";
            }
            auto& graph = *manager->graph[manager->activeGraph < manager->graph.size() ? manager->activeGraph : 0];
            int judged = 0;
            for (const char* text : { "Speed", "Direction", "TurnDelta", "speedWalk" }) {
                const RE::BSFixedString name(text);
                float before = 0.0F, after = 0.0F;
                if (player->GetGraphVariableImplFloat(name, before) && graph.SetVariableImpl(name, before + 1.5F)) {
                    player->GetGraphVariableImplFloat(name, after);
                    const bool restored = graph.SetVariableImpl(name, before);
                    ctx.note("SetVariableImpl(float)", std::format("{}: {} -> {}, restored {}", text, before, after, restored));
                    if (!isNear(after, before + 1.5F)) {
                        return std::format("SetVariableImpl left the float {} at {}", text, after);
                    }
                    ++judged;
                    break;
                }
            }
            for (const char* text : { "iState", "iSyncIdleLocomotion", "iSyncTurnState", "iIsPlayer" }) {
                const RE::BSFixedString name(text);
                std::int32_t before = 0, after = 0;
                if (player->GetGraphVariableImplInt(name, before) && graph.SetVariableImpl(name, before + 1)) {
                    player->GetGraphVariableImplInt(name, after);
                    const bool restored = graph.SetVariableImpl(name, before);
                    ctx.note("SetVariableImpl(int)", std::format("{}: {} -> {}, restored {}", text, before, after, restored));
                    if (after != before + 1) {
                        return std::format("SetVariableImpl left the number {} at {}", text, after);
                    }
                    ++judged;
                    break;
                }
            }
            for (const char* text : { "bAllowRotation", "IsPlayer", "bIsPlayer", "bEquipOk", "IsFirstPerson" }) {
                const RE::BSFixedString name(text);
                bool before = false, after = false;
                if (player->GetGraphVariableImplBool(name, before) && graph.SetVariableImpl(name, !before)) {
                    player->GetGraphVariableImplBool(name, after);
                    const bool restored = graph.SetVariableImpl(name, before);
                    ctx.note("SetVariableImpl(bool)", std::format("{}: {} -> {}, restored {}", text, before, after, restored));
                    if (after == before) {
                        return std::format("SetVariableImpl didn't turn the bool {}", text);
                    }
                    ++judged;
                    break;
                }
            }
            return judged == 3 ? std::nullopt : Why(std::format("the player's graph had a variable of only {} of the 3 types", judged));
        }

        Step calls(Context& ctx)
        {
            std::vector<Why> checks{ consoleMode(ctx),
                singletons(ctx),
                pick(ctx),
                blendCurves(ctx),
                degradeLevels(ctx),
                pickData(ctx),
                wheelShape(ctx),
                schedule(ctx),
                firstPersonInWorld(ctx),
                batchEnabled(ctx) };
            // the newer compilers have these inlined: asking for an address there ends the game
            if (re::runtimeIndex() == 0 || re::runtimeIndex() == 3) {
                checks.push_back(weightTriangle(ctx));
                checks.push_back(baseStateAction(ctx));
                checks.push_back(graphVariables(ctx));
            }
            const auto wrong = firstOf(checks);
            return wrong ? Step::fail(*wrong) : Step::pass(std::format("{} groups of calls gave what they have to", checks.size()));
        }
    }

    REBENCH_PROBE("R31", "calls", Safety::Mutating,
        { .needs = { "world" }, .description = "small functions no watch can take, called on the probe's own values; the player's graph variables are put back" }, calls);
}
