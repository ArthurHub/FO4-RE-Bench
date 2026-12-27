#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "core/physics/Measures.h"

namespace re_bench::physics
{
    /**
     * What a way is measured of: a node as it is shown, or an actor by the place the game has for it.
     */
    struct Followed
    {
        std::string name;
        RE::NiPointer<RE::NiAVObject> node;
        RE::NiPointer<RE::TESObjectREFR> actor;
    };

    struct WayReport
    {
        std::string name;
        // how far the node is shown from its smooth path, in millimeters: by the game's time, and as if every frame were
        // shown for as long as the others, as a headset does
        Summary byGameTime;
        Summary byFrame;
        double moved = 0.0; // millimeters
        double rose = 0.0; // millimeters, the highest place above the lowest one before it
        double fell = 0.0; // millimeters, the last place below the first
        double across = 0.0; // millimeters, from the first place to the last without the height
    };

    struct MeterReport
    {
        std::size_t frames = 0;
        std::size_t framesStopped = 0; // without an update of the physics: a menu, a pause, a load
        double seconds = 0.0; // of real time
        UpdateReport updates;
        std::vector<WayReport> ways;
    };

    /**
     * Records a stretch of frames: the updates of the physics on the thread that runs them, the nodes on the game thread.
     */
    class PhysicsMeter
    {
    public:
        void start(std::uint32_t frames, std::vector<Followed> followed);
        void stop();
        void onUpdate(const UpdateRecord& record);
        void onFrame();
        [[nodiscard]] bool isRunning() const;
        [[nodiscard]] MeterReport report() const;

    private:
        struct Frame
        {
            double realTime = 0.0; // seconds
            std::size_t updates = 0; // finished by then
        };

        mutable std::mutex _lock;
        std::uint32_t _wanted = 0;
        std::uint32_t _stopped = 0;
        bool _running = false;
        std::vector<UpdateRecord> _updates;
        std::vector<Frame> _frames;
        std::vector<Followed> _followed;
        std::vector<std::vector<RE::NiPoint3>> _places; // by followed node, then by frame
    };
}
