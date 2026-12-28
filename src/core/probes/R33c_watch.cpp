// Round 33c (R33c): the round's functions of the renderer and of the graphs, seen where the engine calls them by itself, each judged by
// what it left behind or by its arguments' classes. The watches are written at plugin load.

#include <atomic>
#include <cmath>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/NetImmerse/NiPointLight.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r33c_watch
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
         * That the pass has the lights it was given.
         */
        std::string takesLights(const Call& a_call)
        {
            const auto* pass = arg<RE::BSRenderPass>(a_call, 0);
            const auto count = static_cast<std::uint8_t>(a_call.args[1]);
            auto* const* given = arg<RE::BSLight*>(a_call, 2);
            if (pass->numLights != count) {
                return std::format("the pass has {} lights after it, not {}", pass->numLights, count);
            }
            for (std::size_t i = 0; i < count; ++i) {
                if (pass->sceneLights[i] != given[i] || (given[i] && !r31_common::isA(given[i], "BSLight"))) {
                    return std::format("light {} of {} isn't the one it was given, or is a {}", i, count, className(given[i]));
                }
            }
            return {};
        }

        /**
         * That the pass is one of a shape with a lighting property, and that it has the lights that are asked for: the sun's place, then
         * theirs, each a point light.
         */
        std::string setsUpLights(const Call& a_call)
        {
#ifdef ENABLE_FALLOUT_VR
            constexpr std::size_t PASS = 2;
            constexpr std::size_t COUNT = 5;
#else
            constexpr std::size_t PASS = 1;
            constexpr std::size_t COUNT = 3;
#endif
            const auto* pass = arg<RE::BSRenderPass>(a_call, PASS);
            const auto count = static_cast<std::int32_t>(a_call.args[COUNT]);
            if (!r31_common::isA(pass->geometry, "BSGeometry") || !r31_common::isA(pass->shaderProperty, "BSLightingShaderProperty")) {
                return std::format("the pass has a {} and a {}", className(pass->geometry), className(pass->shaderProperty));
            }
            if (count < 0 || count >= pass->numLights) {
                return std::format("{} lights are asked for, the pass has {} with the sun's", count, pass->numLights);
            }
            for (std::int32_t i = 1; i <= count; ++i) {
                const auto* light = pass->sceneLights[i];
                if (!r31_common::isA(light, "BSLight") || !r31_common::isA(light->light.get(), "NiPointLight")) {
                    return std::format("light {} of {} is a {}", i, count, className(light));
                }
            }
            return {};
        }

        std::string releasesSubGraph(const Call& a_call)
        {
            if (arg<void>(a_call, 0) != RE::BSBehaviorGraphSwapSingleton::GetSingleton()) {
                return "its object isn't GetSingleton()";
            }
            const auto* graph = arg<void>(a_call, 1);
            return r31_common::isA(graph, "BShkbAnimationGraph") ? "" : std::format("argument 1 is a {}", className(graph));
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "BSRenderPass::SetLights",
                      .function = address(REL::VariantID(231947, 2318682, 0x28904B0)),
                      .prologues = { "48895C2408", "4055564156", "4055564156", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return takesLights(c);
                    } },
                { { .binding = "BSLightingShader::SetupPointLights",
                      .function = address(REL::VariantID(514989, 2319004, 0x28B8280)),
                      .prologues = { "4C89442418", "4C89442418", "4C89442418", "4C894C2420" } },
                    [](const Call& c) -> std::string {
                        return setsUpLights(c);
                    } },
                { { .binding = "BSBehaviorGraphSwapSingleton::ReleaseSubGraph",
                      .function = address(REL::VariantID(874306, 2257935, 0x17744F0)),
                      .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } },
                    [](const Call& c) -> std::string {
                        return releasesSubGraph(c);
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
            return seen ? Step::pass(std::format("{} of {} bindings seen, each as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R33c", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's functions since the game started, each judged by what it left or by its arguments: run it "
                           "after a walk among lamps and people",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
