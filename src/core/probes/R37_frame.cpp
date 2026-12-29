// Round 37: what the game puts into DrawWorld for each frame. As DrawWorld::Begin starts, the probe puts a pass-through of its own in the
// place of each callback, with the engine's setter; the engine then has to call it, where and with what the declaration says.

#include <atomic>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include <intrin.h>

#include "RE/Bethesda/DrawWorld.h"

#include "R37_common.h"

namespace re_bench::probe::r37
{
    namespace
    {
        namespace draw = RE::DrawWorld;

        // between the start and the end of DrawWorld::Begin, on the game's thread
        std::atomic<bool> g_inBegin{ false };
        std::atomic<bool> g_armed{ false };

        EffectTally g_finalTarget{ Needs::Check };
        EffectTally g_setFinalTarget{ Needs::Change };

        void anyCall(EffectTally&)
        {}

        // where the engine called the pass-through from
        thread_local std::uintptr_t g_calledFrom = 0;

        /**
         * Its neighbours among the callbacks are called from other functions, so the caller tells that the place is this one's.
         */
        void checkLandscape(EffectTally& a_tally)
        {
            constexpr std::uintptr_t LAST_CALL = 0x300;
            static const REL::Relocation<std::uintptr_t> mainAccumulate{ REL::VariantID(718911, 2318292, 0x28430A0) };
            const auto from = g_calledFrom - mainAccumulate.address();
            a_tally.check(from < LAST_CALL, [&] {
                return std::format("it is called from MainAccumulate +{:X}", from);
            });
        }

        void checkWater(EffectTally& a_tally, RE::BSGeometryListCullingProcess* a_process)
        {
            a_tally.check(isA(a_process, "BSGeometryListCullingProcess"), "it isn't given a BSGeometryListCullingProcess");
        }

        void checkVats(EffectTally& a_tally, RE::NiCamera* a_camera)
        {
            a_tally.check(a_camera && a_camera == draw::GetWorldCamera(), "it isn't given the world's camera");
        }

        void checkPost(EffectTally& a_tally, const std::int32_t a_target)
        {
            const auto wanted = draw::GetFinalRenderTarget();
            a_tally.check(a_target == wanted, [&] {
                return std::format("it is given target {}, and GetFinalRenderTarget is {}", a_target, wanted);
            });
            g_finalTarget.check(a_target == wanted, "the engine hands the 3D interface another target");
        }

        void checkFirstPerson(EffectTally& a_tally, RE::BSTArray<RE::NiPointer<RE::NiAVObject>>* a_objects)
        {
            a_tally.check(a_objects && a_objects->size() < 4096, "it isn't given a list");
        }

        void checkFlare(EffectTally& a_tally, const RE::NiCamera& a_camera)
        {
            a_tally.check(isA(&a_camera, "NiCamera"), "it isn't given a camera");
        }

#ifdef ENABLE_FALLOUT_VR
        void checkFrameStart(EffectTally& a_tally)
        {
            a_tally.check(g_inBegin.load(), "it is called outside of Begin");
        }
#endif

        /**
         * One callback: the engine's setter and getter, the pass-through, and what a call of it has to be given.
         */
        struct Slot
        {
            std::string_view setter;
            std::string_view getter;
            void (*put)();
            void (*takeBack)();
            EffectTally* tally;
            std::atomic<std::uint32_t>* calls;
        };

        template <auto Set, auto Get, auto Check, class Function>
        struct Callback;

        template <auto Set, auto Get, auto Check, class... Args>
        struct Callback<Set, Get, Check, void(Args...)>
        {
            static inline std::atomic<void (*)(Args...)> game{ nullptr };
            static inline std::atomic<std::uint32_t> calls{ 0 };
            static inline EffectTally tally{ Needs::Change };

            /**
             * What the engine calls instead of the game's function, which it hands the call to.
             */
            static void passThrough(Args... a_args)
            {
                if (g_armed.load(std::memory_order_acquire)) {
                    ++calls;
                    tally.changed();
                    g_calledFrom = reinterpret_cast<std::uintptr_t>(_ReturnAddress());
                    Check(tally, a_args...);
                }
                if (const auto own = game.load(std::memory_order_acquire)) {
                    own(a_args...);
                }
            }

            /**
             * Null stays null, as the engine tests some of them. A Begin without a new set of callbacks before it finds the pass-through.
             */
            static void put()
            {
                const auto now = Get();
                if (!now || now == &passThrough) {
                    return;
                }
                game.store(now, std::memory_order_release);
                Set(&passThrough);
                tally.check(Get() == &passThrough, "the getter doesn't give what the setter was given");
            }

            static void takeBack()
            {
                if (Get() == &passThrough) {
                    Set(game.load());
                }
            }

            static constexpr Slot slot(const std::string_view a_setter, const std::string_view a_getter)
            {
                return { a_setter, a_getter, &put, &takeBack, &tally, &calls };
            }
        };

