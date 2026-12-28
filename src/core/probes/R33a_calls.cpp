// Round 33a (R33a): the round's functions, called on the probe's own values and objects, and its globals, read beside what else says
// the same.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "R28_common.h"

#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSMTAManager.h"
#include "RE/Bethesda/BSProceduralGeometry.h"
#include "RE/Bethesda/BSResource/Location.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSSystemFileStreamer.h"
#include "RE/Bethesda/BSUtilities.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/DrawWorld.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/ViewCaster.h"
#include "RE/Bethesda/bhkStream.h"
#include "RE/Havok/hclWorld.h"
#include "RE/Havok/hkSerializeUtil.h"
#include "RE/NetImmerse/NiCloningProcess.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R31_common.h"

namespace re_bench::probe::r33a_calls
{
    namespace
    {
        using d_common::className;
        using d_common::firstOf;
        using r28::isNear;
        using Why = std::optional<std::string>;

        bool isAt(const RE::NiPoint3& a_left, const RE::NiPoint3& a_right, const float a_epsilon = 0.01F)
        {
            return isNear(a_left.x, a_right.x, a_epsilon) && isNear(a_left.y, a_right.y, a_epsilon) && isNear(a_left.z, a_right.z, a_epsilon);
        }

        std::string text(const RE::NiPoint3& a_point)
        {
            return std::format("{:.2f} {:.2f} {:.2f}", a_point.x, a_point.y, a_point.z);
        }

        /**
         * Memory for one object of the engine's that its own constructor fills: every byte is 0xCD before.
         */
        template <class T>
        struct Raw
        {
            Raw()
            {
                std::memset(memory.data(), 0xCD, memory.size());
            }

            T* get()
            {
                return reinterpret_cast<T*>(memory.data());
            }

            alignas(16) std::array<std::byte, sizeof(T)> memory;
        };

        /**
         * Calls a_visit for a_object and everything below it, until it answers true.
         */
        bool walk(RE::NiAVObject* a_object, const std::function<bool(RE::NiAVObject&)>& a_visit)
        {
            if (!a_object) {
                return false;
            }
            if (a_visit(*a_object)) {
                return true;
            }
            if (auto* node = a_object->IsNode()) {
                for (const auto& child : node->GetRuntimeData().children) {
                    if (walk(child.get(), a_visit)) {
                        return true;
                    }
                }
            }
            return false;
        }

        // ---- pairs that are put back in the same step

        Why threadEvent(Context& ctx)
        {
            RE::BSEventFlag own;
            auto* before = RE::BSSystemFileStreamer::SetThreadEventFlag(&own);
            const auto* mine = RE::BSSystemFileStreamer::SetThreadEventFlag(before);
            ctx.note("BSSystemFileStreamer::SetThreadEventFlag", std::format("the thread had {:p}", static_cast<const void*>(before)));
            return mine == &own && before != &own ? std::nullopt : Why("SetThreadEventFlag doesn't give back the event it was handed");
        }

        Why saveLayout(Context& ctx)
        {
            using Layout = RE::bhkStream::SaveBinaryLayout;
            const auto before = RE::bhkStream::GetSaveTargetLayout();
            RE::bhkStream::SetSaveTargetLayout(Layout::k64BitReusePad);
            const auto turned = RE::bhkStream::GetSaveTargetLayout();
            RE::bhkStream::SetSaveTargetLayout(before);
            const auto back = RE::bhkStream::GetSaveTargetLayout();
            ctx.note("bhkStream::GetSaveTargetLayout, SetSaveTargetLayout", std::format("{}", static_cast<std::uint32_t>(before)));
            return before == Layout::k64Bit && turned == Layout::k64BitReusePad && back == before ? std::nullopt : Why("the save layout isn't the one that was set");
        }

        // ---- curves and tubes

