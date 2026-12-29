#pragma once

// VR only: what the probes of the thread that draws share. The functions that queue its jobs, the queue's counters, and the renderer's
// state a job changes.

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSShaderAccumulator.h"
#include "RE/Bethesda/BSThread.h"

#include "core/probes/R37_common.h"

namespace re_bench::probe::r37
{
    using Submission = RE::RenderSubmissionThread;

    constexpr std::uintptr_t RUN = 0x28C97F0;

    /**
     * The functions that push one job each, in the order of QUEUE_FUNCTIONS.
     */
    enum QueueKind : std::size_t
    {
        CAMERA,
        INVERSE,
        TARGET,
        STEREO,
        DEPTH_PASS,
        DECALS,
        BLENDED_DECALS,
        PASS,
        GROUP,
        SORTED_GROUP,
        ALPHA,
        QUEUE_KINDS,
    };

    struct QueueFunction
    {
        std::string_view binding;
        std::uintptr_t rva;
        std::string_view prologue;
        re::WatchShape shape;
        // the vtable of the std::function its job is kept in
        std::uintptr_t jobTable;
    };

    inline constexpr std::array<QueueFunction, QUEUE_KINDS> QUEUE_FUNCTIONS{ {
        { "RenderSubmissionThread::QueueCameraData", 0x28BBD40, "40534883EC40", re::WatchShape::ThreeIntsFloat, 0x30BC0F8 },
        { "RenderSubmissionThread::QueueInverseCameraMatrices", 0x28BBDD0, "48895C2408", re::WatchShape::Ints, 0x30BC138 },
        { "RenderSubmissionThread::QueueSetCurrentRenderTarget", 0x28BBF00, "48895C2408", re::WatchShape::Ints, 0x30BC178 },
        { "RenderSubmissionThread::QueueSetStereo", 0x28BC050, "48895C2408", re::WatchShape::Ints, 0x30BC1B8 },
        { "RenderSubmissionThread::QueueZPrePass", 0x28BC190, "40534883EC40", re::WatchShape::ThreeIntsFloat, 0x30BC1F8 },
        { "RenderSubmissionThread::QueueDecals", 0x28BC230, "48896C2418", re::WatchShape::Ints, 0x30BC238 },
        { "RenderSubmissionThread::QueueBlendedDecals", 0x28BC370, "48896C2418", re::WatchShape::Ints, 0x30BC278 },
        { "RenderSubmissionThread::QueuePass", 0x28BC4B0, "48895C2408", re::WatchShape::Ints, 0x30BC2B8 },
        { "RenderSubmissionThread::QueueGroup", 0x28BC680, "48895C2408", re::WatchShape::Ints, 0x30BC2F8 },
        { "RenderSubmissionThread::QueueSortedGroup", 0x28BC7C0, "48895C2408", re::WatchShape::Ints, 0x30BC338 },
        { "RenderSubmissionThread::QueueAlphaPasses", 0x28BC900, "48895C2418", re::WatchShape::Ints, 0x30BC378 },
    } };

    inline std::uintptr_t vrAddress(const std::uintptr_t a_rva)
    {
        return REL::Module::get().base() + a_rva;
    }

    inline bool flagArgument(const Call& a_call, const std::size_t a_index)
    {
        return (a_call.args[a_index] & 0xFF) != 0;
    }

    /**
     * One call of a queue function from inside QueueForwardAlpha or QueueRefraction. The camera and the depths are QueueCameraData's.
     */
    struct NestedCall
    {
        QueueKind kind;
        std::uint8_t group = 0;
        const void* camera = nullptr;
        float minDepth = 0.0F;
        float maxDepth = 0.0F;
    };

    RE::GroupBatchState* batchState(QueueKind a_kind, const Call& a_call);
    bool pushesJob(QueueKind a_kind, const Call& a_call);
    std::optional<std::vector<NestedCall>>& nestedCalls();
    void watchQueue();

    /**
     * Whether the queue has nothing left. Between two frames it has to be so, as RenderPreUI waits for its jobs.
     */
    inline bool isIdle(const Submission& a_thread)
    {
        const volatile auto& queue = a_thread.queue;
        return queue.jobCount == 0 && queue.pushed == queue.done;
    }

    /**
     * The state the next draw is made with.
     */
    inline RE::BSGraphics::RendererShadowState* shadowState()
    {
        auto* context = RE::BSGraphics::GetCurrentContext();
        return context ? &context->shadowState : nullptr;
    }

    /**
     * The renderer's own number of a logical render target, as the shadow state keeps it.
     */
    inline std::int32_t platformTarget(const std::int32_t a_target)
    {
        return a_target < 0 ? -1 : static_cast<std::int32_t>(RE::BSGraphics::RenderTargetManager::GetSingleton()->GetPlatformTargetFromRenderTarget(a_target));
    }

    inline bool isBound(const std::size_t a_slot, const std::int32_t a_target)
    {
        const auto* state = shadowState();
        return state && static_cast<std::int32_t>(state->renderTargets[a_slot]) == platformTarget(a_target);
    }
}
