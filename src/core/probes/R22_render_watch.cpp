// Round 22 (r22), rendering, the engine's own calls: the bindings that only the game's draw, load and culling code call.
// Their watches are written at plugin load, so they see the calls of the session's start too; the few called thousands
// of times a frame are hooked when their probe runs.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DrawFunctions.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r22_render_watch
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
            // the calls after which the argument was an object no longer, and what the last of them had
            std::uint32_t gone = 0;
            std::string lastGone;
        };

        struct Table
        {
            std::vector<Watched> bindings;
            std::vector<std::unique_ptr<Judged>> judged;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class T>
        const T* arg(const Call& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<const T*>(a_call.args[a_index]);
        }

        // how a check ends whose argument can't be read as an object
        constexpr std::string_view GONE = "no object after the call";

        std::string isPointer(const Call& a_call, const std::size_t a_index)
        {
            return a_call.args[a_index] >= 0x10000 && a_call.args[a_index] < 0x7FFFFFFFFFFF ? "" : std::format("argument {} is {:#x}, no address", a_index, a_call.args[a_index]);
        }

        std::string isClass(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == a_class ? "" : std::format("argument {} is a {}, not a {}", a_index, name, a_class);
        }

        /**
         * Whether an argument's class is one of a family that shares the end of its name.
         */
        std::string endsIn(const Call& a_call, const std::size_t a_index, const std::string_view a_end)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name.ends_with(a_end) ? "" : std::format("argument {} is a {}, no {}", a_index, name, a_end);
        }

        std::string endsWith(const Call& a_call, const std::size_t a_index, const std::string_view a_end)
        {
            const std::string_view text = a_call.args[a_index] ? arg<char>(a_call, a_index) : "";
            return text.size() >= a_end.size() && _strnicmp(text.data() + text.size() - a_end.size(), a_end.data(), a_end.size()) == 0
                       ? ""
                       : std::format("argument {} is '{}', not a {} file", a_index, text, a_end);
        }

        /**
         * Whether the tiled lighting's side that is filled now ends with the light the call added: its count, its record's
         * radius and color, and its buffer. Another thread may have added a few since.
         */
        std::string tiledRecord(const Call& a_call)
        {
            namespace T = RE::BSDFTiledLighting;
            const auto side = T::GetWriteSide();
            if (side > 1) {
                return std::format("the write side is {}", side);
            }
            const auto count = T::GetLightCounts()[side];
            if (count == 0 || count > T::MAX_LIGHTS || !T::GetLightBuffers()[side]) {
                return std::format("side {} has {} lights, or no buffer", side, count);
            }
            const auto* color = arg<RE::NiColor>(a_call, re::runtimeIndex() == 3 ? 4 : 3);
            for (std::size_t back = 1; back <= std::min<std::size_t>(count, 16); ++back) {
                const auto& record = T::GetLightRecords()[side][count - back];
                if (std::fabs(record.radius - a_call.floats[0]) < 0.001F && std::fabs(record.color.r - color->r) < 0.001F && std::fabs(record.color.b - color->b) < 0.001F) {
                    return "";
                }
            }
            return std::format("no record at the end of side {} has the light's radius and color", side);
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

        /**
         * Whether an argument is an object of the scene graph: its NiRTTI chain ends in NiAVObject.
         */
        std::string isScene(const Call& a_call, const std::size_t a_index)
        {
            const auto* object = arg<RE::NiObject>(a_call, a_index);
            const auto name = className(object);
            if (!object || name == "?") {
                const auto* table = isPointer(a_call, a_index).empty() ? reinterpret_cast<const std::uintptr_t*>(object) : nullptr;
                return std::format("argument {} ({:#x}, vtable {:#x}) is {}", a_index, a_call.args[a_index], table ? *table : 0, GONE);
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

        std::string inRange(const Call& a_call, const std::size_t a_index, const std::int32_t a_first, const std::int32_t a_end)
        {
            const auto value = static_cast<std::int32_t>(a_call.args[a_index]);
            return value >= a_first && value < a_end ? "" : std::format("argument {} is {}, not {} to {}", a_index, value, a_first, a_end - 1);
        }

        std::string isNumber(const Call& a_call, const std::size_t a_index)
        {
            return std::isfinite(a_call.floats[a_index]) ? "" : std::format("float {} isn't a number", a_index);
        }

        std::string isPoint(const Call& a_call, const std::size_t a_index)
        {
            const auto* point = arg<RE::NiPoint3>(a_call, a_index);
            return point && std::abs(point->x) < 1.0e7F && std::abs(point->y) < 1.0e7F && std::abs(point->z) < 1.0e7F
                       ? ""
                       : std::format("argument {} is no place in the world", a_index);
        }

        /**
         * Whether an argument points at a cell coordinate.
         */
        std::string isCell(const Call& a_call, const std::size_t a_index)
        {
            const auto cell = *arg<std::int32_t>(a_call, a_index);
            return std::abs(cell) < 2048 ? "" : std::format("argument {} is {}, no cell", a_index, cell);
        }

        /**
         * Whether argument 1 is a key of the precombined index that names a loaded worldspace or a cell's form ID.
         */
        std::string isCellKey(const Call& a_call)
        {
            const auto& key = *arg<RE::BGSCombinedCellGeometryDB::CDXInfoKey>(a_call, 1);
            const auto id = static_cast<std::uint32_t>(key.key >> 32);
            const auto name = className(RE::TESForm::GetFormByID(id));
            const bool interior = (key.key & RE::BGSCombinedCellGeometryDB::CDXInfoKey::kInterior) != 0;
            return name == (interior ? "TESObjectCELL" : "TESWorldSpace") ? "" : std::format("its key {:#x} names {:08X}, a {}", key.key, id, name);
        }

        std::string isTerrainNode(const RE::BGSTerrainNode* a_node)
        {
            const auto level = a_node ? a_node->GetLevel() : 0;
            // the root is as wide as its worldspace; every other level is a power of two from 4 on
            return level >= 4 && level <= 1024 && (level & (level - 1)) == 0 ? "" : std::format("its square is {} cells wide", level);
        }

        std::string isPacked(const Call& a_call)
        {
            const auto name = className(arg<void>(a_call, 0));
            return name == "BSPackedCombinedGeomDataExtra" || name == "BSPackedCombinedSharedGeomDataExtra" ? "" : std::format("its data is a {}", name);
        }

        std::string isSky(const Call& a_call)
        {
            return is(a_call, 0, RE::Sky::GetSingleton(), "the sky");
        }

        std::string isWater(const Call& a_call)
        {
            return is(a_call, 0, RE::TESWaterSystem::GetSingleton(), "the water system");
        }

        std::string isState(const Call& a_call)
        {
            return is(a_call, 0, RE::BSGraphics::State::GetSingleton(), "the graphics state");
        }

        /**
         * Whether the TAA jitter is one: under a pixel's width either way.
         */
        std::string jitter()
        {
            const auto* state = RE::BSGraphics::State::GetSingleton();
            return std::abs(state->offsetX) < 1.0F && std::abs(state->offsetY) < 1.0F ? "" : std::format("the jitter is ({}, {})", state->offsetX, state->offsetY);
        }

        /**
         * Whether a light lookup gave nothing or the scene light of the NiLight it was asked for.
         */
        std::string givesLight(const Call& a_call)
        {
            const auto* light = reinterpret_cast<const RE::BSLight*>(a_call.result);
            if (!light) {
                return "";
            }
            const auto name = className(light);
            return name.ends_with("Light") && light->light.get() == arg<RE::NiLight>(a_call, 1) ? "" : std::format("it gives a {} that isn't the light's", name);
        }

        template <class T>
        std::uintptr_t address(const T a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        /**
         * The address of a call: the function that makes it (og and ng IDs, VR's rva) and the call's offset in it, for a
         * binding whose start can't be hooked. 0 on a runtime whose function is 0.
         */
        std::uintptr_t callAt(const std::array<std::uint64_t, 3> a_caller, const std::array<std::uint64_t, 3> a_offset)
        {
            const auto runtime = re::runtimeIndex();
            const auto index = runtime == 3 ? 2 : runtime == 0 ? 0 : 1;
            return a_caller[index] ? address(REL::VariantID(a_caller[0], a_caller[1], a_caller[2])) + a_offset[index] : 0;
        }

        /**
         * The first of some answers that names something wrong.
         */
        std::string firstOf(const std::initializer_list<std::string> a_answers)
        {
            for (const auto& answer : a_answers) {
                if (!answer.empty()) {
                    return answer;
                }
            }
            return {};
        }

        std::vector<Watched> loadBindings()
        {
            return {
                { { .binding = "MuzzleFlash::AttachLight",
                      .function = address(REL::RelocationID(1163239, 2236920)),
                      .prologues = { "40574883EC50", "40574883EC50", "40574883EC50", "40574883EC50" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "MuzzleFlash::UpdateLight",
                      .function = address(REL::RelocationID(976501, 2236921)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isBool(c.args[1], "argument 1")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenUtils::FaceGenData::Reset",
                      .function = address(REL::RelocationID(706094, 2209499)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSFaceGenUtils::PrepareHeadPartForShaders",
                      .function = address(REL::RelocationID(1434907, 2209538)),
                      .prologues = { "488BC44C894820", "488BC44C894820", "488BC44C894820", "488BC44C894820" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isClass(c, 0, "BSFaceGenNiNode")).empty() && (why = isClass(c, 1, "BGSHeadPart")).empty() && (why = isClass(c, 2, "TESNPC")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenUtils::RemoveHeadPartOnActor",
                      .function = address(REL::RelocationID(1511806, 2209546)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isReference(c, 0)).empty() && (why = isClass(c, 1, "BGSHeadPart")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenUtils::HighlightHair",
                      .function = address(REL::RelocationID(410768, 2209554)),
                      .prologues = { "4883EC4833C0", "4883EC4833C0", "4883EC4833C0", "4883EC4833C0" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "BSFaceGenUtils::RemoveHairHighlight",
                      .function = address(REL::RelocationID(611347, 2209552)),
                      .prologues = { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "BSFaceGenUtils::PollFaceCustomizationLoads",
                      .function = address(REL::RelocationID(114103, 2209526)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenUtils::RenderFaceCustomizationTextures",
                      .function = address(REL::RelocationID(459377, 2209527)),
                      .prologues = { "4881ECA8000000", "4881ECA8000000", "4881ECA8000000", "4881EC68030000" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::CDX::Register",
                      .function = address(REL::RelocationID(1255135, 2199424)),
                      .prologues = { "488BC448894808", "488BC448894808", "488BC448894808", "488BC448894808" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = endsWith(c, 1, ".cdx")).empty());
                        return why;
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::CDX::BatchRequest",
                      .function = address(REL::RelocationID(321633, 2199283)),
                      .prologues = { "48895C2410", "4C8BDC5355", "4C8BDC5355", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isCellKey(c)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::CDX::PreloadGrid",
                      .function = address(REL::RelocationID(733297, 2199284)),
                      .prologues = { "44894C2420", "488BC444894820", "488BC444894820", "44894C2420" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = c.args[4] ? isClass(c, 4, "TESWorldSpace") : "").empty());
                        return why;
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::CDX::GetHasDataForCell",
                      .function = address(REL::RelocationID(478254, 2199380)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isPointer(c, 0)).empty() && (why = isCellKey(c)).empty() && (why = isPointer(c, 2)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::LoadTask::ProcessTriShape",
                      .function = address(REL::RelocationID(1050164, 2199414)),
                      .prologues = { "415441564883EC48", "488BC44156", "488BC44156", "415441564883EC48" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "LoadTask")).empty() && (why = endsIn(c, 1, "TriShape")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainManager::Update",
                      .function = address(REL::RelocationID(1011681, 2213602)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPoint(c, 1)).empty() &&
                                          (why = *arg<std::uint32_t>(c, 2) < 8 ? "" : "its kind isn't small").empty() && (why = isBool(c.args[3], "argument 3")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainManager::SetNeedsImmediateUpdate",
                      .function = address(REL::RelocationID(915544, 2213605)),
                      .prologues = { "40564883EC40", "40564883EC40", "40564883EC40", "40564883EC40" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isCell(c, 1)).empty() && (why = isCell(c, 2)).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainManager::UnloadAll",
                      .function = address(REL::RelocationID(594795, 2213612)),
                      .prologues = { "405341544155", "405341544155", "405341544155", "405341544155" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isBool(c.args[1], "argument 1")).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainManager::RestoreCullState",
                      .function = address(REL::RelocationID(45609, 2213624)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BGSTerrainManager::GetChunkForPoint",
                      .function = address(REL::RelocationID(1419817, 2213608)),
                      .prologues = { "488B49104885C9", "488B49104885C9", "488B49104885C9", "488B49104885C9" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPoint(c, 1)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainNode::UpdateWaterVisibility",
                      .function = address(REL::RelocationID(529133, 2213664)),
                      .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainNode::UpdateBlockVisibility",
                      .function = address(REL::RelocationID(62705, 2213665)),
                      .prologues = { "40534881EC80000000", "40534883EC70", "40534883EC70", "4C8BDC534881EC90000000" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainNode>(c, 0));
                    } },
                { { .binding = "BGSTerrainNode::BuildCellCache",
                      .function = address(REL::RelocationID(1079398, 2213679)),
                      .prologues = { "48895C2418", "4889542410", "4889542410", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainNode::Show",
                      .function = address(REL::RelocationID(578083, 2213669)),
                      .prologues = { "4889742410", "4889742410", "4889742410", "4889742410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = isBool(c.args[1], "argument 1")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainNode::GetNodeForPoint",
                      .function = address(REL::RelocationID(449254, 2213663)),
                      .prologues = { "48896C2418", "48896C2410", "48896C2410", "48896C2418" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = isPoint(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainNode::GetChunkForPoint",
                      .function = address(REL::RelocationID(822597, 2213661)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = isPoint(c, 1)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainChunk::Attach",
                      .function = address(REL::RelocationID(1118335, 2213538)),
                      .prologues = { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node);
                    } },
                { { .binding = "BGSTerrainChunk::Detach",
                      .function = address(REL::RelocationID(824959, 2213540)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node);
                    } },
                { { .binding = "BGSTerrainChunk::Show",
                      .function = address(REL::RelocationID(1115313, 2213547)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node);
                    } },
                { { .binding = "BGSTerrainChunk::Hide",
                      .function = address(REL::RelocationID(503880, 2213546)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node);
                    } },
                { { .binding = "BGSTerrainChunk::Prepare",
                      .function = address(REL::RelocationID(1339886, 2213552)),
                      .prologues = { "4055574154", "4C8BDC5557", "4C8BDC5557", "4055574154" } },
                    [](const Call& c) -> std::string {
                        return isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node);
                    } },
                { { .binding = "BGSTerrainChunk::AttachWater",
                      .function = address(REL::RelocationID(92673, 2213543)),
                      .prologues = { "48895C2420", "4053574883EC38", "4053574883EC38", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.args[0], "its argument");
                    } },
                { { .binding = "BGSTerrainChunk::GetTexture",
                      .function = address(REL::RelocationID(811324, 2213541)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainChunk>(c, 0)->node)).empty() && (why = c.result ? "" : "it gives none").empty());
                        return why;
                    } },
                { { .binding = "BGSTerrainManager::GetLODWorld",
                      .function = address(REL::RelocationID(391158, 2213626)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "TESObjectCELL");
                    } },
                { { .binding = "BSShaderData::LoadAndApplyMaterialData",
                      .function = address(REL::RelocationID(1172558, 2316351)),
                      .site = callAt({ 365593, 0, 0x279D850 }, { 0x23, 0, 0x23 }) },
                    [](const Call& c) -> std::string {
                        return isScene(c, 0);
                    } },
                { { .binding = "BSShaderData::AddShaderProperty",
                      .function = address(REL::RelocationID(631265, 2316336)),
                      .prologues = { "405356574154", "405356574154", "405356574154", "405356574154" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isScene(c, 1)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderData::SetupDataLightingShader",
                      .function = address(REL::RelocationID(559354, 2316342)),
                      .prologues = { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isClass(c, 1, "BSLightingShaderProperty")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderData::SetupEffectShaderProperty",
                      .function = address(REL::RelocationID(583873, 2316343)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isClass(c, 1, "BSEffectShaderProperty")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderData::SetupShaderFlags",
                      .function = address(REL::RelocationID(1253344, 2316339)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = endsIn(c, 1, "ShaderProperty")).empty() && (why = c.args[2] ? isScene(c, 2) : "").empty() &&
                                          (why = isBool(c.args[3], "argument 3")).empty() && (why = isBool(c.args[4], "argument 4")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderData::CopyTemplateData",
                      .function = address(REL::RelocationID(1570304, 2316354)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSShaderData::LoadFromJSONStream",
                      .function = address(REL::RelocationID(656029, 2316348)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPointer(c, 1)).empty() &&
                                          (why = std::strchr(arg<char>(c, 1), 0x7B) ? "" : "its text is no JSON object").empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSDFTiledLighting::AddLight",
                      .function = (re::runtimeIndex() == 3 ? address(REL::VariantOffset(0, 0, 0x2889940)) : address(REL::VariantID(1250844, 2318542, 0))),
                      .site = callAt({ 999390, 2317525, 0x27EE2F0 }, { 0x281, 0x2A3, 0x6BB }),
                      .shape = re::runtimeIndex() == 3 ? re::WatchShape::ThreeIntsFloat : re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        return firstOf({ isUnder(c, 0, 8),
                            isPointer(c, 1),
                            re::runtimeIndex() == 3 ? isPointer(c, 2) : isPointer(c, 3),
                            c.floats[0] > 0.0F ? "" : "its radius isn't above 0",
                            tiledRecord(c) });
                    } },
                { { .binding = "TESWaterSystem::AddWaterRecurse",
                      .function = address(REL::RelocationID(558036, 2213933)),
                      .prologues = { "4883EC48488B442470", "4883EC48488B442470", "4883EC48488B442470", "4883EC48488B442470" },
                      .shape = re::WatchShape::ThreeIntsFloat },
                    [](const Call& c) -> std::string {
                        return firstOf({ is(c, 0, RE::TESWaterSystem::GetSingleton(), "the water system"),
                            c.args[1] ? isScene(c, 1) : "",
                            c.args[2] ? isClass(c, 2, "TESWaterForm") : "",
                            isNumber(c, 0) });
                    } },
                { { .binding = "BSFaceGenManager::UpdatePendingCustomizationTextures",
                      .function = address(REL::RelocationID(1221878, 2209309)),
                      .prologues = { "4055535657", "48895C2410", "48895C2410", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::BSFaceGenManager::GetSingleton(), "the manager");
                    } },
                { { .binding = "BSFaceGenManager::ApplyCharGenMorphToHead",
                      .function = address(REL::RelocationID(840925, 2209302)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 1, "BSFaceGenNiNode")).empty() && (why = isClass(c, 2, "TESNPC")).empty() && (why = isPointer(c, 3)).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenManager::ApplyCharGenMorphToHeadPart",
                      .function = address(REL::RelocationID(561286, 2209304)),
                      .site = callAt({ 840925, 2209302, 0x6671D0 }, { 0x82, 0x82, 0x82 }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 1, "BSFaceGenNiNode")).empty() && (why = isClass(c, 2, "BGSHeadPart")).empty() && (why = isPointer(c, 3)).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenManager::OverrideHeadPartTextures",
                      .function = address(REL::RelocationID(1158923, 2209306)),
                      .prologues = { "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310", "4C8BDC49895310" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 1, "BGSTextureSet")).empty() && (why = isClass(c, 2, "BSLightingShaderProperty")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenAnimationData::Update",
                      .function = address(REL::RelocationID(3139, 2209139)),
                      .prologues = { "488BC448896818", "488BC45657", "488BC45657", "488BC448896818" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "BSFaceGenAnimationData")).empty() && (why = isNumber(c, 0)).empty() &&
                                          (why = isBool(c.args[2], "argument 2")).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenAnimationData::SetDead",
                      .function = address(REL::RelocationID(110770, 2209135)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "BSFaceGenAnimationData")).empty() && (why = isBool(c.args[1], "argument 1")).empty() &&
                                          (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BSFaceGenNiNode::UpdateMorphing",
                      .function = address(REL::RelocationID(317245, 2209487)),
                      .prologues = { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "BSFaceGenNiNode")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSDynamicTriShape::UpdateDynamicPositions",
                      .function = address(REL::RelocationID(446600, 2270753)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "DynamicTriShape")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSDynamicTriShape::UpdateDynamicPositionsEyeData",
                      .function = address(REL::RelocationID(1576815, 2270754)),
                      .prologues = { "488BC444884820", "488BC444884820", "488BC444884820", "488BC444884820" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "DynamicTriShape")).empty() && (why = c.args[1] || c.args[2] ? "" : "it has neither positions nor eye data").empty());
                        return why;
                    } },
                { { .binding = "BSDynamicTriShape::SetDynamicDataSize",
                      .function = address(REL::RelocationID(101430, 2270752)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "DynamicTriShape")).empty() && (why = isUnder(c, 1, 0x4000000)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::WindowSizeChanged",
                      .function = address(REL::RelocationID(212827, 2276824)),
                      .prologues = { "8954241056", "4053574154", "4053574154", "4053574154" } },
                    [](const Call& c) -> std::string {
                        return isUnder(c, 1, 32);
                    } },
                { { .binding = "BSGraphics::Renderer::ResetWindow",
                      .function = address(REL::RelocationID(796949, 2276825)),
                      .prologues = { "48895C2418", "4C8BDC49895B20", "4C8BDC49895B20", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isUnder(c, 1, 32);
                    } },
                { { .binding = "BSGraphics::Renderer::GetTextureDimensionsAndMips",
                      .function = address(REL::RelocationID(1246550, 2276928)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 1)).empty() &&
                                          (why = *arg<std::uint32_t>(c, 2) <= 16384 && *arg<std::uint32_t>(c, 3) <= 16384 ? "" : "its answer is no texture's size").empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::CopyTexture",
                      .function = address(REL::RelocationID(1007733, 2276922)),
                      .prologues = { "40534883EC70", "40534883EC70", "40534883EC70", "488BC4534883EC70" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 1)).empty() && (why = isPointer(c, 2)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::CreateTextureArrayLike",
                      .function = address(REL::RelocationID(1056734, 2276934)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 1)).empty() && (why = isUnder(c, 2, 4096)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::CreatePixelShaderFromStream",
                      .function = address(REL::RelocationID(957517, 2276951)),
                      .prologues = { "4883EC48807A1000", "40564883EC40", "40564883EC40", "4883EC48807A1000" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSGraphics::Renderer::CreateVertexShaderFromStream",
                      .function = address(REL::RelocationID(348901, 2276943)),
                      .prologues = { "4883EC48807A1000", "40574883EC40", "40574883EC40", "4883EC48807A1000" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSGraphics::Renderer::CreateComputeShaderFromStream",
                      .function = address(REL::RelocationID(664229, 2276955)),
                      .prologues = { "4883EC48807A1000", "40574883EC40", "40574883EC40", "4883EC48807A1000" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSGraphics::Renderer::DrawHiddenAreaMesh",
                      .function = (re::runtimeIndex() == 3 ? address(REL::VariantID(0, 0, 0x1D97650)) : 0),
                      .prologues = { "", "", "", "40554883EC40" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "BSGraphics::State::UpdateTemporalData",
                      .function = address(REL::VariantID(376068, 2277095, 0x1DAA1B0)),
                      .prologues = { "40574883EC20", "40574883EC40", "40574883EC40", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isState(c)).empty() && (why = jitter()).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::State::CacheCameraData",
                      .function = address(REL::VariantID(969049, 2277088, 0x1DA8C40)),
                      .prologues = { "48896C2410", "40574883EC40", "40574883EC40", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isState(c)).empty() && (why = isScene(c, 1)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::State::UpdateAllPreviousFrameCameraData",
                      .function = address(REL::RelocationID(875771, 2277089)),
                      .prologues = { "4883EC2848894C2430", "8B8150010000", "8B8150010000", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isState(c);
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::SetCurrentCubeMapRenderTarget",
                      .function = address(REL::VariantID(1049522, 2277190, 0x1DB9EA0)),
                      .site = callAt({ 593615, 2318829, 0x2898FB0 }, { 0xDA, 0x1D8, 0xF8 }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = inRange(c, 1, -1, 16)).empty() && (why = isUnder(c, 3, 6)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::SetCurrentViewportForceToRenderTargetDimensions",
                      .function = address(REL::VariantID(1208720, 2277193, 0x1DB9FE0)),
                      .site = callAt({ 1114882, 2208812, 0x634300 }, { 0x113, 0x113, 0x12C }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::SetUseDynamicResolutionViewportAsDefaultViewport",
                      .function = address(REL::VariantID(676851, 2277194, 0x1DBA030)),
                      .prologues = { "8891A70F0000", "8891E40F0000", "8891E40F0000", "889183160000" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.args[1], "argument 1");
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::CreateCubeMapRenderTarget",
                      .function = address(REL::VariantID(1397856, 2277178, 0x1DB98F0)),
                      .prologues = { "405556574156", "405741564157", "405741564157", "405556574156" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = inRange(c, 1, 0, 16)).empty() && (why = isPointer(c, 2)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::CreateDepthStencilTarget",
                      .function = address(REL::VariantID(1159619, 2277177, 0x1DB96E0)),
                      .prologues = { "4056574156", "405741564157", "405741564157", "4056574156" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = inRange(c, 1, 0, 64)).empty() && (why = isPointer(c, 2)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::SaveD3D11TextureToFile",
                      .function = address(REL::RelocationID(146224, 2277032)),
                      .prologues = { "488BC4554156", "488BC4554156", "488BC4554156", "488BC4554156" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPointer(c, 1)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::CreateStreamingDDSTexture",
                      .function = address(REL::RelocationID(823682, 2277293)),
                      .prologues = { "48895C2418", "4889542410", "4889542410", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::RegisterD3DTexture",
                      .function = address(REL::RelocationID(788672, 2277287)),
                      .prologues = { "48895C2410", "40534881ECA0000000", "40534881ECA0000000", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSGraphics::UnregisterD3DTexture",
                      .function = address(REL::VariantID(602032, 2277288, 0x1DC0D30)),
                      .prologues = { "48895C2410", "40534881ECA0000000", "40534881ECA0000000", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSLight::AddFadeNodeLocked",
                      .function = address(REL::RelocationID(1210164, 2318420)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "Light")).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSLight::RemoveFadeNode",
                      .function = address(REL::RelocationID(1289423, 2318422)),
                      .prologues = { "405356574883EC20", "405741574883EC28", "405741574883EC28", "405356574883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "Light")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSLight::RemoveAllObjects",
                      .function = address(REL::RelocationID(1368652, 2318423)),
                      .prologues = { "40534883EC20", "405741574883EC28", "405741574883EC28", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return endsIn(c, 0, "Light");
                    } },
                { { .binding = "BSLight::ComputeProjection",
                      .function = address(REL::VariantID(1204055, 2318435, 0x286F350)),
                      .prologues = { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "Light")).empty() && (why = isPointer(c, 1)).empty() && (why = c.args[2] ? isScene(c, 2) : "").empty() &&
                                          (why = isPointer(c, 3)).empty() && (why = isBool(c.args[4], "argument 4")).empty());
                        return why;
                    } },
                { { .binding = "BSPreCulledObjects::AddToShadowCullingGroup",
                      .function = address(REL::VariantID(1142692, 2317328, 0x27E0F60)),
                      .prologues = { "4053554156", "405355574156", "405355574156", "4055574156" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSPreCulledObjects::AddToRainCullingGroup",
                      .function = address(REL::VariantID(410310, 2317329, 0x27E12C0)),
                      .prologues = { "4053554156", "405355574156", "405355574156", "4055574156" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSPreCulledObjects::AddToCullingGroup",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(997287, 2317327, 0))),
                      .prologues = { "4053554154", "4889542410", "4889542410", "" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSPreCulledObjects::UpdateIDto3DMap",
                      .function = address(REL::RelocationID(1162647, 2317305)),
                      .prologues = { "894C240853", "488BC4564157", "488BC4564157", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? isScene(c, 1) : "";
                    } },
                { { .binding = "BSPreCulledObjects::AddVisibilityCallBackForID",
                      .function = address(REL::RelocationID(350676, 2317306)),
                      .prologues = { "48895C2410", "894C240856", "894C240856", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSPreCulledObjects::AddVisibilityCallBackForObj",
                      .function = address(REL::RelocationID(388959, 2317309)),
                      .prologues = { "48895C2410", "48894C2408", "48894C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isScene(c, 0)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSPreCulledObjects::RemoveVisibilityCallBackForID",
                      .function = address(REL::RelocationID(136788, 2317308)),
                      .prologues = { "48895C2408", "894C240855", "894C240855", "48895C2408" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "BSPreCulledObjects::RemoveVisibilityCallBackForObj",
                      .function = address(REL::RelocationID(1080001, 2317310)),
                      .prologues = { "48895C2408", "41564883EC30", "41564883EC30", "40564883EC20" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "BSPreCulledObjects::ChangeVisibilityCallBackID",
                      .function = address(REL::RelocationID(1041766, 2317307)),
                      .prologues = { "8954241053", "89542410894C2408", "89542410894C2408", "4053554883EC38" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "BSShaderAccumulator::RenderGroup",
                      .function = (re::runtimeIndex() == 3 ? address(REL::VariantOffset(0, 0, 0x281E400)) : 0),
                      .prologues = { "", "", "", "48896C2418" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = (c.args[1] & 0xFF) < 64 ? "" : "its group isn't small").empty() &&
                                          (why = isPointer(c, 2)).empty() && (why = isBool(c.args[3], "argument 3")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RenderGeometryGroup",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(1379976, 2317897, 0))),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = isUnder(c, 1, 64)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RenderBatchesInOrder",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(1127844, 2317895, 0))),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = isUnder(c, 1, 13)).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RenderAllBatches",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(703478, 2317893, 0))),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "" } },
                    [](const Call& c) -> std::string {
                        return endsIn(c, 0, "ShaderAccumulator");
                    } },
                { { .binding = "BSShaderManager::RecursiveSetForcedDarkness",
                      .function = address(REL::RelocationID(850967, 2316565)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isScene(c, 0)).empty() && (why = isNumber(c, 0)).empty());
                        return why;
                    } },
                { { .binding = "BSShaderManager::SetCurrentAccumulator",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(412086, 2316564, 0))),
                      .site = callAt({ 1358523, 2317874, 0 }, { 0x10, 0x10, 0 }) },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? endsIn(c, 0, "ShaderAccumulator") : "";
                    } },
                { { .binding = "BSLightingShaderMaterialBase::LoadTextureSet",
                      .function = address(REL::RelocationID(1330664, 2317661)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isPointer(c, 0)).empty() && (why = c.args[2] ? endsIn(c, 2, "TextureSet") : "").empty() && (why = isBool(c.args[3], "argument 3")).empty());
                        return why;
                    } },
                { { .binding = "BSMaterialManager::RegisterMaterial",
                      .function = address(REL::RelocationID(571316, 2318458)),
                      .prologues = { "405356574154", "4889542410", "4889542410", "405356574154" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = is(c, 0, RE::BSMaterialManager::GetSingleton(), "the table")).empty() && (why = isPointer(c, 1)).empty() &&
                                          (why = isBool(c.args[2], "argument 2")).empty() && (why = isBool(c.args[3], "argument 3")).empty() &&
                                          (why = c.result ? "" : "it gives none").empty());
                        return why;
                    } },
                { { .binding = "BSMaterialManager::UnregisterMaterial",
                      .function = address(REL::RelocationID(1393394, 2318459)),
                      .prologues = { "4056574883EC28", "4056574883EC28", "4056574883EC28", "4056574883EC28" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = is(c, 0, RE::BSMaterialManager::GetSingleton(), "the table")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSLightingShaderProperty::SetRefractionRecurse",
                      .function = address(REL::RelocationID(1353272, 2316429)),
                      .site = callAt({ 499248, 2205372, 0x50AD10 }, { 0x105, 0xF7, 0x105 }),
                      .shape = re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isScene(c, 0)).empty() && (why = isBool(c.args[1], "argument 1")).empty() && (why = isNumber(c, 0)).empty());
                        return why;
                    } },
                { { .binding = "BSLightingShaderProperty::SetLandscapeTextureSet",
                      .function = address(REL::RelocationID(969591, 2316424)),
                      .site = callAt({ 624032, 2200097, 0x38E830 }, { 0xF2C, 0x10F0, 0xF2C }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "BSLightingShaderProperty")).empty() && (why = isUnder(c, 1, 8)).empty() &&
                                          (why = endsIn(c, 2, "TextureSet")).empty() && (why = isPointer(c, 3)).empty());
                        return why;
                    } },
                { { .binding = "DrawWorld::SetSunShadowFocusTarget",
                      .function = address(REL::RelocationID(1434230, 2318368)),
                      .site = callAt({ 123008, 2228975, 0xD89740 }, { 0xA0, 0xA4, 0xA0 }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isScene(c, 0)).empty() && (why = isBool(c.args[1], "argument 1")).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "DrawWorld::SetUpdateWaterFunc",
                      .function = address(REL::VariantID(570869, 2318355, 0x284F030)),
                      .site = callAt({ 378257, 2228974, 0xD88F90 }, { 0x4FE, 0x4EA, 0x642 }) },
                    [](const Call& c) -> std::string {
                        return is(c, 0, drawFunction(DrawFunction::UpdateWater), "the game's own");
                    } },
                { { .binding = "DrawWorld::SetInterface3DRenderFunc",
                      .function = address(REL::VariantID(304631, 2318358, 0x284F060)),
                      .site = callAt({ 378257, 2228974, 0xD88F90 }, { 0x522, 0x50E, 0x666 }) },
                    [](const Call& c) -> std::string {
                        return is(c, 0, drawFunction(DrawFunction::Interface3D), "the game's own");
                    } },
                { { .binding = "DrawWorld::SetCompanionLocalMapRenderFunc",
                      .function = address(REL::VariantID(1182240, 2318360, 0x284F080)),
                      .site = callAt({ 378257, 2228974, 0xD88F90 }, { 0x53A, 0x526, 0x67E }) },
                    [](const Call& c) -> std::string {
                        return is(c, 0, drawFunction(DrawFunction::CompanionLocalMap), "the game's own");
                    } },
                { { .binding = "DrawWorld::Begin",
                      .function = address(REL::VariantID(502840, 2318286, 0x2841530)),
                      .prologues = { "488BC4534881ECB0000000", "488BC4534881ECB0000000", "488BC4534881ECB0000000", "4881EC98000000" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::RenderPreUI",
                      .function = address(REL::VariantID(984743, 2318321, 0x284E9E0)),
                      .prologues = { "4C8BDC564883EC70", "488BC44155", "488BC44155", "488BC4564883EC70" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::LightUpdate",
                      .function = address(REL::VariantID(102390, 2318287, 0x2841A30)),
                      .site = callAt({ 984743, 2318321, 0x284E9E0 }, { 0x165, 0x2C9, 0x215 }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::MainAccumulate",
                      .function = address(REL::VariantID(718911, 2318292, 0x28430A0)),
                      .prologues = { "4053564155", "4053574155", "4053574155", "4053574883EC58" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::MainRenderSetup",
                      .function = address(REL::VariantID(339369, 2318298, 0x2844180)),
                      .prologues = { "4883EC3833D2", "4883EC3833D2", "4883EC3833D2", "48895C2408" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::DeferredPrePass",
                      .function = address(REL::VariantID(56596, 2318301, 0x2844B60)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::DeferredDecals",
                      .function = address(REL::VariantID(631771, 2318311, 0x28467F0)),
                      .prologues = { "48895C2418", "488BC448895810", "488BC448895810", "4C8BDC4881EC98000000" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::ImagespaceSAO",
                      .function = address(REL::VariantID(39691, 2318306, 0x28456E0)),
                      .prologues = { "", "", "", "4881EC08030000" },
                      .site = callAt({ 984743, 2318321, 0 }, { 0x18E, 0x36B, 0 }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::DeferredLightsImpl",
                      .function = address(REL::VariantID(1108521, 2318312, 0x2846D60)),
                      .prologues = { "488BC455488DA888F9FFFF", "488BC45553", "488BC45553", "4055535657" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::DeferredComposite",
                      .function = address(REL::VariantID(728427, 2318313, 0x284BD00)),
                      .prologues = { "488BC448895810", "488BC45357", "488BC45357", "4055535657" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::Forward",
                      .function = address(REL::VariantID(656535, 2318315, 0x284D680)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::ForwardAlphaImpl",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(338205, 2318314, 0))),
                      .site = callAt({ 656535, 0, 0 }, { 0x2E8, 0, 0 }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::Refraction",
                      .function = address(REL::VariantID(1572250, 2318316, 0x284E060)),
                      .site = callAt({ 984743, 0, 0x284E9E0 }, { 0x1CE, 0, 0x2A7 }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "DrawWorld::RenderUI",
                      .function = address(REL::VariantID(1130087, 2318322, 0x284ED20)),
                      .site = callAt({ 572620, 2228977, 0xD89DA0 }, { 0x103, 0xEA, 0x132 }) },
                    [](const Call&) -> std::string {
                        return "";
                    } },
                { { .binding = "ImageSpaceShaderParam::ResizeConstantGroup",
                      .function = address(REL::RelocationID(707810, 2317251)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = inRange(c, 1, 0, 1024)).empty() && (why = inRange(c, 2, 0, 1024)).empty());
                        return why;
                    } },
                { { .binding = "ImageSpaceShaderParam::SetPixelConstant",
                      .function = address(REL::RelocationID(959652, 2317840)),
                      .prologues = { "F30F10442428", "4C8B41408D049500000000", "4C8B41408D049500000000", "F30F10442428" },
                      .shape = re::WatchShape::ThisIntTwoFloats },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isPointer(c, 0)).empty() && (why = isUnder(c, 1, 1024)).empty() && (why = isNumber(c, 0)).empty() && (why = isNumber(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "ImageSpaceShaderParam::SetVertexConstant",
                      .function = address(REL::RelocationID(614318, 2317838)),
                      .prologues = { "F30F10442428", "4C8B41308D049500000000", "4C8B41308D049500000000", "F30F10442428" },
                      .shape = re::WatchShape::ThisIntTwoFloats },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isPointer(c, 0)).empty() && (why = isUnder(c, 1, 1024)).empty() && (why = isNumber(c, 0)).empty() && (why = isNumber(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "ImageSpaceManager::RenderEffectRange",
                      .function = address(REL::RelocationID(459505, 2316593)),
                      .prologues = { "4053554154", "48895C2418", "48895C2418", "4053554154" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = is(c, 0, RE::ImageSpaceManager::GetSingleton(), "the manager")).empty() && (why = isUnder(c, 1, 232)).empty() &&
                                          (why = isUnder(c, 2, 232)).empty() && (why = inRange(c, 3, -1, 256)).empty() && (why = inRange(c, 4, -1, 256)).empty());
                        return why;
                    } },
                { { .binding = "PlayerCharacter::SwitchBehaviorGraph",
                      .function = address(REL::RelocationID(1209774, 2233239)),
                      .prologues = { "488BC4554157", "488BC45557", "488BC45557", "488BC4554157" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "PlayerCharacter");
                    } },
                { { .binding = "PowerArmor::DoActorToFurnitureSwap",
                      .function = address(REL::RelocationID(1050084, 2219466)),
                      .prologues = { "4055535657", "488BC45553", "488BC45553", "4055535657" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isReference(c, 0)).empty() && (why = isReference(c, 1)).empty() && (why = isUnder(c, 2, 8)).empty());
                        return why;
                    } },
                { { .binding = "Precipitation::CreatePrecip",
                      .function = address(REL::RelocationID(338325, 2208822)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isClass(c, 1, "BGSShaderParticleGeometryData")).empty() && (why = isPointer(c, 2)).empty() &&
                                          (why = isPointer(c, 3)).empty());
                        return why;
                    } },
                { { .binding = "Precipitation::RenderOcclusionMapImpl",
                      .function = address(REL::VariantID(856638, 2208823, 0x6350C0)),
                      .prologues = { "488BC4554156", "488BC4554157", "488BC4554157", "488BC4554156" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "Precipitation::UpdateRainOcclusionData",
                      .function = address(REL::VariantID(1171599, 2208825, 0x635AF0)),
                      .prologues = { "40534883EC50", "40534883EC60", "40534883EC60", "40534883EC50" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isClass(c, 1, "BGSShaderParticleGeometryData")).empty() &&
                                          (why = std::isfinite(RE::Precipitation::GetOcclusionDirection().z) ? "" : "the direction isn't a number's").empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::AddSceneLight",
                      .function = address(REL::RelocationID(867668, 2317458)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = endsIn(c, 1, "Light")).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::AddQueuedLight",
                      .function = address(REL::RelocationID(1385930, 2317459)),
                      .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = endsIn(c, 1, "Light")).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::UpdateQueuedLight",
                      .function = address(REL::RelocationID(222957, 2317472)),
                      .prologues = { "4889742420", "4889542410", "4889542410", "4889742420" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = endsIn(c, 1, "Light")).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::RemoveQueuedLight",
                      .function = address(REL::RelocationID(160251, 2317465)),
                      .prologues = { "48895C2408", "41564883EC40", "41564883EC40", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::RemoveAllLights",
                      .function = address(REL::RelocationID(1127685, 2317470)),
                      .prologues = { "48895C2408", "40574883EC20", "40574883EC20", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "ShadowSceneNode");
                    } },
                { { .binding = "ShadowSceneNode::SetCloudSunLight",
                      .function = address(REL::RelocationID(1574480, 2317478)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = isClass(c, 1, "NiDirectionalLight")).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::RemoveObject",
                      .function = address(REL::RelocationID(1286835, 2317471)),
                      .site = callAt({ 1501184, 2193498, 0x177A50 }, { 0x7D, 0x7D, 0x7D }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = isPointer(c, 1)).empty() && (why = isBool(c.args[2], "argument 2")).empty() &&
                                          (why = isBool(c.args[3], "argument 3")).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::AddDecal",
                      .function = address(REL::RelocationID(228988, 2317460)),
                      .site = callAt({ 704348, 2193650, 0x18D200 }, { 0x53, 0x6B8, 0x53 }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::RemoveDecal",
                      .function = address(REL::RelocationID(42224, 2317461)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::ProcessAllQueuedLights",
                      .function = address(REL::VariantID(1421093, 2317469, 0x27EAE30)),
                      .prologues = { "4053555657", "48894C2408", "48894C2408", "4053555657" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "ShadowSceneNode::GetLight",
                      .function = address(REL::RelocationID(935231, 2317480)),
                      .prologues = { "4533C04C8BD1", "4C8BD18B8968010000", "4C8BD18B8968010000", "4533C04C8BD1" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = givesLight(c)).empty());
                        return why;
                    } },
                { { .binding = "ShadowSceneNode::GetQueuedLight",
                      .function = address(REL::RelocationID(137234, 2317481)),
                      .prologues = { "4533C04C8BCA", "448B81B0010000", "448B81B0010000", "4533C04C8BCA" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "ShadowSceneNode")).empty() && (why = givesLight(c)).empty());
                        return why;
                    } },
                { { .binding = "Sky::SetWetnessEnvMap",
                      .function = address(REL::VariantID(1529608, 2208837, 0x6399C0)),
                      .prologues = { "488B89A0000000", "488B89A0000000", "488B89A0000000", "488B89A0000000" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isSky(c)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "Sky::UpdateFog",
                      .function = address(REL::RelocationID(153929, 2208850)),
                      .prologues = { "40534883EC70", "40534883EC70", "40534883EC70", "40534883EC70" } },
                    [](const Call& c) -> std::string {
                        return isSky(c);
                    } },
                { { .binding = "Sky::LoadGame", .function = address(REL::RelocationID(531797, 2208883)), .prologues = { "4C8BDC5355", "4C8BDC5355", "4C8BDC5355", "4C8BDC5355" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isSky(c)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "Sky::GetGodraysSettings",
                      .function = (re::runtimeIndex() == 3 ? 0 : address(REL::VariantID(1156439, 2208841, 0))),
                      .prologues = { "488BC45356", "488BC448895820", "488BC448895820", "" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isSky(c)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "Sky::FindWeatherOfType",
                      .function = address(REL::RelocationID(713933, 2208872)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isSky(c);
                    } },
                { { .binding = "BipedAnim::GetTorchObject",
                      .function = address(REL::RelocationID(367686, 2194363)),
                      .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = static_cast<std::uint32_t>(c.args[1]) <= 1 ? "" : "its equip index isn't small").empty() &&
                                          (why = isPointer(c, 2)).empty());
                        return why;
                    } },
                { { .binding = "BipedAnim::GetBipedObjectEquipIndex",
                      .function = address(REL::RelocationID(51303, 2194380)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = *arg<std::uint32_t>(c, 0) <= 1 ? "" : "it gives another index than 0 or 1").empty() && (why = isReference(c, 1)).empty() &&
                                          (why = isUnder(c, 3, 44)).empty());
                        return why;
                    } },
                { { .binding = "BipedAnim::GetBodyObject",
                      .function = address(REL::VariantID(606377, 2194365, 0x1C9760)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 0);
                    } },
                { { .binding = "TESObjectREFR::MustBeVisibleDistant",
                      .function = address(REL::RelocationID(375876, 2200804)),
                      .prologues = { "488B81E0000000", "488B81E0000000", "488B81E0000000", "488B81E0000000" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isReference(c, 0)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "TESWaterForm::SetWaterMaterial",
                      .function = address(REL::RelocationID(1044460, 2202769)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "TESWaterForm")).empty() && c.args[1] && (why = isClass(c, 1, "BSWaterShaderMaterial")).empty());
                        if (why.empty() &&
                            reinterpret_cast<const RE::TESWaterForm*>(c.args[0])->waterShaderMaterial != reinterpret_cast<const RE::BSWaterShaderMaterial*>(c.args[1])) {
                            return "the material isn't the form's after it";
                        }
                        return why;
                    } },
                { { .binding = "TESWaterForm::UpdateWaterMaterial",
                      .function = address(REL::VariantID(674876, 2202768, 0x473BF0)),
                      .prologues = { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "TESWaterForm")).empty() && (why = isClass(c, 1, "BSWaterShaderMaterial")).empty());
                        return why;
                    } },
                { { .binding = "TESWaterForm::GetProceduralWater",
                      .function = address(REL::RelocationID(1392813, 2202766)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isClass(c, 0, "TESWaterForm")).empty() &&
                                          (why = className(reinterpret_cast<const void*>(c.result)) == "TESObjectACTI" ? "" : "it gives no activator").empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::AddLODWater",
                      .function = address(REL::RelocationID(759998, 2213947)),
                      .site = callAt({ 1118335, 2213538, 0x7A7AA0 }, { 0x191, 0x18D, 0x191 }) },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isScene(c, 1)).empty() && (why = isClass(c, 2, "TESWorldSpace")).empty() &&
                                          (why = c.args[3] ? isScene(c, 3) : "").empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::RemoveLODWater",
                      .function = address(REL::RelocationID(1357255, 2213948)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::RemoveWaterRecurse",
                      .function = address(REL::RelocationID(406469, 2213936)),
                      .prologues = { "4883EC28488BCA", "4883EC28488BCA", "4883EC28488BCA", "4883EC28488BCA" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::MoveWater",
                      .function = address(REL::RelocationID(1111333, 2213935)),
                      .prologues = { "488BC24885D2", "488BC24885D2", "488BC24885D2", "488BC24885D2" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::IsWaterObjectVisible",
                      .function = address(REL::RelocationID(151438, 2213943)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isScene(c, 1)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::SetUnderwaterVariables",
                      .function = address(REL::RelocationID(359081, 2213951)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                      .shape = re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isBool(c.args[1], "argument 1")).empty() && (why = isNumber(c, 0)).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::EnableWaterSystem",
                      .function = address(REL::RelocationID(120736, 2213949)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::DisableWaterSystem",
                      .function = address(REL::RelocationID(465988, 2213950)),
                      .prologues = { "405341574883EC28", "48895C2410", "48895C2410", "405341574883EC28" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isBool(c.args[1], "argument 1")).empty() && (why = isBool(c.args[2], "argument 2")).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::UpdateWaterSystem",
                      .function = address(REL::VariantID(1496807, 2213929, 0x7CB790)),
                      .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isWater(c)).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "TESWaterSystem::UpdateWaterDisplacementGeometry",
                      .function = address(REL::VariantID(281128, 2213930, 0x7CC480)),
                      .prologues = { "488BC448896810", "488BC448896810", "488BC448896810", "488BC448896810" } },
                    [](const Call& c) -> std::string {
                        return isWater(c);
                    } },
                { { .binding = "BSPackedCombinedGeomDataExtra::ShouldUseMergeInstancedTriShape",
                      .function = address(REL::RelocationID(982241, 2318213)),
                      .prologues = { "83B99800000040", "83B99800000040", "83B99800000040", "83B99800000040" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPacked(c)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "NiObjectGarbage::Add",
                      .function = address(REL::RelocationID(1093452, 2270153)),
                      .prologues = { "405741574883EC28", "405741574883EC28", "405741574883EC28", "405741574883EC28" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "hknpMaskedShape::Construct",
                      .function = address(REL::RelocationID(236588, 2280866)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "hknpMaskedShape")).empty() && (why = isPointer(c, 1)).empty());
                        return why;
                    } },
            };
        }

        std::vector<Watched> hotBindings()
        {
            return {
                { { .binding = "BGSTerrainNode::CheckNodeVisible",
                      .function = address(REL::RelocationID(322648, 2213677)),
                      .prologues = { "405341564883EC48", "48895C2408", "48895C2408", "405341564883EC48" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isTerrainNode(arg<RE::BGSTerrainNode>(c, 0))).empty() && (why = c.args[1] ? isClass(c, 1, "TESObjectCELL") : "").empty() &&
                                          (why = isBool(c.args[2], "argument 2")).empty() && (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::DrawTriShapeIndexed",
                      .function = address(REL::VariantID(1533773, 2276847, 0x1D8E9D0)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSGraphics::Renderer::DrawTriShapeLargeIndices",
                      .function = address(REL::VariantID(815221, 2276848, 0x1D8EB40)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isPointer(c, 1);
                    } },
                { { .binding = "BSGraphics::Renderer::DrawInstancedTriShape",
                      .function = address(REL::VariantID(1240292, 2276849, 0x1D8ECA0)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>(
                            (why = isPointer(c, 1)).empty() && (why = c.args[4] ? "" : "it draws no instance").empty() && c.args[6] && (why = isPointer(c, 6)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::Renderer::GetShaderConstantGroup",
                      .function = address(REL::VariantID(266527, 2317224, 0x27DA170)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 1)).empty() && (why = isUnder(c, 2, 3)).empty() && (why = c.result ? "" : "it gives none").empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::RenderTargetManager::SetTextureRenderTargetAddressMode",
                      .function = address(REL::VariantID(1513035, 2277199, 0x1DBA390)),
                      .prologues = { "48895C2408", "4963C0458BD9", "4963C0458BD9", "4963C0458BD9" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isUnder(c, 1, 16)).empty() && (why = inRange(c, 2, -1, 256)).empty() && (why = isUnder(c, 3, 4)).empty());
                        return why;
                    } },
                { { .binding = "BSGraphics::SetDirtyStates",
                      .function = address(REL::VariantID(1557284, 2277017, 0x1D9B5D0)),
                      .prologues = { "88542410884C2408", "48895C2410", "48895C2410", "88542410884C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isBool(c.args[0], "its argument")).empty() && (why = isBool(c.args[1], "argument 1")).empty());
                        return why;
                    } },
                { { .binding = "BSCullingGroup::Add",
                      .function = address(REL::RelocationID(1175493, 2275917)),
                      .prologues = { "48895C2420", "48895C2420", "48895C2420", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isScene(c, 1)).empty() &&
                                          (why = std::isfinite(arg<RE::NiBound>(c, 2)->fRadius) ? "" : "its bound isn't a number's").empty());
                        return why;
                    } },
                { { .binding = "BSShader::SetBoneMatrices",
                      .function = address(REL::VariantID(595476, 2318868, 0x2813810)),
                      .prologues = { "4C8BDC5355", "4C8BDC5557", "4C8BDC5557", "4C8BDC5355" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RegisterObject_Standard",
                      .function = address(REL::VariantID(289935, 2317856, 0x281C0D0)),
                      .prologues = { "4889542410", "4889542410", "4889542410", "4889542410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = isScene(c, 1)).empty() && (why = endsIn(c, 2, "ShaderProperty")).empty() &&
                                          (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RegisterObject_ShadowMapOrMask",
                      .function = address(REL::VariantID(1071289, 2317861, 0x281C730)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = isScene(c, 1)).empty() && (why = endsIn(c, 2, "ShaderProperty")).empty() &&
                                          (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSShaderAccumulator::RegisterObject_OcclusionMap",
                      .function = address(REL::VariantID(1123174, 2317865, 0x281CB50)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = endsIn(c, 0, "ShaderAccumulator")).empty() && (why = isScene(c, 1)).empty() && (why = endsIn(c, 2, "ShaderProperty")).empty() &&
                                          (why = isBool(c.result, "its answer")).empty());
                        return why;
                    } },
                { { .binding = "BSCullingProcess::Process",
                      .function = address(REL::VariantID(409428, 2275931, 0x1D4DA00)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        std::string why;
                        static_cast<void>((why = isPointer(c, 0)).empty() && (why = isScene(c, 1)).empty());
                        return why;
                    } },
            };
        }

        /**
         * Writes a table's watches, once a session, and has each judge its first calls while they run.
         */
        void watchAll(Table& a_table, const std::function<std::vector<Watched>()>& a_bindings, const bool a_atLoad)
        {
            if (!a_table.bindings.empty()) {
                return;
            }
            a_table.bindings = a_bindings();
            for (const auto& binding : a_table.bindings) {
                auto& own = *a_table.judged.emplace_back(std::make_unique<Judged>());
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
                    } else if (wrong.ends_with(GONE)) {
                        ++own.gone;
                        own.lastGone = wrong;
                    } else if (own.wrong.empty()) {
                        own.wrong = wrong;
                    }
                });
            }
        }

        Table& loadTable()
        {
            static Table table;
            return table;
        }

        Table& hotTable()
        {
            static Table table;
            return table;
        }

        /**
         * Notes each binding's calls and answers: fail with every call that wasn't as declared, else how many were seen.
         */
        Step answer(Context& ctx, const Table& a_table)
        {
            std::uint32_t seen = 0;
            std::string wrong;
            for (std::size_t i = 0; i < a_table.bindings.size(); ++i) {
                const auto& installed = re::installWatch(a_table.bindings[i].spec);
                const std::string name(a_table.bindings[i].spec.binding);
                if (!installed.written()) {
                    ctx.note(name, "no hook: " + installed.failure());
                    continue;
                }
                auto& judged = *a_table.judged[i];
                const std::scoped_lock lock(judged.lock);
                ctx.note(name, std::format("{} calls", installed.calls()) + (judged.gone ? std::format(", in {} {}", judged.gone, judged.lastGone) : ""));
                // another thread may let go of an object before the check: a few of those are no wrong argument
                if (judged.wrong.empty() && judged.gone * 20 > judged.held) {
                    judged.wrong = judged.lastGone;
                }
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} bindings seen, each called as declared", seen, a_table.bindings.size())) : Step::skip("the engine called none of them");
        }

        Step watch(Context& ctx)
        {
            watchAll(loadTable(), loadBindings, false);
            return ctx.step() < 30 ? Step::next() : answer(ctx, loadTable());
        }

        Step watchHot(Context& ctx)
        {
            watchAll(hotTable(), hotBindings, false);
            return ctx.step() < 60 ? Step::next() : answer(ctx, hotTable());
        }
    }

    REBENCH_PROBE("R22", "render-watch", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's rendering bindings since the game started, each judged by its arguments while it ran: run it after "
                           "scenes that make them (a save outdoors, a cell change, a shot, rain, the Pip-Boy, an NPC's face)",
            .atLoad =
                [] {
                    watchAll(loadTable(), loadBindings, true);
                },
        },
        watch);

    REBENCH_PROBE("R22", "render-watch-hot", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "as render-watch, for the bindings the draw calls thousands of times a frame: their hooks go in when the probe runs and slow the frame from then on",
        },
        watchHot);
}