        /**
         * A curve of samples only: the place half way to the second of three lies between the first two.
         */
        Why bezier(Context& ctx)
        {
            Raw<RE::BSBezierCurve> memory;
            auto* curve = memory.get()->ctor();
            const bool empty = curve == memory.get() && curve->points.empty() && curve->samples.empty() && curve->QApproximateLength() == 0.0F;
            if (!empty) {
                return "BSBezierCurve::ctor makes no empty curve";
            }
            curve->samples.push_back({ .position = { 0.0F, 0.0F, 0.0F }, .approximateDistance = 0.0F });
            curve->samples.push_back({ .position = { 10.0F, 0.0F, 0.0F }, .approximateDistance = 10.0F });
            curve->samples.push_back({ .position = { 10.0F, 0.0F, 30.0F }, .approximateDistance = 40.0F });
            const float length = curve->QApproximateLength();
            RE::NiPoint3 early, late;
            curve->GetPositionAtDistance(5.0F, early);
            curve->GetPositionAtDistance(25.0F, late);
            std::destroy_at(curve);
            ctx.note("BSBezierCurve", std::format("{} long, at 5: {}, at 25: {}", length, text(early), text(late)));
            return isNear(length, 40.0F) && isAt(early, { 5.0F, 0.0F, 0.0F }) && isAt(late, { 10.0F, 0.0F, 15.0F }) ? std::nullopt : Why("the curve's length or places are wrong");
        }

        /**
         * A tube below a node of the probe's own: the middle hangs lower the more slack there is, and the node has one shape after it.
         */
        Why tube(Context& ctx)
        {
            namespace Spline = RE::BSProceduralGeometry::BendableSpline;
            Spline::GenerationParams params;
            params.start = { 0.0F, 0.0F, 0.0F };
            params.end = { 200.0F, 0.0F, 100.0F };
            RE::NiPoint3 taut, slack;
            Spline::GetMidpoint(params, taut);
            params.slack = 0.2F;
            Spline::GetMidpoint(params, slack);
            ctx.note("BendableSpline::GetMidpoint", std::format("{}, with slack {}", text(taut), text(slack)));
            if (!isAt(taut, { 100.0F, 0.0F, 50.0F }) || !isNear(slack.x, 100.0F, 0.01F) || slack.z >= 50.0F) {
                return "GetMidpoint gives no middle, or slack doesn't lower it";
            }
            const RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(1) };
            const RE::NiPointer<RE::NiNode> same{ RE::NiNode::Create(1) };
            Spline::CreateInstance(node.get(), params, nullptr, false, false);
            params.end = params.start;
            Spline::CreateInstance(same.get(), params, nullptr, false, false);
            std::string made;
            int shapes = 0;
            walk(node.get(), [&](RE::NiAVObject& a_object) {
                if (r31_common::isA(&a_object, "BSTriShape")) {
                    made = className(&a_object);
                    ++shapes;
                }
                return false;
            });
            const bool none = !walk(same.get(), [](RE::NiAVObject& a_object) {
                return r31_common::isA(&a_object, "BSTriShape");
            });
            ctx.note("BendableSpline::CreateInstance", std::format("{} shape, a {}", shapes, made));
            return shapes == 1 && none ? std::nullopt : Why(std::format("CreateInstance made {} shapes{}", shapes, none ? "" : ", and one for a tube without length"));
        }

