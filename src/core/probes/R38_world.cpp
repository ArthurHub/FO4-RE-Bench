// The ray's hit, the highlight, the reactions of factions and VR's room, each seen through something the function
// doesn't give back itself.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/ActorKnowledge.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/CollisionLayers.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/ImageSpaceEffect.h"
#include "RE/Bethesda/ImageSpaceManager.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/UI.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Bethesda/bhkPickData.h"
#ifdef ENABLE_FALLOUT_VR
#include "RE/Bethesda/VRWorldData.h"
#endif

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"
#include "core/re/RayTarget.h"

namespace re_bench::probe::r38_world
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::className;

        // ------------------------------------------------------------------------------------------------------ a ray's hit

        struct PickState
        {
            Phase phase;
            RE::ObjectRefHandle box;
            RE::NiPoint3 middle;
        };

        /**
         * A container of the probe's own in the air, and two rays through its middle along x, one started twice as far away. The place the
         * fraction gives has to be the same for both, on the side of the box the rays come from; a third ray above the box must not name it.
         * Fails for a fraction of anything else (the two would give two places), for one counted from the end, and for an object that isn't
         * the container's.
         */
        void rays(Tally& a_tally, RE::bhkWorld& a_world, RE::TESObjectREFR& a_box, const RE::NiPoint3& a_middle)
        {
            constexpr float NEAR_START = 200.0f;
            constexpr float FAR_START = 400.0f;
            constexpr float BEHIND = 200.0f;

            struct Hit
            {
                bool isHit = false;
                float x = 0.0f;
                float fraction = 0.0f;
                RE::NiAVObject* object = nullptr;
            };

            const auto cast = [&](const float a_distance, const float a_above) {
                const RE::NiPoint3 from{ a_middle.x - a_distance, a_middle.y, a_middle.z + a_above };
                const RE::NiPoint3 to{ a_middle.x + BEHIND, a_middle.y, a_middle.z + a_above };
                RE::bhkPickData data;
                data.SetStartEnd(from, to);
                data.collisionFilter.filter = RE::CollisionLayers::ITEM_PICK_FILTER;
                Hit hit{ .isHit = a_world.PickObject(data) && data.HasHit() };
                if (hit.isHit) {
                    hit.fraction = data.GetHitFraction();
                    hit.x = from.x + hit.fraction * (to.x - from.x);
                    hit.object = data.GetNiAVObject();
                }
                return hit;
            };
            const auto half = (a_box.GetObjectReference()->boundData.boundMax.x - a_box.GetObjectReference()->boundData.boundMin.x) / 2.0f;
            const auto close = cast(NEAR_START, 0.0f);
            const auto far_ = cast(FAR_START, 0.0f);
            const auto above = cast(NEAR_START, 300.0f);
            const auto seen = [&] {
                return std::format("from {}: {} at {:.4f} (x {:.1f}); from {}: {} at {:.4f} (x {:.1f}); the box is {:.1f} to {:.1f}",
                    NEAR_START,
                    close.isHit,
                    close.fraction,
                    close.x,
                    FAR_START,
                    far_.isHit,
                    far_.fraction,
                    far_.x,
                    a_middle.x - half,
                    a_middle.x + half);
            };
            const bool isOnSide = close.x > a_middle.x - half - 5.0f && close.x < a_middle.x + 1.0f;
            a_tally.check("bhkPickData::GetHitFraction", close.isHit && far_.isHit && isOnSide && fEqual(close.x, far_.x, 1.0f) && far_.fraction > close.fraction + 0.05f, seen);
            const auto owner = [](RE::NiAVObject* a_object) {
                return a_object ? RE::TESObjectREFR::FindReferenceFor3D(a_object) : nullptr;
            };
            a_tally.pointer("bhkPickData::GetNiAVObject", owner(close.object), &a_box, seen);
            a_tally.pointer("bhkPickData::GetNiAVObject", owner(above.object) == &a_box ? &a_box : nullptr, static_cast<RE::TESObjectREFR*>(nullptr), [] {
                return std::string("for a ray above the box");
            });
        }

        Step pick(Context& ctx)
        {
            constexpr std::uint32_t LOADING = 240;
            constexpr std::uint32_t SETTLING = 20;
            auto& state = ctx.state<PickState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (state.phase.at == 0) {
                state.middle = player->data.location + RE::NiPoint3{ 0.0f, 0.0f, 900.0f };
                state.box = re::placeContainerAt(state.middle);
                const auto box = state.box.get();
                if (!box) {
                    return Step::skip("the cell has no container to copy");
                }
                ctx.ownRef(box->GetFormID());
                return state.phase.to(ctx, 1);
            }
            const auto box = state.box.get();
            if (!box) {
                return Step::fail("the container is gone");
            }
            if (state.phase.at == 1) {
                if (!box->Get3D()) {
                    if (state.phase.waited(ctx) < LOADING) {
                        return Step::next();
                    }
                    d_common::removeSettler(ctx, state.box);
                    return Step::fail("the container has no 3D");
                }
                return state.phase.to(ctx, 2);
            }
            if (state.phase.waited(ctx) < SETTLING) {
                return Step::next();
            }
            Tally tally;
            if (auto* world = player->GetParentCell() ? player->GetParentCell()->GetbhkWorld() : nullptr) {
                rays(tally, *world, *box, state.middle);
            }
            d_common::removeSettler(ctx, state.box);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "world-pick", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 400, .description = "Two rays of different lengths at a container of the probe's: where they hit and what" },
            [](Context& ctx) -> Step {
                return pick(ctx);
            });

        // ----------------------------------------------------------------------------------------------------- the highlight

        /**
         * The highlight switched on and off with a target of the probe's, seen at the image space effect that draws it and at the list of
         * targets. Fails when Enable and Disable are swapped, when Disable's argument doesn't decide what happens to the list, or when
         * ClearTargets keeps one or switches the effect off.
         */
        Step highlight(Context& ctx)
        {
            using namespace RE::VatsEffectControl;
            const auto* ui = RE::UI::GetSingleton();
            if (ui->GetMenuOpen("VATSMenu") || ui->GetMenuOpen("ExamineMenu") || ui->GetMenuOpen("WorkshopMenu")) {
                return Step::skip("a menu that highlights is open");
            }
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            auto* manager = RE::ImageSpaceManager::GetSingleton();
            const RE::ImageSpaceEffect* effect = nullptr;
            for (std::uint32_t i = 0; manager && i < manager->effectList.size(); ++i) {
                effect =
                    className(manager->effectList[static_cast<std::uint16_t>(i)]) == "ImageSpaceEffectVatsTarget" ? manager->effectList[static_cast<std::uint16_t>(i)] : effect;
            }
            if (!root || !effect || effect->isActive || !GetTargets().empty()) {
                return Step::skip("no 3D or no effect, or something is highlighted already");
            }
            Tally tally;
            const auto target = RE::VatsEffectTarget::Create(root);
            const auto seen = [&] {
                return std::format("the effect is {}, {} targets", effect->isActive ? "on" : "off", GetTargets().size());
            };
            // with nothing to highlight the effect stays off
            Enable(true, false);
            tally.answer("VatsEffectControl::Enable", effect->isActive, false, seen);
            Disable(false);
            AddTarget(target);
            Enable(true, false);
            tally.answer("VatsEffectControl::Enable", effect->isActive, true, seen);
            Disable(false);
            tally.check("VatsEffectControl::Disable", !effect->isActive && GetTargets().size() == 1, seen);
            Enable(true, false);
            ClearTargets();
            tally.check("VatsEffectControl::ClearTargets", GetTargets().empty() && target->QRefCount() == 1, seen);
            AddTarget(target);
            Enable(true, false);
            Disable(true);
            tally.check("VatsEffectControl::Disable", !effect->isActive && GetTargets().empty(), seen);
            // the color of the HUD again, which Enable's first argument took away
            AddTarget(target);
            Enable(false, false);
            Disable(true);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "world-highlight", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "The highlight of VATS and the workshop, by the effect that draws it and the list of its targets" },
            [](Context& ctx) -> Step {
                return highlight(ctx);
            });

        // ------------------------------------------------------------------------------------------------------ the factions

        struct ReactionState
        {
            Phase phase;
            RE::ObjectRefHandle settler;
        };

        /**
         * What every actor near the player remembers of how he stands to another. The probe marks each memory with a reaction, and the
         * function has to turn every one into "not known". Fails when it clears one actor's only, or another list.
         */
        Step reactions(Context& ctx)
        {
            constexpr std::uint32_t WAIT = 600;
            constexpr std::uint32_t NOT_KNOWN = 4;
            constexpr std::uint32_t MARK = 2;
            auto& state = ctx.state<ReactionState>();
            if (state.phase.at == 0) {
                state.settler = d_common::placeSettler(ctx);
                return state.phase.to(ctx, 1);
            }
            const auto forEachMemory = [](const auto& a_visit) {
                std::uint32_t actors = 0;
                std::uint32_t memories = 0;
                for (const auto& actor : r32_common::highActors()) {
                    auto* high = actor->currentProcess->high;
                    if (!high) {
                        continue;
                    }
                    const RE::BSAutoReadLock lock(high->knowledgeLock);
                    actors += high->knowledgeArray.empty() ? 0 : 1;
                    for (auto& entry : high->knowledgeArray) {
                        if (entry.second) {
                            a_visit(*entry.second);
                            ++memories;
                        }
                    }
                }
                return std::pair{ actors, memories };
            };
            const auto [actors, memories] = forEachMemory([](const RE::ActorKnowledge&) {
            });
            if (actors < 2 && state.phase.waited(ctx) < WAIT) {
                return Step::next();
            }
            Tally tally;
            if (memories > 0) {
                forEachMemory([](RE::ActorKnowledge& a_memory) {
                    a_memory.fightReaction = MARK;
                });
                RE::ProcessLists::GetSingleton()->ClearCachedFactionFightReactions();
                std::uint32_t left = 0;
                forEachMemory([&](const RE::ActorKnowledge& a_memory) {
                    left += a_memory.fightReaction != NOT_KNOWN ? 1 : 0;
                });
                ctx.note("memories", std::format("{} of {} actors", memories, actors));
                tally.check("ProcessLists::ClearCachedFactionFightReactions", left == 0, [&] {
                    return std::format("{} of {} memories keep a reaction", left, memories);
                });
            }
            d_common::removeSettler(ctx, state.settler);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R38", "world-reactions", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 900,
                .description = "Every actor's memory of how he stands to the others, marked and then cleared by the engine" },
            [](Context& ctx) -> Step {
                return reactions(ctx);
            });

