#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/probe/Probe.h"
#include "core/render/DrawHost.h"

// Game side: runs a probe's code once inside the frame's own draw, through the framework's draw host (VR: the game's
// player-space pass, on the game thread during play; flat: the UI pass). The host saves and restores the D3D11 surface
// around it, so what the job binds ends with it; what it changes in the engine's shadow state, it puts back itself.
namespace re_bench::re
{
    /**
     * A job for the next drawn frame: gets the frame (device, immediate context, the pass's render target) and answers
     * nothing when its checks held, else why not.
     */
    using DrawJob = std::function<std::optional<std::string>(const f4cf::render::DrawFrame&)>;

    /**
     * Runs a_job in the next frame's draw and steps until it ran: Step::next() while it waits, then pass or fail with
     * its answer. A job not run within a_frames (a loading screen, a host that could not install) fails the probe.
     * Every step of the probe must call it with the same job until it answers.
     */
    probe::Step runInDrawPass(probe::Context& ctx, const DrawJob& a_job, std::uint32_t a_frames = 120);
}