        /**
         * Every wire of the loaded cells: its parameters are its base form's.
         */
        Why wires(Context& ctx)
        {
            int seen = 0;
            Why wrong;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectCELL>()) {
                if (!form || !form->IsAttached()) {
                    continue;
                }
                form->ForEachReference([&](RE::TESObjectREFR* a_ref) {
                    const auto* base = a_ref ? a_ref->GetObjectReference() : nullptr;
                    const auto* wire = base ? base->As<RE::BGSBendableSpline>() : nullptr;
                    if (wire) {
                        RE::BSProceduralGeometry::BendableSpline::GenerationParams params;
                        a_ref->GetSplineGenerationParams(params);
                        ++seen;
                        const auto& data = wire->data;
                        if (params.slices != data.numSlices || !isNear(params.numTiles, data.numTiles) || !isNear(params.color.r, data.color.r) ||
                            !isNear(params.windSensibility, data.windSensibility) || !isNear(params.flexibility, data.flexibility) || params.thickness <= 0.0F) {
                            wrong = std::format("the wire {:08X} has {} slices, {} tiles, its form {}, {}",
                                a_ref->GetFormID(),
                                params.slices,
                                params.numTiles,
                                data.numSlices,
                                data.numTiles);
                        }
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            ctx.note("TESObjectREFR::GetSplineGenerationParams", seen ? std::format("{} wires", seen) : "0 calls: no wire in the loaded cells");
            return wrong;
        }

        // ---- cameras

        /**
         * A camera 100 above a level plane, seen in it: 100 below, and its look mirrored.
         */
        Why mirror(Context& ctx)
        {
            const RE::NiPointer<RE::NiCamera> camera{ RE::NiCamera::Create() };
            const RE::NiPointer<RE::NiCamera> seen{ RE::NiCamera::Create() };
            camera->local.translate = { 30.0F, 40.0F, 150.0F };
            RE::NiUpdateData update;
            camera->Update(update);
            const RE::NiPlane plane(RE::NiPoint3{ 0.0F, 0.0F, 1.0F }, 50.0F);
            RE::BSUtilities::ReflectCamera(*camera, plane, *seen);
            ctx.note("BSUtilities::ReflectCamera", text(seen->world.translate));
#ifdef ENABLE_FALLOUT_VR
            // a frustum for each eye
            const auto& from = *camera->viewFrustum;
            const auto& to = *seen->viewFrustum;
#else
            const auto& from = camera->viewFrustum;
            const auto& to = seen->viewFrustum;
#endif
            return isAt(seen->world.translate, { 30.0F, 40.0F, -50.0F }) && isNear(from.left, to.left) && isNear(from.top, to.top)
                       ? std::nullopt
                       : Why("the mirrored camera is at " + text(seen->world.translate));
        }

        Why cameraState(Context& ctx)
        {
            const auto* camera = RE::Main::WorldRootCamera();
            if (!camera) {
                return "the world has no camera";
            }
            const auto data = std::make_unique<RE::BSGraphics::CameraStateData>();
            RE::BSGraphics::State::GetSingleton()->BuildCameraStateData(*data, *camera, false);
#ifdef ENABLE_FALLOUT_VR
            const auto& at = data->posAdjust[0];
            const auto& view = data->camViewData[0];
            // an eye is beside the camera
            constexpr float CLOSE = 20.0F;
#else
            const auto& at = data->posAdjust;
            const auto& view = data->camViewData;
            constexpr float CLOSE = 0.01F;
#endif
            const auto direction = reinterpret_cast<const float*>(&view.viewDir);
            const auto& axis = camera->world.rotate[0];
            ctx.note("State::BuildCameraStateData", std::format("at {}, the camera at {}", text(at), text(camera->world.translate)));
            const bool looks = direction[0] * axis.x + direction[1] * axis.y + direction[2] * axis.z > 0.99F;
            return data->referenceCamera == camera && !data->useJitter && isAt(at, camera->world.translate, CLOSE) && looks ? std::nullopt : Why("the data isn't the camera's");
        }

        // ---- shapes and the player's graph

        /**
         * The first index of a level is behind the triangles of all the levels before it.
         */
        Why lodStart(Context& ctx)
        {
            RE::BSMeshLODTriShape* shape = nullptr;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                if (r31_common::isA(&a_object, "BSMeshLODTriShape")) {
                    shape = static_cast<RE::BSMeshLODTriShape*>(&a_object);
                }
                return shape != nullptr;
            });
            if (!shape) {
                ctx.note("BSMeshLODTriShape::GetStartIndex", "0 calls: no such shape in the loaded cells");
                return std::nullopt;
            }
            std::uint32_t before = 0;
            for (std::uint32_t level = 0; level < 3; ++level) {
                const auto start = shape->GetStartIndex(0x80 | level);
                if (start != before * 3) {
                    return std::format("level {} starts at {}, with {} triangles before it", level, start, before);
                }
                before += shape->GetNumPrimitivesAtLodMode(0x80 | level);
            }
            ctx.note("BSMeshLODTriShape::GetStartIndex", std::format("{} triangles in 3 levels", before));
            return shape->GetStartIndex(2) == 0 ? std::nullopt : Why("GetStartIndex gives a start for a mode of whole levels");
        }

        /**
         * The graph's own getters beside the player's, for a variable of each type.
         */
        Why graphGetters(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!player->GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty()) {
                return "the player has no animation graph";
            }
            const auto& graph = *manager->graph[manager->activeGraph < manager->graph.size() ? manager->activeGraph : 0];
            int judged = 0;
            const auto compare = [&]<class T>(const std::initializer_list<const char*> a_names,
                                     const std::string_view a_type,
                                     bool (RE::IAnimationGraphManagerHolder::*a_player)(const RE::BSFixedString&, T&) const) {
                for (const char* name : a_names) {
                    T theirs{}, mine{};
                    if ((player->*a_player)(name, theirs) && graph.GetVariableImpl(name, mine)) {
                        ctx.note(std::format("BShkbAnimationGraph::GetVariableImpl({})", a_type), std::format("{}: {}, the player says {}", name, mine, theirs));
                        ++judged;
                        return std::abs(static_cast<float>(mine) - static_cast<float>(theirs)) < 0.001F;
                    }
                }
                return true;
            };
            using Holder = RE::IAnimationGraphManagerHolder;
            const bool same = compare.operator()<float>({ "Speed", "Direction", "TurnDelta", "speedWalk" }, "float", &Holder::GetGraphVariableImplFloat) &&
                              compare.operator()<std::int32_t>({ "iState", "iSyncIdleLocomotion", "iSyncTurnState", "iIsPlayer" }, "int", &Holder::GetGraphVariableImplInt) &&
                              compare.operator()<bool>({ "bAllowRotation", "IsPlayer", "bIsPlayer", "bEquipOk", "IsFirstPerson" }, "bool", &Holder::GetGraphVariableImplBool);
            if (!same) {
                return "the graph says another value than the player";
            }
            float none = 0.0F;
            if (graph.GetVariableImpl("noSuchVariableOfTheBench", none)) {
                return "GetVariableImpl finds a name the graph hasn't got";
            }
            return judged == 3 ? std::nullopt : Why(std::format("the player's graph had a variable of only {} of the 3 types", judged));
        }