#ifdef ENABLE_FALLOUT_VR
        // --------------------------------------------------------------------------------------------------------- VR's room

        /**
         * The headset's place in the room, worked out again after the room's origin was moved along each axis. The difference has to be that
         * step, scaled, along the room's own axis. Fails when it reads another origin, leaves the rotation out, or turns the wrong way
         * (unless the room isn't turned, which the note says).
         */
        void hmdOffset(Context& ctx, Tally& a_tally)
        {
            constexpr std::size_t OFFSET_AT = 0x14C;
            constexpr std::size_t ORIGIN_AT = 0x158;
            constexpr float STEP = 0.5f;
            auto* room = RE::VRWorldData::GetSingleton();
            if (!room) {
                return;
            }
            auto* bytes = reinterpret_cast<std::byte*>(room);
            auto& offset = *reinterpret_cast<RE::NiPoint3*>(bytes + OFFSET_AT);
            auto& origin = *reinterpret_cast<RE::NiPoint3*>(bytes + ORIGIN_AT);
            const auto& rotation = room->GetRoomRotation();
            const auto was = origin;
            room->UpdateHmdOffset();
            const auto before = offset;
            float scale = 0.0f;
            for (std::size_t axis = 0; axis < 3; ++axis) {
                origin = was;
                (axis == 0 ? origin.x : axis == 1 ? origin.y : origin.z) += STEP;
                room->UpdateHmdOffset();
                const auto moved = before - offset;
                const float length = std::sqrt(moved.x * moved.x + moved.y * moved.y + moved.z * moved.z);
                scale = axis == 0 ? length / STEP : scale;
                const auto& along = rotation[axis];
                const bool isAlong = fEqual(moved.x, along[0] * length, 0.01f * length + 0.001f) && fEqual(moved.y, along[1] * length, 0.01f * length + 0.001f) &&
                                     fEqual(moved.z, along[2] * length, 0.01f * length + 0.001f);
                a_tally.check("VRWorldData::UpdateHmdOffset", length > STEP * 0.5f && fEqual(length / STEP, scale, 0.01f * scale) && isAlong, [&] {
                    return std::format("axis {}: moved ({}, {}, {}), the room's axis is ({}, {}, {})", axis, moved.x, moved.y, moved.z, along[0], along[1], along[2]);
                });
            }
            origin = was;
            room->UpdateHmdOffset();
            ctx.note("room", std::format("scale {:.2f}, yaw {:.3f}", scale, room->GetYaw()));
        }

        /**
         * What the binding calls a geometry's alpha is the fade of the node that fades the geometry: BSFadeNode's currentFade and
         * currentDecalFade. A second value and the first one back; the material's own alpha has to stay.
         */
        void geometryFade(Tally& a_tally)
        {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            RE::BSGeometry* shape = nullptr;
            RE::BSFadeNode* fades = nullptr;
            if (root) {
                RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_shape) {
                    auto* property = static_cast<RE::BSShaderProperty*>(a_shape->QShaderProperty());
                    if (property && property->fadeNode && className(property->fadeNode) == "BSFadeNode" && property->fadeNode != a_shape->parent) {
                        shape = a_shape;
                        fades = property->fadeNode;
                        return RE::BSVisit::BSVisitControl::kStop;
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            if (!shape || !fades) {
                return;
            }
            const auto fade = [&]() -> float& {
                return fades->currentFade;
            };
            const auto decalFade = [&]() -> float& {
                return fades->currentDecalFade;
            };
            const float before = fade();
            const float decalBefore = decalFade();
            for (const float value : { 0.25f, 0.75f }) {
                static_cast<void>(RE::PlayerCharacter::SetGeometryFade(shape, value));
                a_tally.check("PlayerCharacter::SetGeometryFade", fEqual(fade(), value) && fEqual(decalFade(), value), [&] {
                    return std::format("asked for {}: the fade is {}, the decals' {}", value, fade(), decalFade());
                });
            }
            fade() = before;
            decalFade() = decalBefore;
        }

        REBENCH_PROBE("R38", "world-vr", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .description = "VR's room origin moved a step along each axis, and the fade of a shape of the player's" },
            [](Context& ctx) -> Step {
                Tally tally;
                hmdOffset(ctx, tally);
                geometryFade(tally);
                return tally.result(ctx);
            });
#endif
    }
}
