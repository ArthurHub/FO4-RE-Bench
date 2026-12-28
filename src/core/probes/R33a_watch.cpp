// Round 33a (R33a): the round's functions, seen where the engine calls them by itself, each judged by the singleton it works on or by
// what it left behind. The watches are written at plugin load, so they see the calls while the session loads and draws. The
// functions whose arguments' classes say enough are rows of R31/watch-functions.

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

#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BSD3DResourceCreator.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSMTAManager.h"
#include "RE/Bethesda/BSPrecomputedVisibility.h"
#include "RE/Bethesda/BSProceduralGeometry.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/MobIterOperator.h"
#include "RE/Bethesda/ViewCaster.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r33a_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;

        /**
         * One watched binding: why a call isn't what the binding says, or nothing. Asked right after the call, on its thread, for the
         * first calls only.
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

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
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

        std::string isThis(const Call& a_call, const void* a_want, const std::string_view a_what)
        {
            return a_want && arg<void>(a_call, 0) == a_want ? "" : std::format("its object is {:#x}, not {} ({:p})", a_call.args[0], a_what, a_want);
        }

        std::string isOf(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto* object = arg<void>(a_call, a_index);
            return r31_common::isA(object, a_class) ? "" : std::format("argument {} is a {}, not a {}", a_index, className(object), a_class);
        }

        bool isNear(const float a_left, const float a_right)
        {
            return std::abs(a_left - a_right) < 0.001F;
        }

        const void* creator()
        {
            return RE::BSGraphics::RendererData::GetSingleton()->resourceCreator;
        }

#ifndef ENABLE_FALLOUT_VR
        /**
         * That a drawn pass' shader and material are the ones set now.
         */
        std::string keepsPass(const Call& a_call)
        {
            const auto* pass = arg<RE::BSRenderPass>(a_call, 0);
            const auto* material = pass->shaderProperty ? pass->shaderProperty->material : nullptr;
            const auto* shader = RE::BSBatchRenderer::GetCurrentShader();
            const auto* now = RE::BSBatchRenderer::GetCurrentMaterial();
            return shader == pass->shader && now == material ? ""
                                                             : std::format("the pass has shader {:p} and material {:p}, set are {:p} and {:p}",
                                                                   static_cast<const void*>(pass->shader),
                                                                   static_cast<const void*>(material),
                                                                   static_cast<const void*>(shader),
                                                                   static_cast<const void*>(now));
        }

        std::string clearsPass()
        {
            const bool clear = !RE::BSBatchRenderer::GetCurrentShader() && RE::BSBatchRenderer::GetCurrentTechnique() == 0 && !RE::BSBatchRenderer::GetCurrentMaterial();
            return clear ? "" : "a shader, technique or material is still set";
        }

        /**
         * That the look caster keeps the point and the reference it was handed.
         */
        std::string keepsTarget(const Call& a_call)
        {
            auto* caster = RE::ViewCaster::GetSingleton();
            const auto& contact = *arg<RE::NiPoint3>(a_call, 2);
            if (auto wrong = isThis(a_call, caster, "GetSingleton()"); !wrong.empty()) {
                return wrong;
            }
            return caster->QActivatePickRef() == arg<RE::ViewCasterData>(a_call, 1)->activatePickRef && isNear(caster->pickContactPoint.x, contact.x) &&
                           isNear(caster->pickContactPoint.z, contact.z)
                       ? ""
                       : "the caster has another reference or point after it";
        }
