// Slice S14: cameras, culling, the renderer's singletons and the extra data of nodes. The probes make cameras, culling
// processes and nodes of their own; the ones that change the game's sky, screen effects or field of view leave it so.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"
#ifndef ENABLE_FALLOUT_VR
#include "flat/game/ScreenRay.h"
#include "flat/render/ScreenSize.h"
#endif

#include <cmath>
#include <deque>
#include <functional>

// windows.h makes near and far empty macros, and NiFrustum has members of those names
#undef near
#undef far

namespace re_bench::probe
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        float distanceOf(const RE::NiPoint3& left, const RE::NiPoint3& right)
        {
            return (left - right).Length();
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return f4cf::common::fEqual(left, right, tolerance);
        }

        // The view a probe's camera gets: 90 degrees, 10 to 10000 units.
        RE::NiFrustum testFrustum()
        {
            RE::NiFrustum frustum{};
            frustum.left = -1.0f;
            frustum.right = 1.0f;
            frustum.top = 1.0f;
            frustum.bottom = -1.0f;
            frustum.near = 10.0f;
            frustum.far = 10000.0f;
            frustum.ortho = false;
            return frustum;
        }

        /**
         * A camera of the probe's own where the world's camera is, with testFrustum. Null with the reason in a_why.
         */
        RE::NiPointer<RE::NiCamera> makeCamera(std::string& a_why)
        {
            const auto* world = RE::Main::WorldRootCamera();
            RE::NiPointer<RE::NiCamera> camera{ RE::NiCamera::Create() };
            if (!world || !camera) {
                a_why = !world ? "no world camera" : "NiCamera::Create gave nothing";
                return nullptr;
            }
            if (className(camera.get()) != "NiCamera") {
                a_why = "NiCamera::Create made a " + className(camera.get());
                return nullptr;
            }
            // UpdateWorldData makes the world transform and the camera's world-to-camera matrix from local
            camera->local = world->world;
            camera->SetViewFrustum(testFrustum());
            RE::NiUpdateData update;
            camera->UpdateWorldData(&update);
            return camera;
        }

        /**
         * The world's scene graph, its camera and culling process, the player's camera and the shader state. Gives what
         * is wrong, nothing when all fits.
         */
        std::string checkSingletons(Context& ctx)
        {
            auto* root = RE::Main::GetWorldRootNode();
            auto* camera = RE::Main::WorldRootCamera();
            ctx.note("world root", className(root));
            if (className(root) != "SceneGraph" || className(camera) != "NiCamera" || root->GetCamera() != camera) {
                return "the world's scene graph isn't a SceneGraph with the world camera";
            }
            const auto* culler = root->GetCullingProcess();
            ctx.note("culler", className(culler));
            if (culler && !className(culler).contains("CullingProcess")) {
                return "the scene graph's culler is no culling process";
            }
            ctx.note("near, far, fov", std::format("{} {} {}", root->GetNearDistance(), root->GetFarDistance(), root->GetCurrentFOV()));
            if (!(root->GetNearDistance() > 0.0f && root->GetFarDistance() > root->GetNearDistance())) {
                return "the scene graph's distances are no view";
            }
            ctx.note("LOD roots", className(RE::Main::GetLandLODRoot()) + ", " + className(RE::Main::GetObjectLODRoot()));
            for (const auto* lod : { RE::Main::GetLandLODRoot(), RE::Main::GetObjectLODRoot() }) {
                if (lod && !className(lod).contains("Node")) {
                    return "a LOD root is no node";
                }
            }
            auto* playerCamera = RE::PlayerCamera::GetSingleton();
            RE::NiPointer<RE::NiNode> cameraRoot;
            const bool hasRoot = playerCamera->GetCameraRoot(cameraRoot);
            if (hasRoot != (cameraRoot != nullptr) || cameraRoot.get() != playerCamera->cameraRoot.get() || playerCamera->GetCameraCurrentState() != playerCamera->currentState) {
                return "GetCameraRoot or GetCameraCurrentState gives another than the camera's members";
            }
            RE::NiPoint3 position;
            const bool hasPosition = playerCamera->GetCameraPosition(position, false);
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            ctx.note("camera position",
                std::format("{} at {:.0f} {:.0f} {:.0f}, {:.0f} from the player", hasPosition, position.x, position.y, position.z, distanceOf(position, player.data.location)));
            if (hasPosition && distanceOf(position, player.data.location) > 2000.0f) {
                return "GetCameraPosition is nowhere near the player";
            }
            return {};
        }

        /**
         * The shader state, the resource manager's view of it, the renderer's window and targets: read only, as the
         * thread that draws uses them.
         */
        std::string checkRenderer(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            const auto* scene = state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld);
            ctx.note("world shadow scene", className(scene));
            if (className(scene) != "ShadowSceneNode") {
                return "BSShaderManager::State has no ShadowSceneNode for the world";
            }
            auto* resources = RE::BSShaderResourceManager::GetSingleton();
            ctx.note("resource manager", className(resources));
            if (className(resources) != "BSShaderResourceManager") {
                return "BSShaderResourceManager::GetSingleton isn't one";
            }
            // the manager reads the shader state's timers, which the state's layout must have where it puts them
            const float frames = resources->GetShaderFrameCount();
            const float delta = resources->GetShaderTimerDelta();
            ctx.note("timers",
                std::format("frame {} (state {}), delta {} (state {})",
                    frames,
                    state->GetTimerValue(RE::BSShaderManager::BSShaderTimerMode::kFrameCount),
                    delta,
                    state->GetTimerValue(RE::BSShaderManager::BSShaderTimerMode::kDelta)));
            if (!isClose(frames, state->GetTimerValue(RE::BSShaderManager::BSShaderTimerMode::kFrameCount), 0.5f) ||
                !isClose(delta, state->GetTimerValue(RE::BSShaderManager::BSShaderTimerMode::kDelta), 0.0001f)) {
                return "the resource manager's timers aren't the shader state's";
            }
            RE::NiPoint3 up, right, direction;
            resources->GetCameraVectors(&up, &right, &direction);
            ctx.note("camera vectors", std::format("up {:.2f} {:.2f} {:.2f}, direction {:.2f} {:.2f} {:.2f}", up.x, up.y, up.z, direction.x, direction.y, direction.z));
            if (!isClose(up.Length(), 1.0f, 0.01f) || !isClose(direction.Length(), 1.0f, 0.01f) || std::abs(up.Dot(direction)) > 0.01f) {
                return "GetCameraVectors gives no axes";
            }
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            auto* window = RE::BSGraphics::GetCurrentRendererWindow();
            const auto rect = window ? window->GetWindowRect() : RE::NiRect<std::int32_t>{};
            ctx.note("window", std::format("{} {} {} {}", rect.left, rect.right, rect.top, rect.bottom));
            if (!window || window < data->renderWindow || window >= data->renderWindow + 32 || rect.right <= rect.left || rect.bottom <= rect.top) {
                return "GetCurrentRendererWindow isn't a window of the renderer's with a size";
            }
            const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            using Manager = RE::BSGraphics::RenderTargetManager;
            const auto& renderTargets = manager->GetMember(&Manager::renderTargetID);
            const auto& depthTargets = manager->GetMember(&Manager::depthStencilTargetID);
            for (std::int32_t i = 0; i < 4; ++i) {
                if (manager->GetPlatformTargetFromRenderTarget(i) != renderTargets[i] || manager->GetPlatformTargetFromDepthStencilTarget(i) != depthTargets[i]) {
                    return std::format("the platform target of {} isn't the manager's", i);
                }
            }
            return {};
        }

        Step cameraSingletons(Context& ctx)
        {
            auto wrong = checkSingletons(ctx);
            if (wrong.empty()) {
                wrong = checkRenderer(ctx);
            }
            return wrong.empty() ? Step::pass("the singletons are of their classes and agree") : Step::fail(wrong);
        }

        /**
         * What WorldPtToScreenPt3 says of a point the camera doesn't see: one behind gives true, at the place it would
         * have as far ahead; one in the camera's own plane gives false and leaves the outputs.
         */
        std::string checkBehind(Context& ctx, const RE::NiCamera& a_camera, const RE::NiPoint3& a_origin, const RE::NiPoint3& a_direction)
        {
            RE::NiPoint3 side{ a_direction.y, -a_direction.x, 0.0f };
            if (side.Length() < 0.01f) {
                side = { 1.0f, 0.0f, 0.0f };
            }
            side = side * (100.0f / side.Length());
            const auto pointAhead = a_origin + a_direction * 500.0f + side;
            const auto pointBehind = a_origin - a_direction * 500.0f + side;
            float x = 0.0f, y = 0.0f, z = 0.0f;
            float behindX = 0.0f, behindY = 0.0f, behindZ = 0.0f;
            const bool ahead = a_camera.WorldPtToScreenPt3(pointAhead, x, y, z);
            const bool behind = a_camera.WorldPtToScreenPt3(pointBehind, behindX, behindY, behindZ);
            ctx.note("off the middle, ahead / behind", std::format("{} {:.3f} {:.3f} / {} {:.3f} {:.3f}", ahead, x, y, behind, behindX, behindY));
            if (!ahead || isClose(x, 0.5f, 0.02f)) {
                return "the point ahead and beside isn't on the screen beside its middle";
            }
            if (!behind || !isClose(x, behindX, 0.01f) || !isClose(y, behindY, 0.01f)) {
                return "WorldPtToScreenPt3 doesn't give a point behind the camera the place of the one as far ahead";
            }
            const auto& row = a_camera.GetWorldToCam()[3];
            const auto depthOf = [&](const RE::NiPoint3& a_point) {
                return row[0] * a_point.x + row[1] * a_point.y + row[2] * a_point.z + row[3];
            };
            ctx.note("fourth row, ahead / behind", std::format("{:.0f} / {:.0f}", depthOf(pointAhead), depthOf(pointBehind)));
            if (!(depthOf(pointAhead) > 0.0f) || !(depthOf(pointBehind) < 0.0f)) {
                return "the sign of the fourth row doesn't tell what is behind";
            }
            float untouchedX = -7.0f, untouchedY = -7.0f, untouchedZ = -7.0f;
            if (a_camera.WorldPtToScreenPt3(a_origin + side, untouchedX, untouchedY, untouchedZ, 5.0f) || !isClose(untouchedX, -7.0f, 0.001f) ||
                !isClose(untouchedY, -7.0f, 0.001f) || !isClose(untouchedZ, -7.0f, 0.001f)) {
                return "WorldPtToScreenPt3 gives a point in the camera's plane a place";
            }
            return {};
        }

