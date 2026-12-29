// Round 35 (R35a), VR only: the draw functions that take one of the two render states, and the precomputed visibility's queries, seen
// where the engine calls them. Each argument is read through FO4-CommonLib's own type, so a member at another place fails.

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderAccumulator.h"
#include "RE/Bethesda/BSShaderUtil.h"
#include "REL/Guarded.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r35a_render
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;
        using RenderState = RE::BSShaderUtil::SceneRenderState;
        using Query = RE::BSPrecomputedVisibility::DynamicObjectQuery;
        using QueryParams = RE::BSPrecomputedVisibility::MultiCellVisibilityData::QueryParams;

        // a call that says nothing about its types, such as one with an empty group: neither held nor wrong
        constexpr std::string_view NOTHING = "-";
        constexpr std::uint32_t JUDGED_CALLS = 500;

        /**
         * One watched function: every call of it, or its start where the engine reaches it through a vtable.
         */
        struct Row
        {
            std::string_view binding;
            std::uintptr_t rva;
            // empty for its calls
            std::string_view prologue;
            // why a call is wrong, nothing when it holds
            std::string (*judge)(const Call&);
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::mutex lock;
            std::string wrong;
        };

        /**
         * A copy of the T an address points at; nothing where it can't be read.
         */
        template <class T>
        std::optional<T> peek(const std::uint64_t a_address)
        {
            return a_address ? REL::guarded_read<T>(static_cast<std::uintptr_t>(a_address)) : std::nullopt;
        }

        /**
         * The value of an object's member, read without the object being there for sure.
         */
        template <class T, class C>
        std::optional<T> member(const std::uint64_t a_object, T C::* a_member)
        {
            const auto offset = reinterpret_cast<std::uintptr_t>(&(reinterpret_cast<const C*>(0x1000)->*a_member)) - 0x1000;
            return a_object ? REL::guarded_read<T>(static_cast<std::uintptr_t>(a_object) + offset) : std::nullopt;
        }

        std::string joined(const std::vector<std::string>& a_reasons)
        {
            for (const auto& reason : a_reasons) {
                if (!reason.empty()) {
                    return reason;
                }
            }
            return {};
        }

        std::string isOf(const void* a_object, const std::string_view a_class, const std::string_view a_what, const bool a_mayBeNull = false)
        {
            return (!a_object && a_mayBeNull) || r31_common::isA(a_object, a_class) ? "" : std::format("{} is a {}, not a {}", a_what, className(a_object), a_class);
        }

        /**
         * A SceneRenderState holds the scene's accumulator and camera where FO4-CommonLib has them, and a render target's index.
         */
        std::string sceneState(const std::uint64_t a_state)
        {
            const auto accumulator = member(a_state, &RenderState::accumulator);
            const auto camera = member(a_state, &RenderState::camera);
            const auto target = member(a_state, &RenderState::renderTarget);
            if (!accumulator || !camera || !target) {
                return "the scene's state can't be read";
            }
            if (!*accumulator && !*camera) {
                return std::string(NOTHING);
            }
            return joined({ isOf(*accumulator, "BSShaderAccumulator", "the state's accumulator", true),
                isOf(*camera, "NiCamera", "the state's camera", true),
                *target >= -1 && *target < 0x200 ? "" : std::format("the state's render target is {}", *target) });
        }

        /**
         * A GroupBatchState holds its accumulator at another place than a SceneRenderState: the two can't both hold by chance.
         */
        std::string batchState(const std::uint64_t a_state)
        {
            const auto accumulator = member(a_state, &RE::GroupBatchState::accumulator);
            const auto camera = member(a_state, &RE::GroupBatchState::camera);
            if (!accumulator || !camera) {
                return "the batch's state can't be read";
            }
            return joined({ isOf(*accumulator, "BSShaderAccumulator", "the batch state's accumulator"), isOf(*camera, "NiCamera", "the batch state's camera") });
        }

        std::string madeState(const Call& a_call)
        {
            const auto accumulator = member(a_call.args[0], &RE::GroupBatchState::accumulator);
            const auto camera = member(a_call.args[0], &RE::GroupBatchState::camera);
            const bool holds =
                accumulator && camera && reinterpret_cast<std::uint64_t>(*accumulator) == a_call.args[2] && reinterpret_cast<std::uint64_t>(*camera) == a_call.args[1];
            return joined({ holds ? "" : "the state doesn't hold the camera and the accumulator it was made from", batchState(a_call.args[0]) });
        }

        /**
         * The batch that comes back keeps a copy of the state, for the accumulator it was asked of.
         */
        std::string sortedBatch(const Call& a_call)
        {
            const auto wrong = batchState(a_call.args[3]);
            const auto batch = peek<RE::GroupBatch*>(a_call.args[1]);
            if (!wrong.empty() || !batch || !*batch) {
                return !wrong.empty() ? wrong : "no batch came back";
            }
            const auto given = member(a_call.args[3], &RE::GroupBatchState::accumulator);
            const auto copied = member(reinterpret_cast<std::uint64_t>(*batch), &RE::GroupBatchState::accumulator);
            return copied && given && *copied == *given && reinterpret_cast<std::uint64_t>(*given) == a_call.args[0] ? "" : "the batch's state isn't a copy of the one given";
        }

        /**
         * The state stays the caller's, with the alpha blending it was queued with; an empty group leaves it alone.
         */
        std::string queued(const Call& a_call)
        {
            const auto wrong = batchState(a_call.args[2]);
            const auto blends = member(a_call.args[2], &RE::GroupBatchState::alphaBlend);
            if (!wrong.empty() || !blends) {
                return wrong.empty() ? "the batch's state is gone after the call" : wrong;
            }
            return *blends == ((a_call.args[3] & 0xFF) != 0) ? "" : std::string(NOTHING);
        }

        /**
         * The shaders the state has after the technique began are the ones of the IDs asked for.
         */
        std::string began(const Call& a_call)
        {
            const auto idOf = [](const auto& a_shader) -> std::optional<std::uint32_t> {
                return a_shader && *a_shader ? peek<std::uint32_t>(reinterpret_cast<std::uint64_t>(*a_shader)) : std::nullopt;
            };
            if ((a_call.result & 0xFF) == 0) {
                return std::string(NOTHING);
            }
            const auto state = a_call.args[5];
            const auto vertex = idOf(member(state, &RenderState::vertexShader));
            const auto hull = idOf(member(state, &RenderState::hullShader));
            const auto domain = idOf(member(state, &RenderState::domainShader));
            const auto pixel = idOf(member(state, &RenderState::pixelShader));
            const auto fits = [](const std::optional<std::uint32_t>& a_id, const std::uint64_t a_asked, const std::string_view a_what) {
                return !a_id || *a_id == static_cast<std::uint32_t>(a_asked) ? ""
                                                                             : std::format("the {} shader is {:#x}, not {:#x}", a_what, *a_id, static_cast<std::uint32_t>(a_asked));
            };
            return joined({ vertex && pixel ? "" : "the technique began without a vertex or a pixel shader",
                fits(vertex, a_call.args[1], "vertex"),
                fits(hull, a_call.args[2], "hull"),
                fits(domain, a_call.args[3], "domain"),
                fits(pixel, a_call.args[4], "pixel") });
        }

        /**
         * The engine's own change of technique (0x2891280, not bound): the state keeps the technique and the shader it began.
         */
        std::string changedTechnique(const Call& a_call)
        {
            const auto shader = member(a_call.args[2], &RenderState::shader);
            const auto technique = member(a_call.args[2], &RenderState::technique);
            if (!shader || !technique) {
                return "the scene's state can't be read";
            }
            if ((a_call.result & 0xFF) == 0) {
                return std::string(NOTHING);
            }
            const bool holds = reinterpret_cast<std::uint64_t>(*shader) == a_call.args[1] && *technique == static_cast<std::uint32_t>(a_call.args[0]);
            return joined({ holds ? "" : "the state doesn't have the shader and the technique that began", isOf(*shader, "BSShader", "the state's shader") });
        }

        std::string visibility(const Call& a_call)
        {
            const auto params = peek<std::array<std::byte, sizeof(QueryParams)>>(a_call.args[1]);
            if (!params) {
                return "the query can't be read";
            }
            const auto& query = *reinterpret_cast<const QueryParams*>(params->data());
            using Culled = RE::BSPreCulledObjects;
            const bool own = query.visibleIDs == &Culled::GetVisibleObjects() && query.visibleObjects == Culled::GetDynamicObjectsVR() &&
                             query.shadowIDs == &Culled::GetVisibleShadowObjectsVR() && query.shadowObjects == Culled::GetDynamicShadowObjectsVR() &&
                             query.rainIDs == &Culled::GetVisibleRainObjects() && query.rainObjects == Culled::GetDynamicRainObjectsVR();
            return joined({ own ? "" : "the query's lists aren't BSPreCulledObjects'",
                isOf(query.camera, "NiCamera", "the query's camera"),
                isOf(query.shadowLight, "BSShadowDirectionalLight", "the query's light", true),
                query.shadowDistance >= 0.0F && query.shadowDistance < 1.0e7F && query.rainDistance >= 0.0F && query.rainDistance < 1.0e7F
                    ? ""
                    : "the query's distances are no distances",
                query.flags.underlying() <= 3 ? "" : std::format("the query's flags are {:#x}", query.flags.underlying()) });
        }

        std::string objectQuery(const std::uint64_t a_query)
        {
            const auto camera = member(a_query, &Query::camera);
            const auto buffer = member(a_query, &Query::occlusionBuffer);
            const auto objects = member(a_query, &Query::visibleObjects);
            const auto* data = RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton();
            if (!camera || !buffer || !objects || !data) {
                return "the object's query can't be read";
            }
            return joined({ isOf(*camera, "NiCamera", "the object query's camera"),
                *buffer == data->occlusionBuffer ? "" : "the object query's occlusion buffer isn't the visibility data's",
                *objects ? "" : "the object query has no list for what is seen" });
        }

        std::string dynamicObject(const Call& a_call)
        {
            return joined({ isOf(reinterpret_cast<const void*>(a_call.args[0]), "NiAVObject", "the object"), objectQuery(a_call.args[1]) });
        }

        /**
         * The functor is the query and a bool, the shape a bound with its record.
         */
        std::string fadeNodeShape(const Call& a_call)
        {
            const auto functor = peek<std::array<std::uint64_t, 2>>(a_call.args[0]);
            const auto shape = peek<std::array<std::byte, sizeof(RE::BSPrecomputedVisibility::VisibilityRenderData)>>(a_call.args[1]);
            if (!functor || !shape) {
                return "the functor or the shape can't be read";
            }
            const auto any = peek<std::uint8_t>((*functor)[1]);
            const auto& data = *reinterpret_cast<const RE::BSPrecomputedVisibility::VisibilityRenderData*>(shape->data());
            return joined({ objectQuery((*functor)[0]),
                any && *any <= 1 ? "" : "the functor's second pointer isn't a bool's",
                isOf(data.record.obj, "NiAVObject", "the shape"),
                (a_call.result & 0xFF) == 1 ? "" : "it answers false" });
        }

        std::string attached(const Call& a_call)
        {
            float scale;
            const auto bits = static_cast<std::uint32_t>(a_call.args[6]);
            std::memcpy(&scale, &bits, sizeof(scale));
            const bool isScale = scale > 0.0001F && scale < 1000.0F;
            return joined({ isOf(reinterpret_cast<const void*>(a_call.args[1]), "NiNode", "the parent"),
                isOf(reinterpret_cast<const void*>(a_call.args[3]), "TESObjectREFR", "the owner", true),
                isScale || std::abs(scale + 1.0F) < 0.0001F ? "" : std::format("the scale is {}", scale),
                isOf(reinterpret_cast<const void*>(a_call.args[7]), "TBO_InstanceData", "the instance data", true) });
        }

        std::string picked(const Call& a_call)
        {
            const auto direction = peek<std::array<float, 3>>(a_call.args[3]);
            const float length = direction ? std::hypot((*direction)[0], (*direction)[1], (*direction)[2]) : 0.0F;
            return joined({ isOf(reinterpret_cast<const void*>(a_call.args[0]), "ViewCasterBase", "the caster"),
                isOf(reinterpret_cast<const void*>(a_call.args[1]), "bhkWorld", "the world"),
                std::isfinite(length) && length > 0.0F ? "" : "the direction is none",
                (a_call.args[5] & 0xFF) <= 1 ? "" : "the sixth argument is no bool" });
        }

        const std::vector<Row>& rows()
        {
            static const std::vector<Row> all{
                { "GroupBatchState::GroupBatchState", 0x2813060, "", madeState },
                { "BSShaderAccumulator::MakeSortedGroupBatch", 0x281DF50, "", sortedBatch },
                { "RenderSubmissionThread::QueueGroup", 0x28BC680, "", queued },
                { "BSUtilityShader::CreateCommandBufferVR",
                    0x28F4500,
                    "48895C2410",
                    [](const Call& a_call) {
                        return joined({ isOf(reinterpret_cast<const void*>(a_call.args[0]), "BSUtilityShader", "the shader"), batchState(a_call.args[2]) });
                    } },
                { "BSShaderAccumulator::RenderAlphaGeometryVR",
                    0x281E640,
                    "",
                    [](const Call& a_call) {
                        const auto accumulator = member(a_call.args[1], &RenderState::accumulator);
                        return joined({ accumulator && reinterpret_cast<std::uint64_t>(*accumulator) == a_call.args[0] ? "" : "the state's accumulator isn't the one that draws",
                            sceneState(a_call.args[1]) });
                    } },
                { "BSDFLightShader::SetupPointLightGeometryVR",
                    0x29214E0,
                    "",
                    [](const Call& a_call) {
                        return joined({ isOf(reinterpret_cast<const void*>(a_call.args[1]), "BSLight", "the light"), sceneState(a_call.args[3]) });
                    } },
                { "BSDFCompositeShader::SetupDecalGeometryVR",
                    0x291A4F0,
                    "",
                    [](const Call& a_call) {
                        const auto last = peek<std::uint32_t>(a_call.args[4]);
                        return joined({ (a_call.args[2] & 0xFFFFFFFF) < 0x10000 ? "" : "the decal's index is no index",
                            sceneState(a_call.args[3]),
                            last && *last != 0xFFFFFFFF ? "" : "the last technique isn't kept" });
                    } },
                { "BSDistantObjectInstanceRenderer::RenderVR",
                    0x28273E0,
                    "",
                    [](const Call& a_call) {
                        return sceneState(a_call.args[1]);
                    } },
                { "BSShader::BeginTechniqueVR", 0x2814BE0, "", began },
                { "SceneRenderState's shader and technique", 0x2891280, "", changedTechnique },
                { "BSPrecomputedVisibility::MultiCellVisibilityData::DoQueryVR", 0x277D010, "", visibility },
                { "BSPrecomputedVisibility::TestDynamicObjectVR", 0x277FAC0, "", dynamicObject },
                { "BSPrecomputedVisibility::TestFadeNodeGeometry", 0x2780080, "", fadeNodeShape },
                { "BGSObjectInstanceExtra::LoadAndAttach3DVR", 0x3C8B0, "", attached },
                { "ViewCaster::UpdatePickRefVR", 0x9D13C0, "", picked },
            };
            return all;
        }

        re::WatchSpec specOf(const Row& a_row)
        {
            const auto function = REL::Module::get().base() + a_row.rva;
            // another round's watch of the same binding is at the function's start, so these have a name of their own
            static std::vector<std::unique_ptr<std::string>> names;
            const auto& name = *names.emplace_back(std::make_unique<std::string>(std::format("R35a {}", a_row.binding)));
            if (!a_row.prologue.empty()) {
                return { .binding = name, .function = function, .prologues = { "", "", "", a_row.prologue } };
            }
            return { .binding = name, .function = function, .sites = callsOf(function) };
        }

        struct Watched
        {
            re::Watch* watch = nullptr;
            Judged judged;
        };

        std::vector<std::unique_ptr<Watched>>& watched()
        {
            static std::vector<std::unique_ptr<Watched>> all;
            return all;
        }

        /**
         * Writes the watches once a session, each judging its first calls right after they ran, while the arguments still live.
         */
        void watchAll()
        {
            if (!watched().empty()) {
                return;
            }
            for (const auto& row : rows()) {
                auto& own = *watched().emplace_back(std::make_unique<Watched>());
                own.watch = &re::installWatch(specOf(row), true);
                if (!own.watch->written()) {
                    continue;
                }
                own.watch->setAfter([&judged = own.judged, judge = row.judge](const Call& a_call) {
                    if (judged.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                        return;
                    }
                    const auto wrong = judge(a_call);
                    if (wrong == NOTHING) {
                        return;
                    }
                    const std::scoped_lock lock(judged.lock);
                    if (wrong.empty()) {
                        ++judged.held;
                    } else if (judged.wrong.empty()) {
                        judged.wrong = wrong;
                    }
                });
            }
        }

        Step watch(Context& ctx)
        {
            if (watched().empty()) {
                return Step::skip("the watches weren't written at plugin load");
            }
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::string wrong;
            std::uint32_t seen = 0;
            for (std::size_t i = 0; i < rows().size(); ++i) {
                const std::string name(rows()[i].binding);
                auto& own = *watched()[i];
                if (!own.watch->written()) {
                    ctx.note(name, "no hook: " + own.watch->failure());
                    continue;
                }
                const std::scoped_lock lock(own.judged.lock);
                const auto held = own.judged.held.load();
                // RoundClose takes "N calls" as a proof, and nothing that starts with "0 calls" or "not judged"
                ctx.note(name,
                    held                 ? std::format("{} calls, {} judged", own.watch->calls(), held)
                    : own.watch->calls() ? std::format("not judged: {} calls, none with a type to check", own.watch->calls())
                                         : std::string("0 calls"));
                if (!own.judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, own.judged.wrong, held);
                } else if (held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} functions seen, each called as declared", seen, rows().size())) : Step::skip("the engine called none of them");
        }

        REBENCH_PROBE("R35a", "watch-states", Safety::Mutating,
            {
                .kind = Kind::Load,
                .frameBudget = 60,
                .description = "the engine's own calls of the draw and visibility functions of the round, each argument read through FO4-CommonLib's type: run it after an "
                               "exterior with decals, lamps and distant objects, and after equipping a weapon with mods",
                .atLoad = watchAll,
            },
            watch);
    }
}
