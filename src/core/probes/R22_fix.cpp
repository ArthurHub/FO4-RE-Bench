// Round 22 (r22), fixes: the handles CL passes by reference, hkGeometry with hknpShape::BuildSurfaceGeometry, the virtuals
// of hkbPhysicsInterface and BGSPerkEntry, and the functions round 21 bound that no probe had seen run.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r22_fix
{
    namespace
    {
        using namespace d_common;

        using Problem = std::optional<std::string>;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        RE::NiPointer<RE::TESObjectREFR> refOf(const RE::ObjectRefHandle& a_handle)
        {
            return a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        RE::NiPoint3 ahead(const float a_forward, const float a_up)
        {
            const float heading = player().data.angle.z;
            auto position = player().data.location;
            position.x += std::sin(heading) * a_forward;
            position.y += std::cos(heading) * a_forward;
            position.z += a_up;
            return position;
        }

        /**
         * Places a reference the probe owns; an empty handle when the game places none. removeSettler deletes it.
         */
        RE::ObjectRefHandle place(Context& ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
        {
            const auto handle = f4cf::game::placeInWorld(a_object, a_position, player().data.angle.z + std::numbers::pi_v<float>);
            if (const auto reference = refOf(handle)) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        std::uintptr_t at(const REL::RelocationID& a_id, const std::uintptr_t a_offset = 0)
        {
            return a_id.address() + a_offset;
        }

        // =========================================================================================================
        // fix-surface-geometry: a shape's surface as triangles

        bool isNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        struct Bounds
        {
            static constexpr float FAR_AWAY = 1.0e30F;

            std::array<float, 3> min{ FAR_AWAY, FAR_AWAY, FAR_AWAY };
            std::array<float, 3> max{ -FAR_AWAY, -FAR_AWAY, -FAR_AWAY };

            void add(const RE::hkVector4f& a_point)
            {
                const std::array point{ a_point.x, a_point.y, a_point.z };
                for (std::size_t i = 0; i < point.size(); ++i) {
                    min[i] = std::fmin(min[i], point[i]);
                    max[i] = std::fmax(max[i], point[i]);
                }
            }

            [[nodiscard]] std::string text() const
            {
                return std::format("({:.3f}, {:.3f}, {:.3f}) to ({:.3f}, {:.3f}, {:.3f})", min[0], min[1], min[2], max[0], max[1], max[2]);
            }
        };

        Bounds engineBox(const RE::hknpShape& a_shape)
        {
            alignas(16) RE::hkTransformf origin;
            origin.SetIdentity();
            origin.translation = {};
            RE::hkAabb box;
            a_shape.CalcAabb(origin, box);
            Bounds bounds;
            bounds.add(box.min);
            bounds.add(box.max);
            return bounds;
        }

        /**
         * Builds a shape's surface: every triangle's corners are vertices, no triangle is flat, and the box of the used
         * vertices is a_center +- a_half and lies in the engine's own box of the shape. Nothing when it all holds.
         */
        Problem checkSurface(Context& ctx, const std::string& a_what, const RE::hknpShape& a_shape, const RE::hknpShape::ConvexRadiusDisplayMode a_mode,
            const std::array<float, 3>& a_center, const std::array<float, 3>& a_half, const float a_tolerance, const std::int32_t a_leastTriangles)
        {
            RE::hkGeometry surface;
            RE::hknpShape::BuildSurfaceGeometryConfig config;
            config.radiusMode = a_mode;
            const auto result = a_shape.BuildSurfaceGeometry(config, &surface);
            const auto vertices = surface.vertices.size();
            const auto triangles = surface.triangles.size();
            if (result != RE::hkResultEnum::kSuccess) {
                return a_what + ": BuildSurfaceGeometry failed";
            }
            if (triangles < a_leastTriangles || vertices < 4 || vertices > 100000 || triangles > 100000) {
                return std::format("{}: {} vertices and {} triangles", a_what, vertices, triangles);
            }
            Bounds bounds;
            for (std::int32_t i = 0; i < triangles; ++i) {
                const auto& triangle = surface.triangles[i];
                for (const auto corner : { triangle.a, triangle.b, triangle.c }) {
                    if (corner < 0 || corner >= vertices) {
                        return std::format("{}: triangle {} names vertex {} of {}", a_what, i, corner, vertices);
                    }
                    bounds.add(surface.vertices[corner]);
                }
                if (triangle.a == triangle.b || triangle.b == triangle.c || triangle.a == triangle.c) {
                    return std::format("{}: triangle {} names a vertex twice", a_what, i);
                }
            }
            const auto box = engineBox(a_shape);
            ctx.note(a_what,
                std::format("{} vertices, {} triangles, material {:#x}, {}; the engine's box {}",
                    vertices,
                    triangles,
                    static_cast<std::uint32_t>(surface.triangles[0].material),
                    bounds.text(),
                    box.text()));
            for (std::size_t i = 0; i < 3; ++i) {
                if (!isNear(bounds.min[i], a_center[i] - a_half[i], a_tolerance) || !isNear(bounds.max[i], a_center[i] + a_half[i], a_tolerance)) {
                    return std::format("{}: its surface is {}", a_what, bounds.text());
                }
                if (bounds.min[i] < box.min[i] - a_tolerance || bounds.max[i] > box.max[i] + a_tolerance) {
                    return std::format("{}: its surface {} leaves the engine's box {}", a_what, bounds.text(), box.text());
                }
            }
            return std::nullopt;
        }

        Step surfaceGeometry(Context& ctx)
        {
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::fail("the thread has no Havok heap");
            }
            using Mode = RE::hknpShape::ConvexRadiusDisplayMode;
            constexpr std::array HALF{ 1.0F, 2.0F, 3.0F };
            constexpr std::array CENTER{ 4.0F, -5.0F, 6.0F };
            constexpr float RADIUS = 0.5F;
            auto* box = RE::hknpConvexShape::CreateFromHalfExtents({ HALF[0], HALF[1], HALF[2], 0.0F }, 0.0F);
            auto* sphere = RE::hknpSphereShape::CreateSphereShape({ CENTER[0], CENTER[1], CENTER[2], 0.0F }, RADIUS);
            Problem why;
            if (!box || !sphere) {
                why = "a shape wasn't made";
            } else {
                // a rounded sphere's points lie on it, but its box is a little smaller than the ball's where no point is at a pole
                why = firstOf({ checkSurface(ctx, "box", *box, Mode::kNone, { 0.0F, 0.0F, 0.0F }, HALF, 0.01F, 12),
                    checkSurface(ctx, "box, planar", *box, Mode::kPlanar, { 0.0F, 0.0F, 0.0F }, HALF, 0.01F, 12),
                    checkSurface(ctx, "sphere", *sphere, Mode::kNone, CENTER, { RADIUS, RADIUS, RADIUS }, 0.1F, 20) });
            }
            if (box) {
                box->RemoveReference();
            }
            if (sphere) {
                sphere->RemoveReference();
            }
            return why ? Step::fail(*why) : Step::pass("the box's and the sphere's surfaces have their sizes");
        }

        // =========================================================================================================
        // fix-handles: the functions that read a handle through its address

        /**
         * A synchronized animation manager with one animation and one character in it, a_character: what
         * IsReferenceInSynchronizedScene reads, at the engine's offsets. It reads the handle only for an animation.
         */
        class OwnScene
        {
        public:
            explicit OwnScene(const RE::ObjectRefHandle& a_character)
            {
                put(_character, 0x108, a_character.native_handle());
                put(_character, 0x142, std::uint8_t{ 1 }); // the character is in
                put(_animation, 0x10, _character.data());
                put(_animation, 0x20, std::uint32_t{ 1 });
                _animations[0] = _animation.data();
                put(_manager, 0x18, _animations.data());
                put(_manager, 0x28, std::uint32_t{ 1 });
            }

            [[nodiscard]] RE::BGSSynchronizedAnimationManager& manager()
            {
                return *reinterpret_cast<RE::BGSSynchronizedAnimationManager*>(_manager.data());
            }

        private:
            template <std::size_t N, class T>
            static void put(std::array<std::byte, N>& a_block, const std::size_t a_offset, const T a_value)
            {
                std::memcpy(a_block.data() + a_offset, &a_value, sizeof(a_value));
            }

            alignas(16) std::array<std::byte, 0x150> _character{};
            alignas(16) std::array<std::byte, sizeof(RE::BGSSynchronizedAnimationInstance)> _animation{};
            alignas(16) std::array<std::byte, sizeof(RE::BGSSynchronizedAnimationManager)> _manager{};
            std::array<std::byte*, 1> _animations{};
        };

        Step synchronizedScene(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
            };

            auto& state = ctx.state<State>();
            auto* manager = RE::BGSSynchronizedAnimationManager::GetSingleton();
            if (!manager) {
                return Step::skip("the synchronized animation manager isn't made");
            }
            if (ctx.step() == 0) {
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto self = player().GetHandle();
            const auto before = self.native_handle();
            const bool playerIn = manager->IsReferenceInSynchronizedScene(self);
            const bool settlerIn = manager->IsReferenceInSynchronizedScene(state.settler);
            const auto running = manager->currentSynchAnims.size();
            ctx.note("in a synchronized scene", std::format("the player {}, the settler {}, {} running", playerIn, settlerIn, running));
            const auto scene = std::make_unique<OwnScene>(state.settler);
            const bool ownSettler = scene->manager().IsReferenceInSynchronizedScene(state.settler);
            const bool ownPlayer = scene->manager().IsReferenceInSynchronizedScene(self);
            ctx.note("in a scene of the probe's own with the settler", std::format("the settler {}, the player {}", ownSettler, ownPlayer));
            removeSettler(ctx, state.settler);
            if (!ownSettler || ownPlayer) {
                return Step::fail("it doesn't find the settler, and only the settler, in the scene that has it");
            }
            if (self.native_handle() != before) {
                return Step::fail("the call changed the caller's handle");
            }
            if (settlerIn || (running == 0 && playerIn)) {
                return Step::fail("it answers true for a reference in no synchronized animation");
            }
            return Step::pass("it finds the reference that is in a scene and no other");
        }

        struct TravelState
        {
            RE::ObjectRefHandle marker;
            RE::NiPoint3 target;
            RE::NiPoint3 from;
            std::uint32_t since = 0;
        };

        /**
         * Fast travels to a reference of the probe's own, a short way ahead in the player's cell: any reference is a marker
         * to QueueFastTravel, which takes its place and heading.
         */
        Step fastTravel(Context& ctx)
        {
            auto& state = ctx.state<TravelState>();
            if (ctx.step() == 0) {
                if (player().IsOverEncumbered()) {
                    return Step::fail(std::format("the player is over-encumbered ({:.0f} carried) and stays: an earlier probe left items", player().GetWeightInContainer()));
                }
                auto* base = RE::TESForm::GetFormByID(0xA); // a bobby pin
                auto* object = base ? base->As<RE::TESBoundObject>() : nullptr;
                if (!object) {
                    return Step::fail("there is no bobby pin");
                }
                state.from = player().data.location;
                state.marker = place(ctx, *object, ahead(400.0F, 40.0F));
                return state.marker ? Step::next() : Step::fail("the marker wasn't placed");
            }
            const auto marker = refOf(state.marker);
            if (!marker) {
                return Step::fail("the marker is gone");
            }
            if (ctx.step() == 1) {
                state.target = marker->data.location;
                player().QueueFastTravel(state.marker, false);
                state.since = ctx.frame();
                return Step::next();
            }
            const auto distance = [](const RE::NiPoint3& a_left, const RE::NiPoint3& a_right) {
                return std::hypot(a_left.x - a_right.x, a_left.y - a_right.y);
            };
            const auto left = distance(player().data.location, state.target);
            const auto* ui = RE::UI::GetSingleton();
            const bool arrived = left < 150.0F && !ui->GetMenuOpen("LoadingMenu") && player().Get3D();
            if (!arrived && ctx.frame() - state.since < 1800) {
                return Step::next();
            }
            ctx.note("the player", std::format("{:.0f} units from where it was, {:.0f} from the marker", distance(player().data.location, state.from), left));
            removeSettler(ctx, state.marker);
            return arrived ? Step::pass("the player travelled to the reference the handle names") : Step::fail("the player didn't come to the marker");
        }

        // =========================================================================================================
        // fix-precipitation: the members of the sky's Precipitation, by the classes of what they point to

        Step precipitation(Context& ctx)
        {
            const auto* sky = RE::Sky::GetSingleton();
            const auto* rain = sky ? sky->precip : nullptr;
            if (!rain) {
                return Step::fail("the sky has no precipitation");
            }
            const auto camera = className(rain->occlusionCamera.get());
            const auto culler = className(rain->occlusionCuller);
            const auto now = className(rain->particles.get());
            const auto before = className(rain->previousParticles.get());
            ctx.note("members", std::format("camera {}, culler {}, particles {}, previous {}", camera, culler, now, before));
            const auto isParticles = [](const std::string& a_class) {
                return a_class == "no object" || a_class == "BSTriShape" || a_class == "BSGeometry" || a_class.ends_with("Shape") || a_class.ends_with("Particles");
            };
            return camera == "NiCamera" && culler == "BSCullingProcess" && isParticles(now) && isParticles(before)
                       ? Step::pass("the camera and the culler are what their names say")
                       : Step::fail("a member isn't what its name says");
        }

        // =========================================================================================================
        // fix-physics-interface: virtuals of hkbPhysicsInterface past slot 05, on the cell's own

        Step physicsInterface(Context& ctx)
        {
            const auto* cell = player().GetParentCell();
            const auto* world = cell ? cell->GetbhkWorld() : nullptr;
            auto* physics = world ? world->behaviorInterface.get() : nullptr;
            if (!physics) {
                return Step::fail("the player's cell has no physics interface");
            }
            if (className(physics) != "hkbnpPhysicsInterface") {
                return Step::fail("the cell's physics interface is a " + className(physics));
            }
            RE::hkVector4f gravity(1.0F, 2.0F, 3.0F, 4.0F);
            physics->GetGravity(gravity); // slot 09
            // the system group in the high half: 0 collides with everything, and two groups by their layers; bit 14 is no collision
            const auto info = [](const RE::COL_LAYER a_layer, const std::uint32_t a_group) {
                return a_group << 16 | static_cast<std::uint32_t>(a_layer);
            };
            const auto fixed = info(RE::COL_LAYER::kStatic, 1);
            constexpr std::uint32_t NO_COLLISION = 1U << 14;
            // slot 08
            const bool clutter = physics->IsCollisionEnabled(info(RE::COL_LAYER::kClutter, 2), fixed);
            const bool nothing = physics->IsCollisionEnabled(info(RE::COL_LAYER::kNonCollidable, 2), fixed);
            const bool off = physics->IsCollisionEnabled(info(RE::COL_LAYER::kClutter, 2) | NO_COLLISION, fixed);
            ctx.note("gravity", std::format("({}, {}, {})", gravity.x, gravity.y, gravity.z));
            ctx.note("collides with a static", std::format("clutter {}, a non collidable {}, clutter without collision {}", clutter, nothing, off));
            if (!isNear(gravity.x, 0.0F, 0.001F) || !isNear(gravity.y, 0.0F, 0.001F) || gravity.z > -5.0F || gravity.z < -20.0F) {
                return Step::fail("GetGravity doesn't give a pull straight down");
            }
            return clutter && !nothing && !off ? Step::pass("GetGravity and IsCollisionEnabled answer for the world") : Step::fail("IsCollisionEnabled doesn't follow the layers");
        }

        // =========================================================================================================
        // fix-perk-entries: the conditions' parameters of a perk's entry points

        /**
         * FillExtraForms on an entry: a_params' stale extra forms go, and each argument the engine's table calls a form
         * comes in, in order. The arguments are forms of their own, as the engine takes a form only once.
         */
        Problem extraForms(RE::BGSEntryPointPerkEntry& a_entry, const RE::BGSEntryPoint::EntryPointData& a_row, std::uint32_t& a_forms)
        {
            constexpr std::uint32_t MOST = 5; // of the parameters, and of the forms above
            const auto count = static_cast<std::uint32_t>(a_row.argumentCount & 0xFF);
            std::array<RE::TESForm*, 8> forms{ &player(), player().GetNPC(), RE::TESForm::GetFormByID(0xF), RE::TESForm::GetFormByID(0xA), player().GetParentCell() };
            std::array<void*, 8> args{};
            for (std::size_t i = 0; i < args.size(); ++i) {
                args[i] = &forms[i];
            }
            if (count > MOST) {
                return std::format("\"{}\" has {} arguments", a_row.name ? a_row.name : "", count);
            }
            std::vector<const RE::TESForm*> wanted;
            for (std::uint32_t i = 0; i < count; ++i) {
                if (a_row.argumentTypes[i].isForm) {
                    wanted.push_back(forms[i]);
                }
            }
            RE::ConditionCheckParams params;
            params.extraForms[0] = params.extraForms[1] = &player();
            params.extraFormCount = 2;
            a_entry.FillExtraForms(&params, args.data());
            a_forms = (std::max)(a_forms, static_cast<std::uint32_t>(wanted.size()));
            if (params.extraFormCount != wanted.size() || !std::equal(wanted.begin(), wanted.end(), params.extraForms)) {
                return std::format("FillExtraForms of \"{}\" left {} forms, not {}", a_row.name ? a_row.name : "", params.extraFormCount, wanted.size());
            }
            return std::nullopt;
        }

        /**
         * The function numbers of a condition's items ("77 14 "); 77 is GetRandomPercent, which answers anew at each call.
         */
        std::string conditionFunctions(const RE::TESCondition& a_condition, bool& a_isRandom)
        {
            constexpr std::uint32_t GET_RANDOM_PERCENT = 77;
            std::string functions;
            for (const auto* item = a_condition.head; item; item = item->next) {
                const auto function = static_cast<std::uint32_t>(std::to_underlying(item->data.functionData.function.get())) & 0xFFF;
                a_isRandom |= function == GET_RANDOM_PERCENT;
                functions += std::format("{} ", function);
            }
            return functions;
        }

        Step perkEntries(Context& ctx)
        {
            const auto table = RE::BGSEntryPoint::GetEntryPoints();
            std::array<std::uint32_t, 2> answers{};
            std::uint32_t entries = 0;
            std::uint32_t mostForms = 0;
            std::uint32_t named = 0;
            std::uint32_t leftOut = 0;
            for (const auto* perk : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (!perk) {
                    continue;
                }
                for (auto* base : perk->perkEntries) {
                    if (!base || base->GetType() != RE::PERK_ENTRY_TYPE::kEntryPoint) {
                        continue;
                    }
                    auto& entry = static_cast<RE::BGSEntryPointPerkEntry&>(*base);
                    const auto index = static_cast<std::size_t>(std::to_underlying(entry.entryPoint.get()));
                    if (index >= table.size() || !table[index].argumentTypes || entry.numArgs != (table[index].argumentCount & 0xFF) || entry.numArgs > 8) {
                        continue;
                    }
                    const auto& row = table[index];
                    ++entries;
                    if (auto why = extraForms(entry, row, mostForms)) {
                        return Step::fail(*why);
                    }
                    for (std::uint32_t i = 0; i < entry.numArgs; ++i) {
                        named += row.argumentTypes[i].name && *row.argumentTypes[i].name ? 1 : 0;
                    }
                    // an entry of the owner alone: its answer is its one condition's of the player, whom it puts in the parameters
                    if (entry.numArgs != 1 || !entry.conditions || !entry.conditions[0]) {
                        continue;
                    }
                    RE::TESForm* owner = &player();
                    std::array<void*, 1> args{ &owner };
                    RE::ConditionCheckParams params;
                    params.targetRef = &player();
                    const bool answer = entry.EvaluateConditions(1, args.data(), &params);
                    if (params.actionRef != &player()) {
                        return Step::fail(std::format("EvaluateConditions of {:08X} didn't put the player in the parameters", perk->GetFormID()));
                    }
                    bool isRandom = false;
                    const auto functions = conditionFunctions(entry.conditions[0], isRandom);
                    if (isRandom) {
                        ++leftOut;
                        continue;
                    }
                    if (answer != entry.conditions[0].IsTrue(&player(), &player())) {
                        return Step::fail(std::format("EvaluateConditions of {:08X}'s \"{}\" answers {}, its condition the other (functions {})",
                            perk->GetFormID(),
                            row.name ? row.name : "",
                            answer,
                            functions));
                    }
                    ++answers[answer ? 1 : 0];
                }
            }
            ctx.note("entries",
                std::format("{}, at most {} forms, {} named arguments; conditions true for {}, false for {}, {} that roll a die left out",
                    entries,
                    mostForms,
                    named,
                    answers[1],
                    answers[0],
                    leftOut));
            if (!entries || !mostForms || !named) {
                return Step::fail("no entry has a form among its arguments, or none has a name");
            }
            return answers[0] && answers[1] ? Step::pass("the parameters get the forms and the subject, and the answers are the conditions'")
                                            : Step::fail("no entry's condition was both true and false to compare");
        }

        // =========================================================================================================
        // fix-hud-queue: the perk's Vault Boy and the dialogue menu's messages

        class VaultBoySink : public RE::BSTEventSink<RE::HUDPerkVaultBoyData>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::HUDPerkVaultBoyData& a_event, RE::BSTEventSource<RE::HUDPerkVaultBoyData>*) override
            {
                const std::scoped_lock guard(lock);
                ++count;
                clip = a_event.SwfName.c_str();
                sound = a_event.soundForm;
                flags = a_event.VATSCritAppliedAnim || a_event.VATSCritFillenAnim || a_event.dialogueSpeechChallengeAnim;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::mutex lock;
            std::uint32_t count = 0;
            std::string clip;
            const RE::BGSSoundDescriptorForm* sound = nullptr;
            bool flags = false;
        };

        /**
         * The game's event source of HUDPerkVaultBoyData; null until its first event.
         */
        RE::BSTEventSource<RE::HUDPerkVaultBoyData>* vaultBoySource()
        {
            static REL::Relocation<std::byte**> source{ REL::RelocationID(894028, 2695918, 894028, 4803209) };
            // BSTGlobalEvent::EventSource: the kill sink and the singleton base come first
            return *source ? reinterpret_cast<RE::BSTEventSource<RE::HUDPerkVaultBoyData>*>(*source + 0x10) : nullptr;
        }

        Problem perkVaultBoy(Context& ctx)
        {
            const RE::BGSPerk* perk = nullptr;
            for (const auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSPerk>()) {
                if (candidate && candidate->sound && !candidate->swfFile.empty()) {
                    perk = candidate;
                    break;
                }
            }
            if (!perk) {
                return "no perk has a clip and a sound";
            }
            const RE::BSFixedString clip{ perk->swfFile.c_str() };
            if (!vaultBoySource()) {
                RE::SendHUDMessage::ShowPerkVaultBoyOnHUD(clip, perk->sound); // the first event makes the source
            }
            auto* source = vaultBoySource();
            if (!source) {
                return "ShowPerkVaultBoyOnHUD didn't make the event's source";
            }
            VaultBoySink sink;
            source->RegisterSink(&sink);
            RE::SendHUDMessage::ShowPerkVaultBoyOnHUD(clip, perk->sound);
            source->UnregisterSink(&sink);
            ctx.note("Vault Boy", std::format("{:08X} \"{}\": {} events, \"{}\"", perk->GetFormID(), clip.c_str(), sink.count, sink.clip));
            return sink.count == 1 && _stricmp(sink.clip.c_str(), clip.c_str()) == 0 && sink.sound == perk->sound && !sink.flags
                       ? std::nullopt
                       : Problem("ShowPerkVaultBoyOnHUD didn't send the perk's clip and sound once");
        }

        /**
         * The last message in the UI's queue that a DialogueMenuUtils function made, null without one.
         */
        const RE::DialogueMenuUtils::DialogueMessageData* lastDialogueMessage()
        {
            const RE::DialogueMenuUtils::DialogueMessageData* last = nullptr;
            for (const auto& message : RE::UIMessageQueue::GetSingleton()->messages) {
                if (message && className(message.get()) == "DialogueMenuUtils::DialogueMessageData") {
                    last = static_cast<const RE::DialogueMenuUtils::DialogueMessageData*>(message.get());
                }
            }
            return last;
        }

        /**
         * SetButtonText and ShowButtons with the dialogue menu closed: each queues its message, which the UI drops at the
         * queue's next pass, as no menu takes it.
         */
        Problem dialogueMessages(Context& ctx)
        {
            if (RE::UI::GetSingleton()->GetMenuOpen<RE::DialogueMenu>()) {
                return "the dialogue menu is open";
            }
            constexpr const char* TEXT = "RE Bench answer";
            constexpr std::uint8_t BUTTON = 2;
            constexpr std::uint8_t CHALLENGE = 3;
            auto* queue = RE::UIMessageQueue::GetSingleton();
            const auto queued = queue->messages.size();
            RE::BSStringT<char> text;
            text.Set(TEXT, 0);
            RE::DialogueMenuUtils::SetButtonText(4, text, CHALLENGE, false); // out of range: nothing
            if (queue->messages.size() != queued) {
                return "SetButtonText took a fifth button";
            }
            RE::DialogueMenuUtils::SetButtonText(BUTTON, text, CHALLENGE, true);
            const auto* set = lastDialogueMessage();
            if (!set || queue->messages.size() != queued + 1) {
                return "SetButtonText queued no message";
            }
            // the data after the message: the button, its text, the event's name, the challenge's level and the flag
            const auto button = REL::RelocateMember<std::uint8_t>(set, 0x18);
            const char* shown = REL::RelocateMember<const char*>(set, 0x20);
            const auto setEvent = std::string(REL::RelocateMember<RE::BSFixedString>(set, 0x30).c_str());
            const auto challenge = REL::RelocateMember<std::uint8_t>(set, 0x38);
            const auto flag = REL::RelocateMember<std::uint8_t>(set, 0x39);
            ctx.note("SetButtonText", std::format("\"{}\" for {}: button {}, \"{}\", challenge {}, {}", setEvent, set->menu.c_str(), button, shown ? shown : "", challenge, flag));
            const bool fits = std::string_view(set->menu.c_str()) == "DialogueMenu" && set->type.get() == RE::UI_MESSAGE_TYPE::kUserEvent && button == BUTTON && shown &&
                              std::string_view(shown) == TEXT && challenge == CHALLENGE && flag == 1;
            RE::DialogueMenuUtils::ShowButtons();
            const auto* show = lastDialogueMessage();
            if (show == set || queue->messages.size() != queued + 2) {
                return "ShowButtons queued no message";
            }
            const auto showEvent = std::string(REL::RelocateMember<RE::BSFixedString>(show, 0x30).c_str());
            ctx.note("ShowButtons", std::format("\"{}\" for {}", showEvent, show->menu.c_str()));
            if (!fits) {
                return "SetButtonText's message hasn't what it was given";
            }
            return std::string_view(show->menu.c_str()) == "DialogueMenu" && !showEvent.empty() && showEvent != setEvent ? std::nullopt
                                                                                                                         : Problem("ShowButtons' message has no event of its own");
        }

        Step hudQueue(Context& ctx)
        {
            const auto why = firstOf({ dialogueMessages(ctx), perkVaultBoy(ctx) });
            return why ? Step::fail(*why) : Step::pass();
        }

        // =========================================================================================================
        // fix-script-vm: the VM's own functions around a save

        /**
         * The VM's frozen flag, which GameVM::Freeze sets: no script runs while it is on.
         */
        bool isFrozen(const RE::GameVM& a_vm)
        {
            constexpr std::array<std::ptrdiff_t, 4> FLAG{ 0x600, 0x610, 0x610, 0x600 };
            return REL::RelocateMember<const bool>(&a_vm, FLAG[re::runtimeIndex()]);
        }

        Step scriptVm(Context& ctx)
        {
            auto& vm = *RE::GameVM::GetSingleton();
            if (isFrozen(vm)) {
                return Step::skip("the VM is frozen: a save or a load is on");
            }
            vm.Freeze(true);
            const bool frozen = isFrozen(vm);
            // what the engine calls at the end of each save and load, on the frozen VM
            vm.EndSaveLoad();
            const bool thawed = !isFrozen(vm);
            if (!frozen || !thawed) {
                vm.Freeze(false);
                return Step::fail(std::format("Freeze set the flag: {}, EndSaveLoad cleared it: {}", frozen, thawed));
            }
            // the dump freezes the VM while it writes the running stacks to the script log, and lets it go
            vm.Freeze(true);
            vm.DumpRunningStacksToLog();
            const bool released = !isFrozen(vm);
            vm.Freeze(false);
            ctx.note("the VM after", std::format("EndSaveLoad {}, DumpRunningStacksToLog {}", thawed ? "runs" : "is frozen", released ? "runs" : "is frozen"));
            return released ? Step::pass("each leaves a frozen VM running") : Step::fail("DumpRunningStacksToLog left the VM frozen");
        }

        // =========================================================================================================
        // fix-first-game: Main::DoBeforeNewOrLoad, at the calls of it in the ways into a game

        struct FirstGame
        {
            std::mutex lock;
            std::string first;
            bool dataLoaded = false;
        };

        FirstGame& firstGame()
        {
            static FirstGame state;
            return state;
        }

        /**
         * The calls in PlayerCharacter::PositionPlayer (coc), CenterOnCell and Console::ExecuteCommand (each command the
         * console runs before a game is on).
         */
        re::WatchSpec firstGameSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(17, 2228951) };
            static const REL::RelocationID position{ 1123858, 2233248 };
            static const REL::RelocationID center{ 972168, 2232904 };
            static const REL::RelocationID console{ 1061864, 2248537 };
            constexpr std::array<std::array<std::uintptr_t, 3>, 4> OFFSETS{ {
                { 0x291, 0x15, 0x41 },
                { 0x276, 0x15, 0x54 },
                { 0x276, 0x15, 0x54 },
                { 0x2E9, 0x15, 0x41 },
            } };
            const auto& offsets = OFFSETS[re::runtimeIndex()];
            return { .binding = "Main::DoBeforeNewOrLoad", .function = function.address(), .sites = { at(position, offsets[0]), at(center, offsets[1]), at(console, offsets[2]) } };
        }

        void watchFirstGame(const bool a_atLoad)
        {
            auto& watch = re::installWatch(firstGameSpec(), a_atLoad);
            watch.setAfter([](const re::WatchCall&) {
                auto& state = firstGame();
                const std::scoped_lock guard(state.lock);
                if (!state.first.empty()) {
                    return;
                }
                const auto* data = RE::TESDataHandler::GetSingleton();
                const auto* self = RE::PlayerCharacter::GetSingleton();
                state.dataLoaded = data && self && RE::TESForm::GetFormByID(0x7) != nullptr;
                state.first = std::format("the data is {}, the player's cell is {}", state.dataLoaded ? "loaded" : "not loaded", self && self->GetParentCell() ? "set" : "none");
            });
        }

        Step firstGameStep(Context& ctx)
        {
            const auto spec = firstGameSpec();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return Step::skip("no hook: " + watch.failure());
            }
            // called again it does nothing
            const auto* cell = player().GetParentCell();
            RE::Main::DoBeforeNewOrLoad();
            if (player().GetParentCell() != cell || !cell) {
                return Step::fail("a second call left the player's cell");
            }
            auto& state = firstGame();
            const std::scoped_lock guard(state.lock);
            ctx.note("engine's calls", std::format("{}; at the first, {}", watch.calls(), state.first.empty() ? "nothing" : state.first));
            if (watch.calls() == 0) {
                return Step::skip("this session came into its game by another way: use the console's coc or load");
            }
            return state.dataLoaded ? Step::pass("the engine called it with the data loaded, and a later call does nothing")
                                    : Step::fail("it was called before the data was loaded");
        }

        // =========================================================================================================
        // fix-actor-calls: on a settler of the probe's own

        /**
         * A radio of the probe's own: UnregisterRadioReceiver frees one entry of the radio table, a second call none.
         */
        Problem radio(Context& ctx, RE::TESObjectREFR& a_ref)
        {
            // how many entries of the radio manager's table are free
            static REL::Relocation<std::int32_t*> free{ REL::RelocationID(1299971, 2664047) };
            const RE::TESObjectACTIDefs::RadioReceiverData data{};
            RE::RadioManager::RegisterRadioReceiver(a_ref, data);
            const auto with = *free;
            RE::RadioManager::UnregisterRadioReceiver(a_ref);
            const auto without = *free;
            RE::RadioManager::UnregisterRadioReceiver(a_ref);
            const auto again = *free;
            ctx.note("free radio entries", std::format("{} with the settler's, {} without, {} after a second call", with, without, again));
            return without == with + 1 && again == without ? std::nullopt : Problem("UnregisterRadioReceiver didn't free the reference's one entry");
        }

        /**
         * InitiatePowerArmorEnter without the preload: the actor gets ExtraPowerArmor in state 1, entering.
         */
        Problem powerArmor(Context& ctx, RE::Actor& a_actor)
        {
            auto* extra = a_actor.extraList.get();
            if (!extra) {
                return "the settler has no extra data";
            }
            constexpr int NONE = 7;
            constexpr int ENTERING = 1;
            const auto before = static_cast<int>(extra->GetPowerArmorState());
            RE::PowerArmor::InitiatePowerArmorEnter(a_actor, a_actor, true); // the frame is read only for the preload
            const auto after = static_cast<int>(extra->GetPowerArmorState());
            extra->RemoveExtra(RE::EXTRA_DATA_TYPE::kPowerArmor);
            ctx.note("power armor state", std::format("{} -> {}", before, after));
            return before == NONE && after == ENTERING ? std::nullopt : Problem("InitiatePowerArmorEnter didn't set state 1");
        }

        /**
         * Moves a playing clip of the settler's graph to a time: the clip's own local time is that after the call.
         */
        Problem clipTime(Context& ctx, RE::TESObjectREFR& a_ref)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!a_ref.GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty() || !manager->graph[0]) {
                return "the settler has no animation graph";
            }
            auto& character = manager->graph[0]->character;
            auto* graph = character.behaviorGraph.get();
            if (!graph || !graph->nodeTemplateToCloneMap) {
                return "the settler's graph has no clones";
            }
            const auto& map = graph->nodeTemplateToCloneMap->map;
            for (std::int32_t i = 0; i <= map.hashMod; ++i) {
                const auto& pair = map.elem[i];
                if (pair.key == ~std::uint64_t{ 0 } || pair.key == 0) {
                    continue;
                }
                auto* clone = reinterpret_cast<RE::hkbNode*>(pair.value); // NOLINT(performance-no-int-to-ptr)
                if (!clone || !clone->nodeInfo || className(clone) != "hkbClipGenerator") {
                    continue;
                }
                auto& clip = *static_cast<RE::hkbClipGenerator*>(clone);
                const auto* animation = clip.binding && clip.animationControl ? clip.binding->animation.get() : nullptr;
                // the clip's own SetLocalTime scales the time by its speed and adds its start: only a plain clip has it as asked
                const bool plain = isNear(clip.playbackSpeed, 1.0F, 0.001F) && isNear(clip.startTime, 0.0F, 0.001F) && isNear(clip.cropStartAmountLocalTime, 0.0F, 0.001F) &&
                                   isNear(clip.cropEndAmountLocalTime, 0.0F, 0.001F) && isNear(clip.enforcedDuration, 0.0F, 0.001F);
                if (!animation || animation->duration < 0.5F || !plain) {
                    continue;
                }
                const float before = clip.localTime;
                const float asked = before > animation->duration * 0.5F ? animation->duration * 0.25F : animation->duration * 0.75F;
                RE::hkbContext context;
                std::memset(static_cast<void*>(&context), 0, sizeof(context));
                context.character = &character;
                context.rootBehavior = graph;
                context.behavior = graph;
                graph->setActiveGeneratorLocalTime(context, reinterpret_cast<RE::hkbGenerator*>(pair.key), asked); // NOLINT(performance-no-int-to-ptr)
                const float after = clip.localTime;
                ctx.note("clip",
                    std::format("\"{}\" of {:.2f} s: {:.3f}, asked {:.3f}, {:.3f}",
                        clip.animationName.c_str() ? clip.animationName.c_str() : "",
                        animation->duration,
                        before,
                        asked,
                        after));
                return isNear(after, asked, 0.01F) ? std::nullopt : Problem("setActiveGeneratorLocalTime didn't move the clip");
            }
            ctx.note("clip", "not judged: the graph has no active clip at plain speed");
            return std::nullopt;
        }

        /**
         * Adds a head part to the settler's record and takes it off again. A part of that type the record has is off it
         * for the call, in the last place, and back in its own after.
         */
        Problem headPart(Context& ctx, RE::TESNPC& a_npc)
        {
            constexpr auto TYPE = RE::BGSHeadPart::HeadPartType::kFacialHair;
            const auto isBeard = [](const RE::BGSHeadPart* a_part) {
                return a_part && a_part->type.get() == TYPE;
            };
            const std::vector<RE::BGSHeadPart*> before(a_npc.headParts, a_npc.headParts + a_npc.numHeadParts);
            if (std::ranges::count_if(before, isBeard) > 1) {
                return "the settler's record has more than one beard";
            }
            const auto& all = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>();
            const auto own = std::ranges::find_if(before, isBeard);
            const auto added = std::ranges::find_if(all, [&](const auto* a_part) {
                return isBeard(a_part) && !a_part->IsExtraPart() && a_part->extraParts.empty() && (own == before.end() || a_part != *own);
            });
            if (added == all.end()) {
                return "no beard is a part of its own";
            }
            if (own != before.end()) {
                a_npc.headParts[own - before.begin()] = before.back();
                --a_npc.numHeadParts;
            }
            const auto count = a_npc.numHeadParts;
            const bool without = !a_npc.GetHeadPart(TYPE);
            a_npc.AddHeadPart(*added, false, false, false);
            const auto grown = a_npc.numHeadParts;
            const bool found = a_npc.GetHeadPart(TYPE) == *added && grown == count + 1 && a_npc.headParts[0] == *added; // the engine puts it first
            if (grown == count + 1) {
                // the array has room for each part the record had
                std::ranges::copy(before, a_npc.headParts);
                a_npc.numHeadParts = static_cast<decltype(a_npc.numHeadParts)>(before.size());
            }
            ctx.note("AddHeadPart", std::format("{:08X}: found {}, parts {} -> {}, a beard of its own {}", (*added)->GetFormID(), found, count, grown, own != before.end()));
            return without && found ? std::nullopt : Problem("AddHeadPart didn't add the part");
        }

        Step actorCalls(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
                std::uint32_t since = 0;
            };

            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = refOf(state.settler);
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return Step::fail("the settler is gone");
            }
            // a second after its 3D came up its graph plays
            if (!state.since) {
                if (!actor->Get3D() || !actor->currentProcess) {
                    if (ctx.frame() < 600) {
                        return Step::next();
                    }
                    removeSettler(ctx, state.settler);
                    return Step::fail("the settler's 3D never came up");
                }
                state.since = ctx.frame();
            }
            if (ctx.frame() - state.since < 60) {
                return Step::next();
            }
            auto* npc = actor->GetNPC();
            const auto why = firstOf({ radio(ctx, *actor), clipTime(ctx, *actor), npc ? headPart(ctx, *npc) : Problem("the settler has no record"), powerArmor(ctx, *actor) });
            removeSettler(ctx, state.settler);
            return why ? Step::fail(*why) : Step::pass();
        }

        // =========================================================================================================
        // fix-skin-parts: what the engine calls as a settler of the probe's own dresses

        re::WatchSpec skinPartsSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(580514, 2194385) };
            static const REL::RelocationID buffered{ 62095, 2194384 };
            static const REL::RelocationID attach{ 1575810, 2194388 };
            constexpr std::array<std::array<std::uintptr_t, 2>, 4> OFFSETS{ { { 0x93, 0x5D1 }, { 0x8F, 0x529 }, { 0x8F, 0x55A }, { 0x93, 0x5D1 } } };
            const auto& offsets = OFFSETS[re::runtimeIndex()];
            return { .binding = "BipedAnim::HideShowSkinParts", .function = function.address(), .sites = { at(buffered, offsets[0]), at(attach, offsets[1]) } };
        }

        // R21_render.cpp's spec, whose watch this is where that probe has written it
        re::WatchSpec headExtraSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(445574, 2194386) };
            return { .binding = "BipedAnim::HideHeadExtraGeometry",
                .function = function.address(),
                .prologues = { "4053554883EC38", "4053554883EC48", "4053554883EC48", "4053554883EC38" } };
        }

        struct SkinState
        {
            RE::ObjectRefHandle settler;
            RE::TESObjectARMO* hat = nullptr;
            std::uint32_t since = 0;
            std::uint32_t extraBefore = 0;
        };

        // the calls of HideShowSkinParts, judged while their shape lives
        std::mutex g_skinLock;
        std::uint32_t g_skinCalls = 0;
        std::string g_skinWrong;
        std::string g_skinSlots;

        void judgeSkinCall(const re::WatchCall& a_call)
        {
            // NOLINTNEXTLINE(performance-no-int-to-ptr)
            const auto* shape = reinterpret_cast<const RE::NiAVObject*>(a_call.args[1]);
            const auto name = className(shape);
            const auto slot = static_cast<std::uint32_t>(a_call.args[2]);
            const auto hide = static_cast<std::uint32_t>(a_call.args[3] & 0xFF);
            const std::scoped_lock guard(g_skinLock);
            ++g_skinCalls;
            if (g_skinSlots.size() < 200) {
                g_skinSlots += std::format("{} {} {}, ", name, slot, hide);
            }
            // a null shape is allowed: the function returns at once; and no slot (-1), for skin that belongs to none
            const bool isSlot = slot < static_cast<std::uint32_t>(RE::BIPED_OBJECT::kTotal) || slot == static_cast<std::uint32_t>(RE::BIPED_OBJECT::kNone);
            if (g_skinWrong.empty() && ((shape && !name.ends_with("TriShape")) || !isSlot || hide > 1)) {
                g_skinWrong = std::format("a {} with slot {} and {}", name, slot, hide);
            }
        }

        /**
         * An armour that covers the hair of a_race, for the settler to wear.
         */
        RE::TESObjectARMO* findHat(const RE::TESRace& a_race)
        {
            const auto hair = 1U << static_cast<std::uint32_t>(a_race.data.hairObject.get());
            for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                if (armor && (armor->GetSlotMask() & hair) && armor->GetFormID() < 0x01000000 && armor->GetPlayable(nullptr)) {
                    return armor;
                }
            }
            return nullptr;
        }

        Step skinParts(Context& ctx)
        {
            auto& state = ctx.state<SkinState>();
            const auto finish = [&](Step a_outcome) {
                removeSettler(ctx, state.settler);
                return a_outcome;
            };
            auto& watch = re::installWatch(skinPartsSpec());
            auto& extra = re::installWatch(headExtraSpec());
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                watch.setAfter(judgeSkinCall);
                state.extraBefore = extra.calls();
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = refOf(state.settler);
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return Step::fail("the settler is gone");
            }
            if (!state.hat) {
                if (!actor->Get3D() || !actor->currentProcess) {
                    return ctx.frame() < 600 ? Step::next() : finish(Step::fail("the settler's 3D never came up"));
                }
                const auto* npc = actor->GetNPC();
                const auto* race = npc ? npc->GetFormRace() : nullptr;
                state.hat = race ? findHat(*race) : nullptr;
                if (!state.hat) {
                    return finish(Step::fail("no armour covers the settler's hair"));
                }
                ctx.note("hat", std::format("{:08X}", state.hat->GetFormID()));
                RE::Console::ExecuteCommand(std::format("{:08X}.additem {:08X} 1", actor->GetFormID(), state.hat->GetFormID()).c_str());
                state.since = ctx.frame();
                return Step::next();
            }
            const auto waited = ctx.frame() - state.since;
            if (waited == 10) {
                RE::Console::ExecuteCommand(std::format("{:08X}.equipitem {:08X}", actor->GetFormID(), state.hat->GetFormID()).c_str());
            }
            if (waited < 240) {
                return Step::next();
            }
            // inlined in HideShowSkinParts on 1.10.984 and 1.11.240, where nothing calls it
            ctx.note("BipedAnim::HideHeadExtraGeometry", extra.written() ? std::format("{} calls", extra.calls() - state.extraBefore) : "no hook: " + extra.failure());
            if (extra.calls() > state.extraBefore) {
                const auto slot = static_cast<std::uint32_t>(extra.recent().back().args[1]);
                if (slot >= static_cast<std::uint32_t>(RE::BIPED_OBJECT::kTotal)) {
                    return finish(Step::fail(std::format("HideHeadExtraGeometry got slot {}", slot)));
                }
            }
            const std::scoped_lock guard(g_skinLock);
            ctx.note("BipedAnim::HideShowSkinParts", std::format("{} calls: {}", g_skinCalls, g_skinSlots));
            if (!g_skinWrong.empty()) {
                return finish(Step::fail("HideShowSkinParts got " + g_skinWrong));
            }
            return finish(g_skinCalls ? Step::pass("each call has a skinned shape, a biped slot and a bool") : Step::fail("the engine never called HideShowSkinParts"));
        }

        // =========================================================================================================
        // fix-water-ref: a water activator of the probe's own

        re::WatchSpec addWaterSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1169411, 2213934) };
            return { .binding = "TESWaterSystem::AddWater",
                .function = function.address(),
                .prologues = { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" } };
        }

        // R21_watch.cpp's spec and watch
        re::WatchSpec removeWaterSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1284068, 2213937) };
            return { .binding = "TESWaterSystem::RemoveWater", .function = function.address(), .prologues = { "4053555657", "405356574155", "405356574155", "4053555657" } };
        }

        struct WaterState
        {
            RE::ObjectRefHandle water;
            RE::TESWaterForm* form = nullptr;
            std::uint32_t since = 0;
        };

        /**
         * Whether one of a watch's last a_count calls was on the water system with a scene object (and a_form, where given)
         * and answered true: the engine asks for each shape of the reference, and one that is no water answers false.
         */
        Problem waterCall(Context& ctx, const re::Watch& a_watch, const std::size_t a_count, const char* a_name, const RE::TESWaterForm* a_form)
        {
            const auto calls = a_watch.recent();
            std::string why = std::format("{} wasn't called", a_name);
            for (std::size_t i = calls.size() - std::min<std::size_t>(calls.size(), a_count); i < calls.size(); ++i) {
                const auto& call = calls[i];
                const auto object = className(reinterpret_cast<const void*>(call.args[1])); // NOLINT(performance-no-int-to-ptr)
                ctx.note(a_name, std::format("{} calls, the last looked at on a {}, answered {}", a_count, object, call.result & 0xFF));
                if (call.args[0] != reinterpret_cast<std::uint64_t>(RE::TESWaterSystem::GetSingleton())) {
                    return std::format("{} wasn't called on the water system", a_name);
                }
                if (!object.ends_with("TriShape") && !object.ends_with("Node")) {
                    return std::format("{} got a {}", a_name, object);
                }
                if (a_form && call.args[2] != reinterpret_cast<std::uint64_t>(a_form)) {
                    return std::format("{} got another water type than the activator's", a_name);
                }
                if ((call.result & 0xFF) == 1) {
                    return std::nullopt;
                }
                why = std::format("{} answered {}", a_name, call.result & 0xFF);
            }
            return why;
        }

        Step waterReference(Context& ctx)
        {
            constexpr std::uint16_t IN_SYSTEM = 1U << 3; // LOADED_REF_DATA::flags: the water system has the reference's water
            auto& state = ctx.state<WaterState>();
            const auto finish = [&](Step a_outcome) {
                removeSettler(ctx, state.water);
                return a_outcome;
            };
            if (ctx.step() == 0) {
                RE::TESObjectACTI* base = nullptr;
                for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectACTI>()) {
                    constexpr auto LOD = std::to_underlying(RE::TESObjectACTI::ActiFlags::kIsLODWater) | std::to_underlying(RE::TESObjectACTI::ActiFlags::kIsProceduralWater);
                    if (candidate && candidate->waterForm && candidate->IsWater() && !(candidate->flags & LOD) && !candidate->model.empty()) {
                        base = candidate;
                        break;
                    }
                }
                if (!base) {
                    return Step::skip("no activator is a placeable water");
                }
                state.form = base->waterForm;
                ctx.note("water", std::format("{:08X} {}, type {:08X}", base->GetFormID(), base->model.c_str(), state.form->GetFormID()));
                // far under the player: nothing in the cell is in it
                state.water = place(ctx, *base, ahead(0.0F, -6000.0F));
                return state.water ? Step::next() : Step::fail("the water wasn't placed");
            }
            const auto reference = refOf(state.water);
            if (!reference) {
                return Step::fail("the water is gone");
            }
            const auto* loaded = reference->loadedData;
            if (!reference->Get3D() || !loaded) {
                return ctx.frame() < 600 ? Step::next() : finish(Step::fail("the water's 3D never came up"));
            }
            if (!(loaded->flags & IN_SYSTEM)) {
                // the engine adds it as its 3D is attached
                return ctx.frame() < 660 ? Step::next() : finish(Step::fail("the engine never gave the water to the water system"));
            }
            auto& add = re::installWatch(addWaterSpec());
            auto& remove = re::installWatch(removeWaterSpec());
            const auto addsBefore = add.calls();
            const auto removesBefore = remove.calls();
            reference->RemoveWaterRefFromWaterSystem();
            const bool taken = !(loaded->flags & IN_SYSTEM);
            const auto removes = remove.calls() - removesBefore;
            Problem why;
            if (remove.written()) {
                why = waterCall(ctx, remove, removes, "TESWaterSystem::RemoveWater", nullptr);
            }
            reference->AddWaterRefToWaterSystem();
            const bool given = (loaded->flags & IN_SYSTEM) != 0;
            const auto adds = add.calls() - addsBefore;
            Problem addWhy;
            if (add.written()) {
                addWhy = waterCall(ctx, add, adds, "TESWaterSystem::AddWater", state.form);
            } else {
                ctx.note("TESWaterSystem::AddWater", "no hook: " + add.failure());
            }
            ctx.note("the reference's flag", std::format("cleared {}, set again {}; {} removed, {} added", taken, given, removes, adds));
            if (!taken || !given) {
                return finish(Step::fail("the reference's flag doesn't follow the calls"));
            }
            why = firstOf({ why, addWhy });
            return finish(why ? Step::fail(*why) : Step::pass());
        }

        // =========================================================================================================
        // fix-cross-fade: StopCrossFade with a cross fade of the probe's own

        Step crossFade(Context& ctx)
        {
            using Form = RE::ImageSpaceModifierInstanceForm;
            using Flags = RE::ImageSpaceModifierInstance::FLAGS;
            // ImageSpaceModifierInstanceForm::TriggerCrossFade: triggers a_mod as the current cross fade, over a_fadeTime
            using trigger_t = Form* (*)(RE::TESImageSpaceModifier*, float);
            static REL::Relocation<trigger_t> trigger{ REL::RelocationID(1147208, 2199913) };
            auto& modifiers = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESImageSpaceModifier>();
            const auto found = std::ranges::find_if(modifiers, [](const auto* a_mod) {
                return a_mod != nullptr;
            });
            if (found == modifiers.end()) {
                return Step::fail("there is no image space modifier");
            }
            const RE::NiPointer<Form> instance{ trigger(*found, 0.1F) };
            if (!instance) {
                return Step::skip("the modifier didn't trigger");
            }
            const auto during = instance->flags;
            Form::StopCrossFade(0.1F);
            const auto after = instance->flags;
            Form::StopCrossFade(0.1F); // and out of the game's list
            Form::Stop(*found);
            ctx.note("the instance's flags", std::format("{:08X}: {:#x}, then {:#x}", (*found)->GetFormID(), during, after));
            const auto has = [](const std::uint32_t a_flags, const Flags a_flag) {
                return (a_flags & static_cast<std::uint32_t>(a_flag)) != 0;
            };
            return has(during, Flags::kCrossfade) && !has(during, Flags::kPreviousCrossfade) && !has(after, Flags::kCrossfade) && has(after, Flags::kPreviousCrossfade)
                       ? Step::pass("the current cross fade became the previous one, fading out")
                       : Step::fail("StopCrossFade didn't end the cross fade");
        }

        // =========================================================================================================
        // fix-pipboy-holotape: PipboyInventoryMenu::PlayHolotape on the tape that plays

        struct HolotapeState
        {
            RE::BGSNote* note = nullptr;
            RE::BGSNote* was = nullptr;
            std::uint32_t next = 0;
            std::uint32_t tried = 0;
            std::uint32_t frames = 0;
        };

        /**
         * The Pip-Boy's play of the current holotape pauses it while it plays, or lets it go on; any other makes the Pip-Boy's load animation,
         * which this probe doesn't start.
         */
        Step pipboyHolotape(Context& ctx)
        {
            constexpr std::uint32_t MOST_FRAMES = 30;
            constexpr std::uint32_t MOST_TAPES = 8;
            auto& state = ctx.state<HolotapeState>();
            auto& self = player();
            if (ctx.step() == 0) {
                state.was = self.currHolotape;
                if (state.was && self.IsHolotapePlaying(state.was)) {
                    return Step::skip("a holotape plays already");
                }
            }
            if (!state.note) {
                auto& notes = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>();
                for (; state.next < notes.size() && !state.note; ++state.next) {
                    if (notes[state.next] && notes[state.next]->GetNoteScene()) {
                        state.note = notes[state.next];
                    }
                }
                if (!state.note || ++state.tried > MOST_TAPES) {
                    self.currHolotape = state.was;
                    return Step::fail("no scene holotape plays");
                }
                self.PlayHolotape(state.note);
                state.frames = 0;
                return Step::next();
            }
            if (!self.IsHolotapePlaying(state.note)) {
                if (++state.frames > MOST_FRAMES) {
                    self.StopHolotape(state.note);
                    state.note = nullptr;
                }
                return Step::next();
            }
            constexpr auto PAUSED = static_cast<std::uint32_t>(RE::BGSScene::BOOL_BITS::kPauseScene);
            auto* scene = state.note->GetNoteScene();
            const bool pausedBefore = (scene->niFlags.flags & PAUSED) != 0;
            self.currHolotape = state.note;
            RE::PipboyInventoryMenu::PlayHolotape(state.note);
            const bool paused = (scene->niFlags.flags & PAUSED) != 0;
            const bool kept = self.currHolotape == state.note;
            self.StopHolotape(state.note);
            self.currHolotape = state.was;
            ctx.note("holotape", std::format("{:08X}: paused {}, then {}; still the current one {}", state.note->GetFormID(), pausedBefore, paused, kept));
            return paused != pausedBefore && kept ? Step::pass("it turned the current tape's pause over") : Step::fail("PlayHolotape left the current tape's pause as it was");
        }

        // =========================================================================================================
        // fix-combined-preload: the queued load of an exterior cell's combined meshes

        Step combinedPreload(Context& ctx)
        {
            constexpr auto PRIORITY = static_cast<RE::IO_TASK_PRIORITY>(3);
            auto* cell = player().GetParentCell();
            auto* world = cell ? cell->worldSpace : nullptr;
            if (!cell || !cell->IsExterior() || !world) {
                return Step::skip("the player is in no world");
            }
            const auto x = cell->GetDataX();
            const auto y = cell->GetDataY();
            RE::NiPointer<RE::QueuedFile> none;
            // the world has no cell there
            RE::BGSCombinedCellGeometryDB::RequestPreload(world->GetFormID(), 2000, 2000, world, none, PRIORITY);
            if (none) {
                return Step::fail("a cell that isn't there has combined meshes to load");
            }
            for (std::int32_t dx = -4; dx <= 4; ++dx) {
                for (std::int32_t dy = -4; dy <= 4; ++dy) {
                    RE::NiPointer<RE::QueuedFile> task;
                    RE::BGSCombinedCellGeometryDB::RequestPreload(world->GetFormID(), x + dx, y + dy, world, task, PRIORITY);
                    if (!task) {
                        continue;
                    }
                    const auto name = className(task.get());
                    ctx.note("task", std::format("cell {}, {} of {:08X}: a {}", x + dx, y + dy, world->GetFormID(), name));
                    return name != "?" && name != "no object" ? Step::pass("a cell with combined meshes gives its load's task, one that isn't there none")
                                                              : Step::fail("the task is no object of the game's");
                }
            }
            return Step::skip("no cell around the player has combined meshes in the game's database: run it in the Commonwealth, on a load order that keeps the precombines");
        }

        // =========================================================================================================
        // fix-interior-move: TES::LoadInterior, from an interior to another

        // R21_engine.cpp's spec and watch
        re::WatchSpec loadInteriorSpec()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1096651, 2192047) };
            return { .binding = "TES::LoadInterior", .function = function.address(), .prologues = { "4053555657", "4C89442418", "4C89442418", "4053555657" } };
        }

        struct MoveState
        {
            const RE::TESObjectCELL* from = nullptr;
            std::uint32_t since = 0;
            std::uint32_t before = 0;
            bool isHome = false;
            int settled = 0;
            std::string outcome;
        };

        bool isLoaded()
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && !ui->GetMenuOpen("LoadingMenu") && player().GetParentCell() && player().Get3D();
        }

        Step interiorMove(Context& ctx)
        {
            constexpr int SETTLING_FRAMES = 90;
            constexpr std::uint32_t LOADING_FRAMES = 3000;
            auto& state = ctx.state<MoveState>();
            auto& watch = re::installWatch(loadInteriorSpec());
            const auto go = [&](const char* a_cell) {
                state.from = player().GetParentCell();
                state.since = ctx.frame();
                state.settled = 0;
                state.before = watch.calls();
                RE::Console::ExecuteCommand(std::format("coc {}", a_cell).c_str());
            };
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::skip("no hook: " + watch.failure());
                }
                if (!player().GetParentCell()->IsInterior()) {
                    return Step::skip("start it in an interior (coc qasmoke)");
                }
                go("Vault81Entry");
                return Step::next();
            }
            state.settled = isLoaded() && player().GetParentCell() != state.from ? state.settled + 1 : 0;
            if (state.settled < SETTLING_FRAMES) {
                if (ctx.frame() - state.since < LOADING_FRAMES) {
                    return Step::next();
                }
                return Step::fail(state.isHome ? "coc qasmoke didn't arrive" : "coc Vault81Entry didn't arrive");
            }
            if (!state.isHome) {
                const auto calls = watch.recent();
                const auto* here = player().GetParentCell();
                const auto count = watch.calls() - state.before;
                ctx.note("TES::LoadInterior", std::format("{} calls", count));
                if (!count || calls.empty()) {
                    state.outcome = "the engine never called LoadInterior";
                } else if (calls.back().args[0] != reinterpret_cast<std::uint64_t>(RE::TES::GetSingleton())) {
                    state.outcome = "it wasn't called on TES";
                } else if (calls.back().args[1] != reinterpret_cast<std::uint64_t>(here)) {
                    state.outcome = "its cell isn't the one the player came to";
                }
                state.isHome = true;
                go("qasmoke");
                return Step::next();
            }
            return state.outcome.empty() ? Step::pass("called on TES with the cell the player came to") : Step::fail(state.outcome);
        }
    }

    REBENCH_PROBE("R22", "fix-surface-geometry", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "hknpShape::BuildSurfaceGeometry of a box and a sphere of the probe's own into an hkGeometry: triangles of its vertices, with the shape's known size and in "
                "the engine's box of it",
        },
        surfaceGeometry);

    REBENCH_PROBE("R22", "fix-synchronized-scene", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "BGSSynchronizedAnimationManager::IsReferenceInSynchronizedScene reads a handle through its address: a scene of the probe's own has the settler and not the player",
        },
        synchronizedScene);

    REBENCH_PROBE("R22", "fix-precipitation", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Precipitation's occlusionCamera, occlusionCuller and particles, by the RTTI of what they point to",
        },
        precipitation);

    REBENCH_PROBE("R22", "fix-physics-interface", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "hkbPhysicsInterface's virtuals on the cell's own: GetGravity pulls down, IsCollisionEnabled follows the collision layers",
        },
        physicsInterface);

    REBENCH_PROBE("R22", "fix-perk-entries", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "BGSPerkEntry::FillExtraForms gives each entry point's form arguments to the condition parameters, as the engine's table of them says; EvaluateConditions of the "
                "owner alone answers as the entry's condition of the player",
        },
        perkEntries);

    REBENCH_PROBE("R22", "fix-fast-travel", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2000,
            .byName = true,
            .description = "MOVES THE PLAYER: PlayerCharacter::QueueFastTravel to a reference of the probe's own 400 units ahead; the player comes to it",
        },
        fastTravel);

    REBENCH_PROBE("R22", "fix-hud-queue", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "ShowPerkVaultBoyOnHUD sends HUDPerkVaultBoyData with a perk's clip and sound; DialogueMenuUtils::SetButtonText and ShowButtons queue their messages for the "
                "closed dialogue menu",
        },
        hudQueue);

    REBENCH_PROBE("R22", "fix-script-vm", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "GameVM::EndSaveLoad and DumpRunningStacksToLog on a VM the probe froze: each leaves it running",
        },
        scriptVm);

    REBENCH_PROBE("R22", "fix-first-game", Safety::Mutating,
        {
            .kind = Kind::Load,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Main::DoBeforeNewOrLoad as the session's first way into a game called it (the console's coc or load), with the data loaded; a later call does nothing",
            .atLoad =
                [] {
                    watchFirstGame(true);
                },
        },
        firstGameStep);

    REBENCH_PROBE("R22", "fix-actor-calls", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description =
                "On a settler of the probe's own: UnregisterRadioReceiver, hkbBehaviorGraph::setActiveGeneratorLocalTime on a clip that plays, TESNPC::AddHeadPart on its "
                "record (put back), PowerArmor::InitiatePowerArmorEnter",
        },
        actorCalls);

    REBENCH_PROBE("R22", "fix-skin-parts", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description =
                "A settler of the probe's own dresses and puts a hat on: the engine's calls of BipedAnim::HideShowSkinParts, and of HideHeadExtraGeometry where it calls it",
        },
        skinParts);

    REBENCH_PROBE("R22", "fix-water-ref", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description =
                "A water activator the probe places: RemoveWaterRefFromWaterSystem takes it out and AddWaterRefToWaterSystem gives it back, through TESWaterSystem's RemoveWater "
                "and AddWater",
        },
        waterReference);

    REBENCH_PROBE("R22", "fix-cross-fade", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "ImageSpaceModifierInstanceForm::StopCrossFade with a cross fade of the probe's own: the current one becomes the previous one",
        },
        crossFade);

    REBENCH_PROBE("R22", "fix-pipboy-holotape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "PipboyInventoryMenu::PlayHolotape on the current holotape while it plays: it turns its scene's pause over, and the probe stops it",
        },
        pipboyHolotape);

    REBENCH_PROBE("R22", "fix-combined-preload", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "exterior" },
            .frameBudget = 5,
            .description = "BGSCombinedCellGeometryDB::RequestPreload gives a load task for a cell with combined meshes and none for a cell that isn't there",
        },
        combinedPreload);

    REBENCH_PROBE("R22", "fix-interior-move", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 7000,
            .byName = true,
            .description = "LEAVES THE CELL: coc Vault81Entry from an interior, coc qasmoke after: TES::LoadInterior is called on TES with the cell the player comes to",
        },
        interiorMove);
}