#ifndef ENABLE_FALLOUT_VR
        /**
         * getScreenPixel against the ray through the middle of the screen: a point ahead is in the middle, one ahead but to
         * the side beyond the edge, one behind has no pixel although WorldPtToScreenPt3 itself gives it one.
         */
        Step screenPixel(Context& ctx)
        {
            const auto screen = f4cf::render::screenSize();
            const f4cf::game::ScreenPixel middle{ .x = 0.5f * static_cast<float>(screen.width), .y = 0.5f * static_cast<float>(screen.height) };
            const auto ray = f4cf::game::getScreenRay(middle);
            const auto edge = f4cf::game::getScreenRay({ .x = static_cast<float>(screen.width), .y = middle.y });
            const auto camera = RE::Main::WorldRootCamera();
            if (!ray || !edge || !camera) {
                return Step::fail("no camera or no screen");
            }
            const auto& direction = ray->direction;
            ctx.note("looks along", std::format("{:.2f} {:.2f} {:.2f}", direction.x, direction.y, direction.z));
            const auto ahead = ray->origin + direction * 500.0f;
            const auto behind = ray->origin - direction * 500.0f;
            // from the middle to the right edge, one unit ahead
            const auto toEdge = edge->direction * (1.0f / edge->direction.Dot(direction)) - direction;
            const auto beside = ahead + toEdge * 1000.0f;

            const auto text = [](const std::optional<f4cf::game::ScreenPixel>& a_pixel) {
                return a_pixel ? std::format("{:.1f} {:.1f}", a_pixel->x, a_pixel->y) : std::string("none");
            };
            const auto pixelAhead = f4cf::game::getScreenPixel(ahead);
            const auto pixelBehind = f4cf::game::getScreenPixel(behind);
            const auto pixelBeside = f4cf::game::getScreenPixel(beside);
            float x = 0.0f, y = 0.0f, z = 0.0f;
            const bool engine = camera->WorldPtToScreenPt3(behind, x, y, z);
            ctx.note("screen", std::format("{} {}", screen.width, screen.height));
            ctx.note("ahead / behind / beside", std::format("{} / {} / {}", text(pixelAhead), text(pixelBehind), text(pixelBeside)));
            ctx.note("behind, from the engine", std::format("{} {:.3f} {:.3f}", engine, x, y));
            if (!pixelAhead || !isClose(pixelAhead->x, middle.x, 1.0f) || !isClose(pixelAhead->y, middle.y, 1.0f)) {
                return Step::fail("the point ahead isn't in the middle of the screen");
            }
            if (!engine) {
                return Step::fail("WorldPtToScreenPt3 refuses the point behind");
            }
            if (pixelBehind) {
                return Step::fail("getScreenPixel gives the point behind a pixel");
            }
            if (!pixelBeside || !(pixelBeside->x > static_cast<float>(screen.width))) {
                return Step::fail("the point beside the screen has no pixel to the right of it");
            }
            return Step::pass("ahead in the middle, beside it outside, behind nowhere");
        }