        const Slot SLOTS[]{
            Callback<&draw::SetLandscapeCullFunc, &draw::GetLandscapeCullFunc, &checkLandscape, draw::LandscapeCullFunc_t>::slot("DrawWorld::SetLandscapeCullFunc",
                "DrawWorld::GetLandscapeCullFunc"),
            Callback<&draw::SetVATSEffectRenderFunc, &draw::GetVATSEffectRenderFunc, &checkVats, draw::VATSEffectRenderFunc_t>::slot("DrawWorld::SetVATSEffectRenderFunc",
                "DrawWorld::GetVATSEffectRenderFunc"),
            Callback<&draw::SetInterface3DPostRenderFunc, &draw::GetInterface3DPostRenderFunc, &checkPost, draw::Interface3DPostRenderFunc_t>::slot(
                "DrawWorld::SetInterface3DPostRenderFunc", "DrawWorld::GetInterface3DPostRenderFunc"),
            Callback<&draw::SetAdditional1stPersonFunc, &draw::GetAdditional1stPersonFunc, &checkFirstPerson, draw::Additional1stPersonFunc_t>::slot(
                "DrawWorld::SetAdditional1stPersonFunc", "DrawWorld::GetAdditional1stPersonFunc"),
            Callback<&draw::SetLensFlareRenderFunc, &draw::GetLensFlareRenderFunc, &checkFlare, draw::LensFlareRenderFunc_t>::slot("DrawWorld::SetLensFlareRenderFunc",
                "DrawWorld::GetLensFlareRenderFunc"),
            Callback<&draw::SetOcclusionMapRenderFunc, &draw::GetOcclusionMapRenderFunc, &anyCall, draw::OcclusionMapRenderFunc_t>::slot("DrawWorld::SetOcclusionMapRenderFunc",
                "DrawWorld::GetOcclusionMapRenderFunc"),
            Callback<&draw::SetUpdateWaterFunc, &draw::GetUpdateWaterFunc, &checkWater, draw::UpdateWaterFunc_t>::slot("DrawWorld::SetUpdateWaterFunc",
                "DrawWorld::GetUpdateWaterFunc"),
            Callback<&draw::SetCompanionLocalMapRenderFunc, &draw::GetCompanionLocalMapRenderFunc, &anyCall, draw::CompanionLocalMapRenderFunc_t>::slot(
                "DrawWorld::SetCompanionLocalMapRenderFunc", "DrawWorld::GetCompanionLocalMapRenderFunc"),
#ifdef ENABLE_FALLOUT_VR
            Callback<&draw::SetFrameStartFuncVR, &draw::GetFrameStartFuncVR, &checkFrameStart, draw::FrameStartFuncVR_t>::slot("DrawWorld::SetFrameStartFuncVR",
                "DrawWorld::GetFrameStartFuncVR"),
#endif
        };

        /**
         * As Begin starts, the game has set all of a frame's callbacks and called none. The final target is another number for a moment.
         */
        void onBegin(const Call&)
        {
            g_inBegin.store(true);
            if (!g_armed.load(std::memory_order_acquire)) {
                return;
            }
            for (const auto& slot : SLOTS) {
                slot.put();
            }
            const auto was = draw::GetFinalRenderTarget();
            draw::SetFinalRenderTarget(was + 1);
            g_setFinalTarget.became("the target", was, std::int32_t{ draw::GetFinalRenderTarget() }, was + 1);
            draw::SetFinalRenderTarget(was);
        }

        re::Watch* g_begin = nullptr;

        void atLoad()
        {
            constexpr std::uintptr_t VR = 0x2841530;
            const auto address = REL::Module::IsVR() ? REL::Module::get().base() + VR : REL::RelocationID(502840, 2318286).address();
            g_begin = &re::installWatch({ .binding = "DrawWorld::Begin (the callbacks)",
                                            .function = address,
                                            .prologues = { "488BC4534881ECB0000000", "488BC4534881ECB0000000", "488BC4534881ECB0000000", "4881EC98000000" } },
                true);
            g_begin->setAfter([](const Call&) {
                g_inBegin.store(false);
            });
            g_begin->setBefore(onBegin);
        }

        /**
         * Has the pass-throughs in place for 120 frames, puts the game's functions back, and judges.
         */
        Step watchCallbacks(Context& ctx)
        {
            constexpr std::uint32_t FRAMES = 120;
            if (!g_begin || !g_begin->written()) {
                return Step::fail("DrawWorld::Begin isn't watched: " + (g_begin ? g_begin->failure() : std::string("not tried")));
            }
            if (ctx.step() == 0) {
                for (const auto& slot : SLOTS) {
                    slot.calls->store(0);
                }
                g_armed.store(true, std::memory_order_release);
                return Step::next();
            }
            if (ctx.step() < FRAMES) {
                return Step::next();
            }
            g_armed.store(false, std::memory_order_release);
            for (const auto& slot : SLOTS) {
                slot.takeBack();
            }
            Verdict verdict(ctx);
            for (const auto& slot : SLOTS) {
                const auto more = std::format(", the engine called it {} times in {} frames", slot.calls->load(), FRAMES);
                verdict.add(slot.setter, *slot.tally, more);
                verdict.add(slot.getter, *slot.tally, more);
            }
            verdict.add("DrawWorld::GetFinalRenderTarget", g_finalTarget);
            verdict.add("DrawWorld::SetFinalRenderTarget", g_setFinalTarget);
            return verdict.step();
        }
    }

    REBENCH_PROBE("R37", "frame-callbacks", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "pass-throughs in the place of DrawWorld's callbacks for 120 frames, set as Begin starts: the engine calls them with what the declarations say",
            .atLoad = atLoad,
        },
        watchCallbacks);
}