#endif

        std::string startsCollecting(const Call& a_call)
        {
            const auto mode = RE::BSMTAManager::GetMode();
            return mode == RE::BSMTAManager::MODE::kCollecting && RE::BSMTAManager::GetShaderAccumulator() == arg<void>(a_call, 0) && isOf(a_call, 0, "BSShaderAccumulator").empty()
                       ? ""
                       : std::format("the mode is {} after it, or the accumulator another", static_cast<int>(mode));
        }

        /**
         * That each argument is a color, and on the flat games that the shaders' ambient transform has half the difference of each
         * axis' two. FO4VR keeps the transform elsewhere.
         */
        std::string setsAmbient(const Call& a_call)
        {
            const auto& colors = *arg<RE::NiColor[3][2]>(a_call, 0);
            for (const auto& axis : colors) {
                for (const auto& color : axis) {
                    if (!(color.r >= 0.0F && color.r < 100.0F && color.g >= 0.0F && color.g < 100.0F && color.b >= 0.0F && color.b < 100.0F)) {
                        return std::format("{} {} {} is no color", color.r, color.g, color.b);
                    }
                }
            }
#ifndef ENABLE_FALLOUT_VR
            const auto& rotate = RE::BSShaderManager::State::GetSingleton()->directionalAmbientTransform.rotate;
            for (std::size_t i = 0; i < 3; ++i) {
                const auto& row = rotate[i];
                if (!isNear(row.x, (colors[i][1].r - colors[i][0].r) / 2) || !isNear(row.y, (colors[i][1].g - colors[i][0].g) / 2) ||
                    !isNear(row.z, (colors[i][1].b - colors[i][0].b) / 2)) {
                    return std::format("axis {} has {} {} {} in the shaders' transform", i, row.x, row.y, row.z);
                }
            }
#endif
            return {};
        }

        std::string takesPlayer()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return {};
            }
            const auto& centre = RE::TextureUpdateStage::GetCenter();
            const auto& at = player->data.location;
            // another thread may move the player in between
            return std::abs(centre.x - at.x) < 50.0F && std::abs(centre.y - at.y) < 50.0F && std::abs(centre.z - at.z) < 50.0F
                       ? ""
                       : std::format("the centre is {} {} {}, the player at {} {} {}", centre.x, centre.y, centre.z, at.x, at.y, at.z);
        }

        std::string accumulatesSun(const Call& a_call)
        {
            const bool group = arg<void>(a_call, 1) == RE::DrawWorld::GetSunShadowCullingGroup();
            return first({ isOf(a_call, 0, "BSShadowDirectionalLight"), group ? "" : "its group isn't GetSunShadowCullingGroup()" });
        }

        /**
         * That the path is one of a cell's combined meshes or its physics.
         */
        std::string asksCombined(const Call& a_call)
        {
            const std::string_view path(arg<char>(a_call, 1));
            return path.ends_with("_OC.NIF") || path.ends_with("_Physics.NIF") ? "" : std::format("its path is {}", path);
        }

        std::string asksVisibility(const Call& a_call)
        {
            RE::BSResource::ID wanted;
            wanted.GenerateFromPath("vis\\a.uvd");
            const auto ext = arg<RE::BSResource::ID>(a_call, 0)->ext;
            return ext == wanted.ext ? "" : std::format("the file's extension is {:#x}, not uvd", ext);
        }

        std::string makesSpline(const Call& a_call)
        {
            const auto& params = *arg<RE::BSProceduralGeometry::BendableSpline::GenerationParams>(a_call, 1);
            const bool sane = params.thickness > 0.0F && params.thickness < 10000.0F && params.slices >= 2 && params.slices <= 64 && params.color.r >= 0.0F &&
                              params.color.r <= 1.0F && std::isfinite(params.slack) && std::isfinite(params.numTiles);
            return first(
                { isOf(a_call, 0, "NiNode"), sane ? "" : std::format("its parameters: thickness {}, {} slices, red {}", params.thickness, params.slices, params.color.r) });
        }

        std::vector<Watched> watchedBindings()
        {
            return {
#ifndef ENABLE_FALLOUT_VR
                { { .binding = "BSBatchRenderer::RenderPassImmediatelySameTechnique",
                      .function = address(REL::VariantID(403067, 2318700, 0)),
                      .prologues = { "405741544157", "405741544157", "405741544157", "" } },
                    [](const Call& c) -> std::string {
                        return keepsPass(c);
                    } },
#endif
#ifndef ENABLE_FALLOUT_VR
                { { .binding = "BSBatchRenderer::EndCurrentPass",
                      .function = address(REL::VariantID(15937, 2318704, 0)),
                      .sites = callsOf(address(REL::VariantID(15937, 2318704, 0))) },
                    [](const Call&) -> std::string {
                        return clearsPass();
                    } },
#endif
                { { .binding = "BSMTAManager::StartAccumulation",
                      .function = address(REL::VariantID(312795, 2318473, 0x28755C0)),
                      .prologues = { "65488B042558000000", "65488B042558000000", "65488B042558000000", "65488B042558000000" } },
                    [](const Call& c) -> std::string {
                        return startsCollecting(c);
                    } },
                { { .binding = "BSShaderManager::SetDirectionalAmbientColors",
                      .function = address(REL::VariantID(1427080, 2316552, 0x27F57A0)),
                      .prologues = { "4883EC288B01", "488BC44881ECA8000000", "488BC44881ECA8000000", "4055488BEC" },
                      .shape = re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        return setsAmbient(c);
                    } },
                { { .binding = "TextureUpdateStage::StartOver",
                      .function = address(REL::RelocationID(812159, 2229526)),
                      .sites = callsOf(address(REL::RelocationID(812159, 2229526))) },
                    [](const Call&) -> std::string {
                        return takesPlayer();
                    } },
                { { .binding = "BSPrecomputedVisibility::MultiCellVisibilityData::TrySwapTomes",
                      .function = address(REL::VariantID(1377511, 2317369, 0x277DA00)),
                      .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return isThis(c, RE::BSPrecomputedVisibility::MultiCellVisibilityData::GetSingleton(), "the visibility data");
                    } },
                { { .binding = "HighActorCuller::Run",
                      .function = address(REL::VariantID(1127689, 2232734, 0xEE91B0)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isThis(c, RE::HighActorCuller::GetSingleton(), "GetSingleton()"), isOf(c, 1, "NiCamera") });
                    } },
                { { .binding = "BSShadowDirectionalLight::AccumulateFromLists",
                      .function = address(REL::VariantID(1390075, 2319338, 0x290D640)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return accumulatesSun(c);
                    } },
                { { .binding = "BSD3DResourceCreator::AddImmutableConstantBufferToCreate",
                      .function = address(REL::VariantID(497314, 2277418, 0x1DD2DE0)),
                      .prologues = { "48895C2408", "405741544155", "405741544155", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isThis(c, creator(), "the renderer's"), c.result ? "" : "it gives no record" });
                    } },
                { { .binding = "BSD3DResourceCreator::AddBufferToRelease",
                      .function = address(REL::RelocationID(1278677, 2277426)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return isThis(c, creator(), "the renderer's");
                    } },
                { { .binding = "BSBehaviorGraphSwapSingleton::UpdateForManager",
                      .function = address(REL::RelocationID(186714, 2257931)),
                      .prologues = { "4055535657", "488BC45553", "488BC45553", "4055535657" } },
                    [](const Call& c) -> std::string {
                        return first({ isThis(c, RE::BSBehaviorGraphSwapSingleton::GetSingleton(), "GetSingleton()"), isOf(c, 1, "BSAnimationGraphManager") });
                    } },
                { { .binding = "BSSubBehaviorGraphSingleton::GetDataIfLoaded",
                      .function = address(REL::RelocationID(604010, 2258156)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return isThis(c, RE::BSSubBehaviorGraphSingleton::GetSingleton(), "GetSingleton()");
                    } },
                { { .binding = "BSSubBehaviorGraphSingleton::RemoveSubGraph",
                      .function = address(REL::RelocationID(99403, 2258155)),
                      .prologues = { "405341574883EC38", "405741554883EC58", "405741554883EC58", "405341574883EC38" } },
                    [](const Call& c) -> std::string {
                        return isThis(c, RE::BSSubBehaviorGraphSingleton::GetSingleton(), "GetSingleton()");
                    } },
                { { .binding = "BGSCombinedCellGeometryDB::ModelDB::AddRequest",
                      .function = address(REL::VariantID(838348, 2199257, 0x342BA0)),
                      .prologues = { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" } },
                    [](const Call& c) -> std::string {
                        return asksCombined(c);
                    } },
                { { .binding = "BSVisDB::Request",
                      .function = address(REL::RelocationID(610876, 2318164)),
                      .prologues = { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return asksVisibility(c);
                    } },
                { { .binding = "BSProceduralGeometry::BendableSpline::CreateInstance",
                      .function = address(REL::RelocationID(602951, 2276107)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return makesSpline(c);
                    } },
#ifndef ENABLE_FALLOUT_VR
                { { .binding = "ViewCasterBase::SetViewCasterData",
                      .function = address(REL::VariantID(664226, 2219550, 0x9D1020)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "" } },
                    [](const Call& c) -> std::string {
                        return keepsTarget(c);
                    } },
#endif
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
            return seen ? Step::pass(std::format("{} of {} bindings seen, each as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R33a", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's functions since the game started, each judged by the object it works on or by what it left "
                           "behind: run it after a walk outside, a look at things to activate and a settlement with wires",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