#endif

        Step frustumAndScreen(Context& ctx)
        {
            std::string why;
            auto camera = makeCamera(why);
            if (!camera) {
                return Step::fail(why);
            }
            const auto& frustum = camera->GetViewFrustum();
            if (!isClose(frustum.near, 10.0f, 0.01f) || !isClose(frustum.far, 10000.0f, 0.5f) || !isClose(frustum.right, 1.0f, 0.001f)) {
                return Step::fail(std::format("SetViewFrustum gave near {} far {} right {}", frustum.near, frustum.far, frustum.right));
            }
            RE::NiPoint3 origin, direction;
            camera->ViewPointToRay(0.0f, 0.0f, origin, direction);
            ctx.note("ray", std::format("from {:.0f} {:.0f} {:.0f} along {:.2f} {:.2f} {:.2f}", origin.x, origin.y, origin.z, direction.x, direction.y, direction.z));
            if (distanceOf(origin, camera->world.translate) > 1.0f || !isClose(direction.Length(), 1.0f, 0.01f)) {
                return Step::fail("ViewPointToRay doesn't start at the camera");
            }
            const auto front = origin + direction * 500.0f;
            const auto behind = origin - direction * 500.0f;
            float x = 0.0f, y = 0.0f, z = 0.0f;
            if (!camera->WorldPtToScreenPt3(front, x, y, z) || !isClose(x, 0.5f, 0.01f) || !isClose(y, 0.5f, 0.01f)) {
                return Step::fail(std::format("the point in front is at {} {} on the screen", x, y));
            }
            if (const auto wrongBehind = checkBehind(ctx, *camera, origin, direction); !wrongBehind.empty()) {
                return Step::fail(wrongBehind);
            }
            RE::NiBound bound;
            bound.center = front;
            bound.fRadius = 10.0f;
            if (!RE::NiCamera::BoundInFrustum(bound, camera.get()) || camera->PointInFrustum(behind, 10.0f)) {
                return Step::fail("BoundInFrustum takes the point in front out or the one behind in");
            }
            auto* process = RE::BSCullingProcess::Create();
            if (className(process) != "BSCullingProcess") {
                return Step::fail("BSCullingProcess::Create made a " + className(process));
            }
            process->camera = camera.get();
            process->SetFrustum(testFrustum());
            const auto& planes = process->planes;
            std::string wrong;
            if (planes.activePlanes != 0x3F || !isClose(process->frustum.far, 10000.0f, 0.5f)) {
                wrong = std::format("SetFrustum left active planes {:X}", planes.activePlanes);
            }
            for (std::uint32_t i = 0; i < 6 && wrong.empty(); ++i) {
                if (!(planes.cullingPlanes[i].Distance(front) > 0.0f)) {
                    wrong = std::format("the point in front is behind plane {}", i);
                }
            }
            const float nearSide = planes.GetPlane(RE::NiFrustumPlanes::Plane::kNearPlane).Distance(behind);
            ctx.note("behind, from the near plane", std::format("{:.0f}", nearSide));
            if (wrong.empty() && !(nearSide < 0.0f)) {
                wrong = "the point behind is in front of the near plane";
            }
            RE::NiBound away;
            away.center = behind;
            away.fRadius = 10.0f;
            if (wrong.empty() && (!process->TestBaseVisibility(bound) || process->TestBaseVisibility(away))) {
                wrong = "TestBaseVisibility takes the bound in front out or the one behind in";
            }
            RE::NiFrustumPlanes own{};
            own.Set(testFrustum(), camera->world);
            if (wrong.empty() && distanceOf(own.cullingPlanes[2].normal, planes.cullingPlanes[2].normal) > 0.001f) {
                wrong = "NiFrustumPlanes::Set gives another left plane than SetFrustum";
            }
            auto* sun = RE::Sky::GetSingleton()->sun;
            if (auto* accumulator = sun ? sun->sunAccumulator.get() : nullptr; wrong.empty() && accumulator) {
                const auto references = accumulator->refCount;
                process->SetAccumulator(accumulator);
                const bool held = process->accumulator.get() == accumulator && accumulator->refCount == references + 1;
                process->SetAccumulator(nullptr);
                if (!held || process->accumulator || accumulator->refCount != references) {
                    wrong = "SetAccumulator didn't hold the sun's accumulator and let go of it again";
                }
            }
            process->Destroy();
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            RE::BSShaderUtil::SetCameraFOV(camera.get(), 60.0f, 5000.0f, 20.0f);
            const auto& narrower = camera->GetViewFrustum();
            ctx.note("SetCameraFOV 60", std::format("{} {} {} {}, {} to {}", narrower.left, narrower.right, narrower.top, narrower.bottom, narrower.near, narrower.far));
            if (!isClose(narrower.near, 20.0f, 0.01f) || !isClose(narrower.far, 5000.0f, 0.5f)) {
                return Step::fail("SetCameraFOV didn't take the distances");
            }
            // FO4VR gives each view the headset's eye projection, which isn't symmetric, and leaves the angle aside
            const bool spans = narrower.left < 0.0f && narrower.right > 0.0f && narrower.bottom < 0.0f && narrower.top > 0.0f;
            if (!spans || (!REL::Module::IsVR() && (!(narrower.right < 1.0f) || !isClose(narrower.left, -narrower.right, 0.001f)))) {
                return Step::fail("SetCameraFOV made no frustum around the view's middle, or on flat no narrower symmetric one");
            }
            return Step::pass("the planes, the screen and the ray agree on what is in front and behind");
        }

        /**
         * The first object under a_root, a_root included, that a_wanted takes: breadth first over at most 50000 objects.
         */
        RE::NiAVObject* findUnder(RE::NiAVObject* a_root, const std::function<bool(RE::NiAVObject*)>& a_wanted, std::uint32_t& a_visited)
        {
            std::deque<RE::NiAVObject*> open{ a_root };
            for (a_visited = 0; !open.empty() && a_visited < 50000; ++a_visited) {
                auto* object = open.front();
                open.pop_front();
                if (a_wanted(object)) {
                    return object;
                }
                if (auto* node = netimmerse_cast<RE::NiNode*>(object)) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            open.push_back(child.get());
                        }
                    }
                }
            }
            return nullptr;
        }

        /**
         * The first multibound node under a_root whose multibound has a shape.
         */
        RE::BSMultiBoundNode* findMultiBound(RE::NiAVObject* a_root, std::uint32_t& a_visited)
        {
            const auto* found = findUnder(
                a_root,
                [](RE::NiAVObject* a_object) {
                    const auto* bounded = netimmerse_cast<RE::BSMultiBoundNode*>(a_object);
                    return bounded && bounded->GetMultiBound() && bounded->GetMultiBound()->shape;
                },
                a_visited);
            return const_cast<RE::BSMultiBoundNode*>(static_cast<const RE::BSMultiBoundNode*>(found));
        }

        Step cullingObjects(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            const auto* root = RE::Main::GetWorldRootNode();
            const auto* culler = root ? root->GetCullingProcess() : nullptr;
            const RE::BSShaderAccumulator* accumulator = culler ? static_cast<const RE::BSShaderAccumulator*>(culler->accumulator.get()) : nullptr;
            if (!accumulator && sky->sun) {
                accumulator = sky->sun->sunAccumulator.get();
            }
            ctx.note("accumulator", className(accumulator));
            if (accumulator) {
                if (className(accumulator) != "BSShaderAccumulator") {
                    return Step::fail("the accumulator is a " + className(accumulator));
                }
                const auto& eye = accumulator->GetEyePosition();
                ctx.note("render mode, eye",
                    std::format("{:X}, {:.0f} {:.0f} {:.0f}, scene {}",
                        std::to_underlying(accumulator->GetRenderMode()),
                        eye.x,
                        eye.y,
                        eye.z,
                        className(accumulator->GetActiveShadowSceneNode())));
                if (std::to_underlying(accumulator->GetRenderMode()) >= std::to_underlying(RE::BSShaderManager::etRenderMode::kTotal)) {
                    return Step::fail("the accumulator's render mode is no mode");
                }
            }
            ctx.note("sun, masser, secunda, stars", className(sky->sun) + ", " + className(sky->masser) + ", " + className(sky->secunda) + ", " + className(sky->stars));
            if ((sky->sun && className(sky->sun) != "Sun") || (sky->masser && className(sky->masser) != "Moon")) {
                return Step::fail("the sky's sun or moon is of another class");
            }
            auto* dome = sky->root.get();
            ctx.note("sky root", className(dome));
            if (className(dome) != "BSMultiBoundNode") {
                return Step::fail("the sky's root is no BSMultiBoundNode");
            }
            auto* bound = dome->GetMultiBound().get();
            auto* shape = bound ? bound->shape.get() : nullptr;
            ctx.note("its multibound", className(bound) + " with " + className(shape));
            if (dome->GetMultiBoundRoom() != nullptr) {
                return Step::fail("the sky's root says it is a room");
            }
            if (!shape) {
                std::uint32_t visited = 0;
                dome = findMultiBound(RE::Main::GetWorldRootNode(), visited);
                bound = dome ? dome->GetMultiBound().get() : nullptr;
                shape = bound ? bound->shape.get() : nullptr;
                ctx.note("the world's first multibound", std::format("{} after {} objects: {} with {}", className(dome), visited, className(bound), className(shape)));
                if (!shape) {
                    return Step::fail("no multibound with a shape in the sky or the world");
                }
                if (className(dome) != "BSMultiBoundNode" && className(dome) != "BSMultiBoundRoom") {
                    return Step::fail("the world's multibound node is a " + className(dome));
                }
            }
            using Type = RE::BSMultiBoundShape::BSMBShapeType;
            const auto type = shape->QType();
            const bool typeFits = (type == Type::kAABB && className(shape) == "BSMultiBoundAABB") || (type == Type::kOBB && className(shape) == "BSMultiBoundOBB") ||
                                  (type == Type::kSphere && className(shape) == "BSMultiBoundSphere");
            RE::NiBound around;
            shape->GetNiBound(around);
            ctx.note("shape",
                std::format("type {}, radius {}, bound {:.0f} at {:.0f} {:.0f} {:.0f}",
                    std::to_underlying(type),
                    shape->QMultiBoundRadius(),
                    around.fRadius,
                    around.center.x,
                    around.center.y,
                    around.center.z));
            if (!typeFits || !(around.fRadius > 0.0f) || !shape->GetPointWithin(around.center) || !dome->QPointWithin(around.center)) {
                return Step::fail("the shape's type, bound or its own center don't fit");
            }
            RE::NiBound speck;
            speck.center = around.center;
            speck.fRadius = 1.0f;
            if (shape->CheckBound(speck) == RE::BSMultiBoundShape::BSMBIntersectResult::kNone || dome->CheckBound(speck) == RE::BSMultiBoundShape::BSMBIntersectResult::kNone) {
                return Step::fail("a small bound at the shape's center isn't in it");
            }
            return Step::pass("the accumulator and the sky's multibound read right");
        }

        Step extraData(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
            node->SetName("REBenchExtraNode");
            if (node->GetName() != "REBenchExtraNode") {
                return Step::fail("NiObjectNET::SetName didn't name the node");
            }
            RE::NiPointer<RE::NiIntegerExtraData> integer{ new RE::NiIntegerExtraData("REBenchInt", 42) };
            RE::NiPointer<RE::NiFloatExtraData> number{ new RE::NiFloatExtraData("REBenchFloat", 2.5f) };
            RE::NiPointer<RE::NiBooleanExtraData> flag{ new RE::NiBooleanExtraData("REBenchBool", true) };
            RE::NiPointer<RE::NiColorExtraData> color{ new RE::NiColorExtraData() };
            RE::NiPointer<RE::NiStringExtraData> text{ new RE::NiStringExtraData("REBenchString", "value") };
            RE::NiPointer<RE::BSXFlags> bsx{ new RE::BSXFlags(RE::BSXFlags::Flag::kHavok) };
            color->SetValue(RE::NiColorA{ 0.25f, 0.5f, 0.75f, 1.0f });
            for (const RE::NiExtraData* made : { static_cast<RE::NiExtraData*>(integer.get()),
                     static_cast<RE::NiExtraData*>(number.get()),
                     static_cast<RE::NiExtraData*>(flag.get()),
                     static_cast<RE::NiExtraData*>(color.get()),
                     static_cast<RE::NiExtraData*>(text.get()),
                     static_cast<RE::NiExtraData*>(bsx.get()) }) {
                const auto name = className(made);
                if (!name.starts_with("Ni") && name != "BSXFlags") {
                    return Step::fail("an extra data has the vtable of " + name);
                }
            }
            if (className(bsx.get()) != "BSXFlags" || className(color.get()) != "NiColorExtraData") {
                return Step::fail("BSXFlags or NiColorExtraData has another class's vtable");
            }
            const bool added = node->AddExtraData(integer.get()) && node->AddExtraData("REBenchColor", color.get()) && node->InsertExtraData(number.get()) &&
                               node->AddExtraData(flag.get()) && node->AddExtraData(text.get()) && node->AddExtraData(bsx.get());
            ctx.note("count", std::to_string(node->GetExtraDataSize()));
            if (!added || node->GetExtraDataSize() != 6 || color->GetName() != "REBenchColor") {
                return Step::fail("adding the six didn't take them, or AddExtraData didn't name the color");
            }
            if (node->AddExtraData("REBenchOther", integer.get())) {
                return Step::fail("AddExtraData took an extra data that has another name");
            }
            auto* found = node->GetExtraData<RE::NiIntegerExtraData>("REBenchInt");
            if (found != integer.get() || found->GetValue() != 42 || !isClose(node->GetExtraData<RE::NiFloatExtraData>("REBenchFloat")->GetValue(), 2.5f, 0.0001f) ||
                !node->GetExtraData<RE::NiBooleanExtraData>("REBenchBool")->GetValue() || node->GetExtraData<RE::NiStringExtraData>("REBenchString")->GetValue() != "value") {
                return Step::fail("an extra data reads back otherwise by name");
            }
            if (RE::BSXFlags::Find(node.get()) != bsx.get() || !bsx->GetFlags().all(RE::BSXFlags::Flag::kHavok) || !isClose(color->GetValue().b, 0.75f, 0.0001f)) {
                return Step::fail("BSXFlags::Find or a value doesn't read back");
            }
            if (integer->refCount != 2 || !node->HasExtraData("REBenchString") || node->HasExtraData("REBenchNone")) {
                return Step::fail("the node holds no reference to what it has, or HasExtraData answers wrong");
            }
            const auto index = node->extra->FindIndex("REBenchFloat");
            ctx.note("index of the float", std::to_string(index));
            if (index < 0 || (*node->extra)[index] != number.get() || node->extra->FindIndex("REBenchNone") != -1) {
                return Step::fail("NiExtraDataContainer::FindIndex gives another place");
            }
            if (!node->RemoveExtraData("REBenchInt") || node->GetExtraData("REBenchInt") || integer->refCount != 1 || node->RemoveExtraData("REBenchInt")) {
                return Step::fail("RemoveExtraData didn't remove the integer once and let go of it");
            }
            if (!node->extra->RemoveExtra("REBenchBool") || node->GetExtraDataSize() != 4) {
                return Step::fail("NiExtraDataContainer::RemoveExtra didn't remove the bool");
            }
            RE::NiPointer<RE::NiFloatExtraData> later{ new RE::NiFloatExtraData("REBenchLater", 1.0f) };
            node->extra->Add(later.get());
            if (node->extra->FindExtra<RE::NiFloatExtraData>("REBenchLater") != later.get() || node->GetExtraDataSize() != 5) {
                return Step::fail("NiExtraDataContainer::Add didn't add one");
            }
            return Step::pass("six kinds added, found, read back and removed");
        }

        Step player3d(Context& ctx)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            if (!root) {
                return Step::fail("the player has no 3D");
            }
            auto* tree = RE::BSUtilities::GetFlattenedBoneTree(root);
            ctx.note("bone tree", className(tree));
            if (className(tree) != "BSFlattenedBoneTree") {
                return Step::fail("GetFlattenedBoneTree gave a " + className(tree));
            }
            const auto* flags = RE::BSXFlags::Find(root);
            ctx.note("BSX of the root", flags ? std::format("{:X}", flags->GetFlags().underlying()) : "none");
            if (flags && className(flags) != "BSXFlags") {
                return Step::fail("the root's BSX is a " + className(flags));
            }
            // the first object with a collision object, in the player's 3D or else in the world
            const auto hasCollision = [](RE::NiAVObject* a_object) {
                return a_object->collisionObject != nullptr;
            };
            std::uint32_t visited = 0;
            auto* collided = findUnder(root, hasCollision, visited);
            if (!collided) {
                collided = findUnder(RE::Main::GetWorldRootNode(), hasCollision, visited);
            }
            ctx.note("collision object", collided ? std::format("{} of {} after {} objects", className(collided->collisionObject.get()), className(collided), visited) : "none");
            if (!collided) {
                return Step::fail("no object with a collision object in the player's 3D or the world");
            }
            if (collided->collisionObject->GetSceneGraphObject() != collided) {
                return Step::fail("a collision object points at another object");
            }
            return Step::pass("the bone tree, the flags and the collision objects fit");
        }

        Step screenAndSky(Context& ctx)
        {
            auto* dof = RE::ImageSpaceModifierInstanceDOF::Trigger(500.0f, 100.0f, 0.5f, 0.5f, RE::ImageSpaceModifierInstanceDOF::DepthOfFieldMode::kFrontBack, 1.0f, 10.0f);
            ctx.note("depth of field", className(dof));
            if (className(dof) != "ImageSpaceModifierInstanceDOF") {
                return Step::fail("Trigger gave a " + className(dof));
            }
            dof->Stop();
            ctx.note("its flags after Stop", std::format("{:X}", dof->flags));
            if (!(dof->flags & std::to_underlying(RE::ImageSpaceModifierInstance::FLAGS::kStopped))) {
                return Step::fail("Stop didn't mark it stopped");
            }
            RE::ScreenSplatter::Update();
            RE::ScreenSplatter::Clear();
            auto* root = RE::Main::GetWorldRootNode();
            const float fov = root->GetCurrentFOV();
            RE::Main::GetSingleton()->SetCameraFOV(fov + 5.0f);
            ctx.note("field of view", std::format("{} set to {} reads {}", fov, fov + 5.0f, root->GetCurrentFOV()));
            const bool tookFov = isClose(root->GetCurrentFOV(), fov + 5.0f, 0.01f);
            RE::Main::GetSingleton()->SetCameraFOV(fov);
            if (!tookFov && !REL::Module::IsVR()) {
                return Step::fail("Main::SetCameraFOV didn't change the scene graph's field of view");
            }
            auto* sky = RE::Sky::GetSingleton();
            const auto mode = sky->mode.get();
            sky->SetMode(mode);
            if (sky->mode.get() != mode) {
                return Step::fail("SetMode to the sky's own mode changed it");
            }
            if (auto* moon = sky->masser ? sky->masser : sky->secunda) {
                RE::NiPointer<RE::NiNode> moonRoot{ new RE::NiNode(0) };
                moon->Init(moonRoot.get());
                ctx.note("moon", className(moon->moonBaseNode.get()) + " under " + className(moonRoot.get()));
                if (className(moon->moonBaseNode.get()) != "NiBillboardNode" || !moon->root || moon->moonBaseNode->parent != moon->root.get() ||
                    moon->root->parent != moonRoot.get()) {
                    return Step::fail("Moon::Init made no root under the node it got with a billboard under it");
                }
            }
            auto* player3D = RE::PlayerCharacter::GetSingleton()->Get3D();
            RE::BSTempEffectWeaponBlood::ClearEffectForWeapon(player3D);
            RE::BSShaderUtil::SetMaterialAlpha(player3D, 1.0f, false);
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            auto* renderer = reinterpret_cast<RE::BSGraphics::Renderer*>(reinterpret_cast<std::uintptr_t>(data) - offsetof(RE::BSGraphics::Renderer, data));
            const auto* lock = reinterpret_cast<const REX::W32::CRITICAL_SECTION*>(reinterpret_cast<std::uintptr_t>(renderer) + (REL::Module::IsVR() ? 0x30C8 : 0x2590));
            renderer->Lock();
            const auto owner = reinterpret_cast<std::uintptr_t>(lock->owningThread);
            renderer->Unlock();
            ctx.note("renderer lock owner", std::format("{:X}, this thread {:X}", owner, REX::W32::GetCurrentThreadId()));
            if (owner != REX::W32::GetCurrentThreadId()) {
                return Step::fail("Renderer::Lock didn't take the renderer's lock for this thread");
            }
            return Step::pass("each call took effect where it shows");
        }

        /**
         * SetStencilBit on two zeroed displacements of the probe's own: with no geometry it only hands out the next of
         * the six stencil bits, so each run takes up to two of them for the rest of the session.
         */
        std::string checkStencilBit(Context& ctx)
        {
            alignas(RE::TESWaterDisplacement) std::array<std::byte, sizeof(RE::TESWaterDisplacement)> firstBytes{};
            alignas(RE::TESWaterDisplacement) std::array<std::byte, sizeof(RE::TESWaterDisplacement)> secondBytes{};
            auto* first = reinterpret_cast<RE::TESWaterDisplacement*>(firstBytes.data());
            auto* second = reinterpret_cast<RE::TESWaterDisplacement*>(secondBytes.data());
            const auto bit = first->SetStencilBit();
            const auto again = first->SetStencilBit();
            const auto next = second->SetStencilBit();
            ctx.note("stencil bits", std::format("{}, again {}, the next water {}", bit, again, next));
            if (bit != first->stencilBits || again != bit || next != second->stencilBits) {
                return "SetStencilBit returned another than the water's stencilBits, or gave a water a second bit";
            }
            const auto expected = bit == 0 || bit >= 6 ? 0u : bit + 1;
            if (bit > 6 || next != expected) {
                return std::format("SetStencilBit gave {} after {}, not the next bit", next, bit);
            }
            return {};
        }

        /**
         * RecomputeQuickCullData into a terrain manager of the probe's own, from a camera where the world's is: the
         * view seen from above is symmetric about the camera's direction and wider far than near. In an exterior the
         * world's manager, which the engine computes from the world camera, must have the same view.
         */
        std::string checkQuickCull(Context& ctx)
        {
            std::string why;
            auto camera = makeCamera(why);
            if (!camera) {
                return why;
            }
            auto own = std::make_unique<RE::BGSTerrainManager>();
            own->RecomputeQuickCullData(camera.get());
            const auto& cull = own->cullData;
            const RE::NiPoint2 at{ camera->world.translate.x, camera->world.translate.y };
            const auto length = [](const RE::NiPoint2& a_point) {
                return std::hypot(a_point.x, a_point.y);
            };
            const auto away = [&](const RE::NiPoint2& a_point) {
                return length(a_point - at);
            };
            ctx.note("from the camera: near left, near right, far left, far right",
                std::format("{:.0f} {:.0f} {:.0f} {:.0f}", away(cull.frustNearLeft), away(cull.frustNearRight), away(cull.frustFarLeft), away(cull.frustFarRight)));
            const float tolerance = 0.01f * away(cull.frustFarLeft) + 1.0f;
            if (!isClose(away(cull.frustNearLeft), away(cull.frustNearRight), tolerance) || !isClose(away(cull.frustFarLeft), away(cull.frustFarRight), tolerance) ||
                !(away(cull.frustFarLeft) > away(cull.frustNearLeft) + 100.0f)) {
                return "the quick cull view isn't symmetric, or no wider far than near";
            }
            RE::NiPoint3 origin, direction;
            camera->ViewPointToRay(0.0f, 0.0f, origin, direction);
            const RE::NiPoint2 flat{ direction.x, direction.y };
            const auto farMiddle = (cull.frustFarLeft + cull.frustFarRight) * 0.5f - at;
            ctx.note("far middle, view direction", std::format("{:.2f} {:.2f}, {:.2f} {:.2f}", farMiddle.x / length(farMiddle), farMiddle.y / length(farMiddle), flat.x, flat.y));
            if (length(flat) > 0.5f && !(farMiddle.x * flat.x + farMiddle.y * flat.y > 0.99f * length(farMiddle) * length(flat))) {
                return "the far edge of the quick cull view isn't where the camera looks";
            }
            const auto* worldSpace = RE::PlayerCharacter::GetSingleton()->GetWorldSpace();
            const auto* terrain = worldSpace ? worldSpace->terrainManager : nullptr;
            ctx.note("the world's terrain manager", terrain ? std::format("{:08X}", worldSpace->GetFormID()) : "none");
            if (!terrain) {
                return {};
            }
            auto fromWorld = std::make_unique<RE::BGSTerrainManager>();
            fromWorld->RecomputeQuickCullData(RE::Main::WorldRootCamera());
            float largest = 0.0f;
            const RE::NiPoint2* const ours[] = { &fromWorld->cullData.frustNearLeft,
                &fromWorld->cullData.frustFarLeft,
                &fromWorld->cullData.frustNearRight,
                &fromWorld->cullData.frustFarRight };
            const RE::NiPoint2* const engine[] = { &terrain->cullData.frustNearLeft,
                &terrain->cullData.frustFarLeft,
                &terrain->cullData.frustNearRight,
                &terrain->cullData.frustFarRight };
            for (std::size_t i = 0; i < 4; ++i) {
                largest = (std::max)(largest, length(*ours[i] - *engine[i]));
            }
            ctx.note("largest distance from the engine's", std::format("{:.1f} (far edge {:.0f} away)", largest, away(terrain->cullData.frustFarLeft)));
            if (largest > 0.05f * away(terrain->cullData.frustFarLeft) + 50.0f) {
                return "the world camera's quick cull view isn't the one the engine keeps";
            }
            return {};
        }

        Step terrainAndWater(Context& ctx)
        {
            auto wrong = checkStencilBit(ctx);
            if (wrong.empty()) {
                wrong = checkQuickCull(ctx);
            }
            return wrong.empty() ? Step::pass("the stencil bits count up and the quick cull view fits the camera") : Step::fail(wrong);
        }
    }

    // The singletons of the renderer and the world's camera, each by its class, and what they give against each other.
    REBENCH_PROBE("S14", "camera-singletons", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "the world's scene graph, its camera and culler, the LOD roots, the player's camera, the shader state, the resource manager and the render targets fit each "
                "other and their classes",
        },
        [](Context& ctx) -> Step {
            return cameraSingletons(ctx);
        });

    // A camera and a culling process of the probe's own, where the world's camera is: the planes SetFrustum computes have
    // what is in front inside and what is behind outside, and the camera's own functions agree on both points.
    REBENCH_PROBE("S14", "frustum-and-screen", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "an own camera's frustum, the planes of an own culling process, BoundInFrustum, WorldPtToScreenPt3, ViewPointToRay and SetCameraFOV agree on a point in "
                           "front of the camera and one behind it",
        },
        [](Context& ctx) -> Step {
            return frustumAndScreen(ctx);
        });