        // ---- constructors

        /**
         * Two constructors 1.10.984 and later have inlined.
         */
        Why inlinedConstructors(Context& ctx)
        {
            const REL::Relocation<std::uintptr_t> there{ REL::VariantID(697499, 0, 0x19CE60) };
            if (!there.address()) {
                return std::nullopt;
            }
            Raw<RE::BSResource::LooseFileLocation> memory;
            auto* location = memory.get()->ctor("Data\\F4SE\\REBench\\");
            const std::string name = location->DoGetName();
            const auto packet = location->DoGetMinimumAsyncPacketSize();
            const auto type = className(location);
            const bool same = location->directory == RE::BSFixedString(name.c_str()) && location->minimumAsyncPacketSize == packet && !location->asyncStreams && !location->mounted;
            std::destroy_at(&location->directory);
            ctx.note("LooseFileLocation::ctor", std::format("a {} for {}", type, name));
            if (!type.contains("LooseFileLocation") || name != "Data\\F4SE\\REBench\\" || !same) {
                return "LooseFileLocation::ctor makes another object";
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::ViewCasterData data{};
            data.activatePickRef = player->GetHandle();
            Raw<RE::ViewCasterUpdateData> updateMemory;
            const auto* update = updateMemory.get()->ctor(data);
            RE::ViewCasterData nothing{};
            Raw<RE::ViewCasterUpdateData> emptyMemory;
            const auto* empty = emptyMemory.get()->ctor(nothing);
            ctx.note("ViewCasterUpdateData::ctor", std::format("life state {}, the player's {}", update->actorLifeState, static_cast<std::uint32_t>(player->lifeState)));
            const bool right =
                update->data.activatePickRef == data.activatePickRef && update->hasActorLifeState && update->actorLifeState == static_cast<std::uint32_t>(player->lifeState);
            return right && !empty->hasActorLifeState && !empty->playerShouldActivate ? std::nullopt : Why("ViewCasterUpdateData::ctor doesn't work out the reference's state");
        }

        Why clothWorld(Context& ctx)
        {
            if (!r28::hasHavokHeap()) {
                ctx.note("hclWorld::ctor", "not judged: no Havok heap on this thread");
                return std::nullopt;
            }
            Raw<RE::hclWorld> memory;
            const RE::hclWorld::Options options{ .onTheFlyNotifications = true };
            auto* world = memory.get()->ctor(options);
            const auto type = className(world);
            const bool right = type == "hclWorld" && world->onTheFlyNotifications && world->clothInstances.size() == 0 && world->listeners.size() == 0;
            const auto one = world->calcStepBufferSize(1);
            const auto four = world->calcStepBufferSize(4);
            // the destructor without the delete
            r28::callSlot<void*>(world, 0, 0U);
            ctx.note("hclWorld::ctor", std::format("a {}, a step needs {} bytes", type, one));
            return right && one >= 0 && one <= four ? std::nullopt : Why("hclWorld::ctor makes a " + type);
        }

        // ---- a packfile

        class MemoryWriter : public RE::hkStreamWriter
        {
        public:
            HK_HEAP_REDEFINE_NEW()

            RE::hkBool IsOk() const override
            {
                return true;
            }

            std::int32_t Write(const void* a_buffer, const std::int32_t a_bytes) override
            {
                const auto end = _at + static_cast<std::size_t>(a_bytes);
                bytes.resize((std::max)(bytes.size(), end));
                std::memcpy(bytes.data() + _at, a_buffer, static_cast<std::size_t>(a_bytes));
                _at = end;
                return a_bytes;
            }

            // the packfile's header is written again at the end, so a writer that can't go back is refused
            RE::hkBool SeekTellSupported() const override
            {
                return true;
            }

            RE::hkResult Seek(const std::int32_t a_offset, const SeekWhence a_whence) override
            {
                const auto from = a_whence == SeekWhence::kSet ? 0 : a_whence == SeekWhence::kCur ? _at : bytes.size();
                _at = from + a_offset;
                return { RE::hkResultEnum::kSuccess };
            }

            std::int32_t Tell() const override
            {
                return static_cast<std::int32_t>(_at);
            }

            std::vector<char> bytes;

        private:
            std::size_t _at = 0;
        };

        /**
         * A motor of the probe's own, written for this game's layout and for one with pointers of 4 bytes: the header says which, and the
         * game's own loader reads the first.
         */
        Why packfile(Context& ctx)
        {
            constexpr auto CLASS = "hkpPositionConstraintMotor";
            const auto* names = RE::hkDefaultClassNameRegistry::GetSingleton();
            const auto* type = names ? names->GetClassByName(CLASS) : nullptr;
            if (!type || !r28::hasHavokHeap()) {
                ctx.note("hkSerializeUtil::SavePackfile", "not judged: no Havok heap on this thread, or no class for a motor");
                return std::nullopt;
            }
            RE::hkPackfileWriter::Options options{};
            options.bytesInPointer = 8;
            options.littleEndian = 1;
            options.emptyBaseClass = 1;
            auto* motor = RE::hkpPositionConstraintMotor::Create(123.0F);
            const auto own = RE::hkMakeReferenced<MemoryWriter>();
            const auto narrow = RE::hkMakeReferenced<MemoryWriter>();
            const auto saved = RE::hkSerializeUtil::SavePackfile(motor, *type, own.get(), options);
            options.bytesInPointer = 4;
            const auto savedNarrow = RE::hkSerializeUtil::SavePackfile(motor, *type, narrow.get(), options);
            motor->RemoveReference();
            // the layout's four bytes follow two of magic, the user tag and the version
            constexpr std::size_t POINTER_BYTES = 0x10;
            if (saved != RE::hkResultEnum::kSuccess || savedNarrow != RE::hkResultEnum::kSuccess || own->bytes.size() <= POINTER_BYTES || narrow->bytes.size() <= POINTER_BYTES) {
                return "SavePackfile writes nothing";
            }
            RE::hkSerializeUtil::ErrorDetails error;
            auto* resource = RE::hkSerializeUtil::LoadOnHeap(own->bytes.data(), static_cast<std::int32_t>(own->bytes.size()), &error);
            const auto* loaded =
                resource ? static_cast<const RE::hkpPositionConstraintMotor*>(resource->GetContentsPointer(CLASS, RE::hkTypeInfoRegistry::GetSingleton())) : nullptr;
            const bool right = loaded && isNear(loaded->maxForce, 123.0F);
            if (resource) {
                resource->RemoveReference();
            }
            ctx.note("hkSerializeUtil::SavePackfile",
                std::format("{} bytes with pointers of {}, {} with {}", own->bytes.size(), own->bytes[POINTER_BYTES], narrow->bytes.size(), narrow->bytes[POINTER_BYTES]));
            return right && own->bytes[POINTER_BYTES] == 8 && narrow->bytes[POINTER_BYTES] == 4 ? std::nullopt : Why("the packfile isn't the motor's");
        }

        // ---- globals

        /**
         * That a_node is a node somewhere below the world's root.
         */
        Why underWorld(Context& ctx, const std::string_view a_name, const RE::NiNode* a_node)
        {
            const auto type = className(a_node);
            const RE::NiAVObject* top = a_node;
            const auto* root = static_cast<const RE::NiAVObject*>(RE::Main::GetWorldRootNode());
            while (top && top != root) {
                top = top->parent;
            }
            ctx.note(std::string(a_name), std::format("a {} named {}", type, a_node ? a_node->name.c_str() : ""));
            return top && r31_common::isA(a_node, "NiNode") ? std::nullopt : Why(std::format("{} is a {}, not below the world's root", a_name, type));
        }

        Why globals(Context& ctx)
        {
            const auto copy = RE::NiCloningProcess::GetDefaultCopyType();
            const auto append = RE::NiCloningProcess::GetDefaultAppendChar();
            ctx.note("NiCloningProcess::GetDefaultCopyType", std::format("{}", static_cast<int>(copy)));
            ctx.note("NiCloningProcess::GetDefaultAppendChar", std::format("{:#x}", append));
            if (copy != RE::NiCloningProcess::CopyType::kCopyExact || append != 0 && (append < 0x20 || append > 0x7E)) {
                return "the clones' defaults are none";
            }
            const auto distances = RE::TextureUpdateStage::GetDegradeDistances();
            ctx.note("TextureUpdateStage::GetDegradeDistances", std::format("{} and {}", distances[0], distances[1]));
            if (!(distances[0] > 0.0F && distances[0] < distances[1] && distances[1] < 1000000.0F)) {
                return std::format("the textures' distances are {} and {}", distances[0], distances[1]);
            }
            const auto mode = RE::BSMTAManager::GetMode();
            ctx.note("BSMTAManager::GetMode", std::format("{}; shapes registered on threads: {}", static_cast<int>(mode), RE::BSMTAManager::QEnabled()));
            return mode == RE::BSMTAManager::MODE::kIdle ? std::nullopt : Why("the threaded registration isn't idle between two frames");
        }

#ifndef ENABLE_FALLOUT_VR
        /**
         * The ambient colors as they were given and as they come back out of the shaders' transform.
         */
        Why ambient(Context& ctx)
        {
            RE::NiColor given[3][2];
            RE::NiColor now[3][2];
            RE::BSShaderManager::GetDirectionalAmbientColors(given, true);
            RE::BSShaderManager::GetDirectionalAmbientColors(now, false);
            const auto& rotate = RE::BSShaderManager::State::GetSingleton()->directionalAmbientTransform.rotate;
            for (std::size_t i = 0; i < 3; ++i) {
                if (!isNear(rotate[i].x, (given[i][1].r - given[i][0].r) / 2) || !isNear(rotate[i].x, (now[i][1].r - now[i][0].r) / 2)) {
                    return std::format("the red of axis {} goes from {} to {}, the shaders have {}", i, given[i][0].r, given[i][1].r, rotate[i].x);
                }
            }
            ctx.note("BSShaderManager::GetDirectionalAmbientColors", std::format("red along x: {:.3f} to {:.3f}", given[0][0].r, given[0][1].r));
            return std::nullopt;
        }
#endif

        Step calls(Context& ctx)
        {
            std::vector<Why> checks{ threadEvent(ctx),
                saveLayout(ctx),
                bezier(ctx),
                tube(ctx),
                wires(ctx),
                mirror(ctx),
                cameraState(ctx),
                lodStart(ctx),
                graphGetters(ctx),
                inlinedConstructors(ctx),
                clothWorld(ctx),
                packfile(ctx) };
#ifndef ENABLE_FALLOUT_VR
            checks.push_back(ambient(ctx));
#endif
            const auto wrong = firstOf(checks);
            return wrong ? Step::fail(*wrong) : Step::pass(std::format("{} groups of calls gave what they have to", checks.size()));
        }

        Step readGlobals(Context& ctx)
        {
            const auto wrong =
                firstOf({ globals(ctx), underWorld(ctx, "Main::GetSkyRoot", RE::Main::GetSkyRoot()), underWorld(ctx, "Main::GetWeatherRoot", RE::Main::GetWeatherRoot()) });
            return wrong ? Step::fail(*wrong) : Step::pass();
        }
    }

    REBENCH_PROBE("R33a", "calls", Safety::Mutating,
        { .needs = { "world" },
            .description = "small functions called on the probe's own values and objects: curves and wires, a mirrored camera, constructors, a packfile, the graph's "
                           "getters" },
        calls);
    REBENCH_PROBE("R33a", "read-globals", Safety::Safe,
        { .needs = { "world" }, .description = "the sky's and the weather's node, the clones' defaults, the texture distances and the threaded registration's mode" }, readGlobals);
}
