#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/physics/PhysicsMeter.h"

namespace re_bench::physics
{
    /**
     * The scene the settings are compared in, built of things of its own in front of the player: a pile of clutter that
     * falls and comes to rest, a chain of joined things that swings, a thing the player's grab spring carries in a circle,
     * a settler that dies and falls, a thrown ball, and the player's own jumps. Everything starts from the same places each time. clear() deletes what it placed
     * and nothing else. Game thread only.
     */
    class PhysicsScene
    {
    public:
        struct Parts
        {
            bool pile = true;
            bool chain = true;
            bool held = true;
            bool ragdoll = true;
            bool thrown = false;
            bool jumps = false; // the player's own
        };

        enum class State : std::uint8_t
        {
            Empty,
            Loading, // the things are placed, and wait for their bodies
            Ready, // everything is there: begin() starts it
            Playing,
            Failed,
        };

        std::string build(const Parts& parts);
        void onFrame();
        void begin();
        void clear();
        [[nodiscard]] std::vector<Followed> followed() const;
        [[nodiscard]] bool isPileAsleep() const;
        [[nodiscard]] std::vector<RE::NiPoint3> pilePlaces() const;
        void wakePile() const;

        [[nodiscard]] State state() const
        {
            return _state;
        }

        [[nodiscard]] const std::string& problem() const
        {
            return _problem;
        }

    private:
        struct Thing
        {
            RE::ObjectRefHandle handle;
            RE::NiPoint3 start; // game units
            RE::hknpBodyId body{ 0x7FFFFFFF };
        };

        bool place(RE::TESBoundObject& object, const RE::NiPoint3& start, std::vector<Thing>& things);
        bool findBody(Thing& thing) const;
        std::string join();
        [[nodiscard]] bool isChainWhole() const;
        void carry();
        void jump();
        void fail(std::string problem);
        [[nodiscard]] RE::NiPoint3 ahead(float forward, float right, float up) const;

        State _state = State::Empty;
        std::string _problem;
        Parts _parts;
        RE::NiPointer<RE::bhkWorld> _world;
        RE::NiPoint3 _origin; // where the player stood
        float _heading = 0.0F;
        std::uint32_t _frames = 0; // in the state
        double _carried = 0.0; // seconds of game time
        double _jumpsAt = 0.0; // the same, of the next jump

        std::vector<Thing> _pile;
        std::vector<Thing> _chain;
        std::vector<Thing> _held;
        std::vector<Thing> _thrown;
        RE::ObjectRefHandle _settler;
        std::vector<std::uint32_t> _joints;
        bool _springMade = false;
    };
}