#ifndef ENABLE_FALLOUT_VR
    // The framework's getScreenPixel, which has to leave out what is behind the camera: the engine doesn't.
    REBENCH_PROBE("S14", "screen-pixel", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the framework's getScreenPixel of three points around the ray through the middle of the screen: ahead, behind, and ahead beyond the edge",
        },
        [](Context& ctx) -> Step {
            return screenPixel(ctx);
        });
#endif

    // The world culler's accumulator, the sky's root and its multibound shape, read where the game has them.
    REBENCH_PROBE("S14", "culling-objects", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "the sun's and the culler's accumulators are BSShaderAccumulators looking from near the camera; the sky's root is a multibound node whose shape answers "
                           "for its own center",
        },
        [](Context& ctx) -> Step {
            return cullingObjects(ctx);
        });

    // Extra data on a node of the probe's own: each typed kind made, added, found by name and class, read back and removed.
    REBENCH_PROBE("S14", "extra-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "integer, float, bool, color, string and BSX extra data on an own node: added three ways, found, counted, read back and removed; the node renamed",
        },
        [](Context& ctx) -> Step {
            return extraData(ctx);
        });

    // The player's 3D: its flat bone tree, its BSX flags and the collision object of a node with one.
    REBENCH_PROBE("S14", "player-3d", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSUtilities::GetFlattenedBoneTree finds the player's bone tree, BSXFlags::Find the root's flags, and a collision object points back at its node",
        },
        [](Context& ctx) -> Step {
            return player3d(ctx);
        });

    // What changes the game's screen and sky: depth of field and blood on the screen, the world's field of view, the
    // sky's mode and its moon, a material's alpha, and the renderer's lock. All of it is left as the probe ends.
    REBENCH_PROBE("S14", "screen-and-sky", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description =
                "a depth of field effect triggered and stopped, the screen's blood cleared and updated, the world's field of view set, the sky set to its mode, its moon "
                "remade on an own node, an alpha set, a weapon's blood cleared, and the renderer locked by this thread",
        },
        [](Context& ctx) -> Step {
            return screenAndSky(ctx);
        });

    // The water's stencil bit and the terrain's quick cull view, on objects of the probe's own; in an exterior also
    // against the view the engine keeps for the worldspace.
    REBENCH_PROBE("S14", "terrain-and-water", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "SetStencilBit hands two own water displacements the next stencil bits; RecomputeQuickCullData gives an own camera a symmetric view from above and, "
                           "in an exterior, the world camera the view the worldspace's terrain manager has",
        },
        [](Context& ctx) -> Step {
            return terrainAndWater(ctx);
        });
}
