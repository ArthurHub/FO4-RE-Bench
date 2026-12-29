// Round 37, VR only: the renderer's five flags. Each setter and getter against the member's own byte, and IsDrawingStereo in all four
// states of the two flags it asks for.

#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "R37_queue.h"

namespace re_bench::probe::r37
{
    namespace
    {
        using Renderer = RE::BSGraphics::Renderer;

        struct Flag
        {
            std::string_view name;
            // the flag's byte in the renderer
            std::size_t offset;
            void (Renderer::*set)(bool);
            // null for stereoAllowed, which has no getter
            bool (Renderer::*get)();
        };

        constexpr Flag FLAGS[]{
            { "StereoAllowed", 1, &Renderer::SetStereoAllowed, nullptr },
            { "Stereo", 2, &Renderer::SetStereo, &Renderer::GetStereo },
            { "Scoped", 3, &Renderer::SetScoped, &Renderer::GetScoped },
            { "ScopePass", 4, &Renderer::SetScopePass, &Renderer::GetScopePass },
            { "Unk05", 5, &Renderer::SetUnk05, &Renderer::GetUnk05 },
        };

        /**
         * Sets each flag both ways and puts it back, within one step: nothing is drawn meanwhile, as the thread that draws has no jobs
         * between two frames.
         */
        Step judgeFlags(Context& ctx)
        {
            auto* renderer = Renderer::GetSingleton();
            const auto* thread = Submission::GetSingleton();
            if (!thread || !isIdle(*thread)) {
                return ctx.step() < 60 ? Step::next() : Step::skip("the thread that draws always had jobs between two frames");
            }
            auto* bytes = reinterpret_cast<volatile std::uint8_t*>(renderer);
            Verdict verdict(ctx);
            std::uint32_t own = 0;
            for (const auto& [name, offset, set, get] : FLAGS) {
                const std::uint8_t was = bytes[offset];
                own = own * 10 + was;
                EffectTally setter(Needs::Change);
                EffectTally getter(Needs::BothAnswers);
                for (const bool wanted : { was == 0, was != 0 }) {
                    const std::uint64_t others = *reinterpret_cast<const volatile std::uint64_t*>(renderer) & ~(0xFFULL << (offset * 8));
                    const bool before = bytes[offset] != 0;
                    (renderer->*set)(wanted);
                    setter.became("its byte", before, bytes[offset] != 0, wanted);
                    setter.check((*reinterpret_cast<const volatile std::uint64_t*>(renderer) & ~(0xFFULL << (offset * 8))) == others, "it changes a byte beside its own");
                    if (get) {
                        bytes[offset] = wanted ? 1 : 0;
                        getter.answered((renderer->*get)(), wanted);
                    }
                }
                bytes[offset] = was;
                verdict.add(std::format("BSGraphics::Renderer::Set{}", name), setter);
                if (get) {
                    verdict.add(std::format("BSGraphics::Renderer::Get{}", name), getter);
                }
            }

            const std::uint8_t allowed = bytes[1];
            const std::uint8_t stereo = bytes[2];
            EffectTally both(Needs::BothAnswers);
            for (std::uint8_t state = 0; state < 4; ++state) {
                bytes[1] = state & 1;
                bytes[2] = state >> 1;
                both.answered(renderer->IsDrawingStereo(), state == 3, std::format("with stereoAllowed {} and stereo {}", state & 1, state >> 1));
            }
            bytes[1] = allowed;
            bytes[2] = stereo;
            verdict.add("BSGraphics::Renderer::IsDrawingStereo", both);
            ctx.note("the flags between two frames", std::format("{:05}: stereoAllowed, stereo, scoped, scopePass, unk05", own));
            return verdict.step();
        }
    }

    REBENCH_PROBE("R37", "renderer-flags", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .description = "the renderer's five flags set both ways and read by their getters, held against the bytes, and IsDrawingStereo in the four states of its two",
        },
        judgeFlags);
}
