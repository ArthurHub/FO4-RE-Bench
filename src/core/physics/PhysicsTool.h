#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "core/physics/PhysicsScene.h"
#include "core/physics/PhysicsSettings.h"

namespace re_bench::physics
{
    /**
     * The devbench action "physics": the prototype's switches, a measured stretch of frames, and the scripted comparison,
     * which plays the same scene with each of several settings and measures each. Game thread only.
     */
    class PhysicsTool
    {
    public:
        void addAction();
        void onGameLoaded();
        void onFrameUpdate();

    private:
        struct Variant
        {
            std::string name;
            Settings settings;
        };

        nlohmann::json handle(const nlohmann::json& args);
        nlohmann::json status() const;
        nlohmann::json set(const nlohmann::json& args);
        nlohmann::json measure(const nlohmann::json& args);
        nlohmann::json compare(const nlohmann::json& args);
        void startVariant();
        void playVariant();
        void endCompare(const std::string& problem);

        PhysicsScene _scene;
        std::vector<Variant> _variants;
        std::size_t _variant = 0;
        PhysicsScene::Parts _parts;
        std::uint32_t _frames = 0;
        bool _comparing = false;
        bool _isInPlace = false; // the comparison measures what is there, without the scene
        std::uint32_t _settled = 0; // frames since the variant was switched to, in place
        nlohmann::json _results = nlohmann::json::array();
        std::string _problem;
    };
}
