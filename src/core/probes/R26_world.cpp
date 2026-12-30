// Round 26 (R26), world: the player's controller, map markers, camera and held activation, a healing command, the task queue
// flushed, textures, an effect shader and debris on objects of the probe's own, and navmesh portals; and what a theft and a new
// level do, which run only by name.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/ActorUtils.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSTempEffect.h"
#include "RE/Bethesda/BSVisit.h"
#include "RE/Bethesda/FavoritesManager.h"
#include "RE/Bethesda/FormFactory.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/NavMesh.h"
#include "RE/Bethesda/TaskQueueInterface.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/NetImmerse/NiTexture.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_world
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::isNear;
        using r26_common::LANDED;

        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t TOOLBOX = 0x1930B;
        constexpr std::uint32_t CODSWORTH = 0x179FF;

        struct Run
        {
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle object;
            RE::ObjectRefHandle pin;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::TESEffectShader* shader = nullptr;
            std::size_t debris = 0;
            std::uint32_t debrisID = 0;
            Checks checks;
        };

        Step finish(Context& ctx, Run& a_run, std::optional<Step> a_outcome = std::nullopt)
        {
            a_run.checks.report(ctx);
            removeSettler(ctx, a_run.settler);
            removeSettler(ctx, a_run.object);
            removeSettler(ctx, a_run.pin);
            return a_outcome ? *a_outcome : a_run.checks.result();
        }

        RE::ObjectRefHandle placeAhead(Context& ctx, RE::TESBoundObject& a_base, const float a_ahead)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::NiPoint3 position = player.data.location;
            position.x += std::sin(player.data.angle.z + 0.5F) * a_ahead;
            position.y += std::cos(player.data.angle.z + 0.5F) * a_ahead;
            position.z += 20.0F;
            const auto handle = f4cf::game::placeInWorld(a_base, position, 0.0F);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        /**
         * The player: what his controller stood on, his map markers, and on flat the third person state pushed over his view.
         */
        void checkPlayer(Checks& a_checks, RE::PlayerCharacter& a_player)
        {
            auto* controller = a_player.currentProcess->middleHigh->charController.get();
            if (controller) {
                const bool stood = controller->supportBody || controller->bumpedBody || controller->bumpedCharCollisionObject;
                controller->ClearPreviousStepCachedData();
                const bool left = controller->supportBody || controller->bumpedBody || controller->bumpedCharCollisionObject;
                a_checks.that(stood && !left, "bhkCharacterController::ClearPreviousStepCachedData", std::format("bodies kept {}, after {}", stood, left));
            } else {
                a_checks.that(false, "bhkCharacterController::ClearPreviousStepCachedData", "the player has no controller");
            }

            a_player.UpdateMapMarkerArray();
            auto& markers = a_player.currentMapMarkers;
            const auto had = markers.size();
            if (markers.empty()) {
                markers.push_back(a_player.GetHandle());
            }
            const auto before = markers.size();
            a_player.ClearMapMarkerArray();
            const auto after = markers.size();
            a_player.UpdateMapMarkerArray();
            a_checks.that(before > 0 && after == 0,
                "PlayerCharacter::ClearMapMarkerArray",
                std::format("{} markers ({} of the game's) to {}, {} updated", before, had, after, markers.size()));

            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto state = camera->currentState;
            camera->StartTempForced3rdPerson();
            const auto forced = camera->currentState;
#ifdef ENABLE_FALLOUT_VR
            const bool right = forced == state;
            constexpr std::string_view EXPECTED = "VR keeps its state";
#else
            const bool right = forced && forced->id == RE::CameraState::k3rdPerson;
            constexpr std::string_view EXPECTED = "third person";
            if (forced != state) {
                if (auto* left = camera->PopState()) {
                    camera->SetState(left);
                }
            }
#endif
            const bool back = camera->currentState == state;
            a_checks.that(right && back,
                "PlayerCamera::StartTempForced3rdPerson",
                std::format("{}: state {} to {}, back {}", EXPECTED, state ? std::to_underlying(state->id.get()) : -1, forced ? std::to_underlying(forced->id.get()) : -1, back));
        }

        /**
         * A queued task waits until ForceFlushQueues runs it.
         */
        void checkFlush(Checks& a_checks, RE::Actor& a_actor)
        {
            auto* tasks = RE::TaskQueueInterface::GetSingleton();
            const auto fly = [&] {
                return static_cast<std::uint32_t>(a_actor.flyState);
            };
            tasks->ForceFlushQueues();
            tasks->QueueActorSetFlyState(&a_actor, LANDED);
            const auto queued = fly();
            tasks->ForceFlushQueues();
            const auto flushed = fly();
            tasks->QueueActorSetFlyState(&a_actor, 0);
            tasks->ForceFlushQueues();
            a_checks.that(queued == 0 && flushed == LANDED && fly() == 0,
                "TaskQueueInterface::ForceFlushQueues",
                std::format("fly state {} while queued, {} flushed, {} put back", queued, flushed, fly()));
        }

        /**
         * Portals of a navmesh of its own: closed is a swap to triangle 0xFFFF in portalSwaps, open is no entry.
         */
        void checkPortals(Checks& a_checks)
        {
            auto* factory = RE::ConcreteFormFactory<RE::NavMesh>::GetFormFactory();
            auto* form = factory ? factory->Create() : nullptr;
            if (!form) {
                a_checks.that(false, "BSNavmesh::DisablePortal", "no navmesh could be made");
                return;
            }
            RE::BSNavmesh& mesh = *form;
            mesh.triangles.resize(4);
            constexpr std::uint32_t KEY = (2 << 2) | 1;
            const auto swapOf = [&]() -> std::int64_t {
                const auto found = mesh.portalSwaps.find(KEY);
                return found != mesh.portalSwaps.end() ? static_cast<std::int64_t>(found->second) : -1;
            };
            const auto none = swapOf();
            mesh.DisablePortal(2, 1);
            const auto closed = swapOf();
            mesh.ReenablePortal(2, 1);
            const auto open = swapOf();
            a_checks.that(none == -1 && closed >> 2 == 0xFFFF, "BSNavmesh::DisablePortal", std::format("swap {:X} to {:X}", none, closed));
            a_checks.that(open == -1, "BSNavmesh::ReenablePortal", std::format("swap {:X}", open));
        }

        std::vector<RE::BSGeometry*> shapesOf(RE::NiAVObject* a_root)
        {
            std::vector<RE::BSGeometry*> shapes;
            RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                shapes.push_back(a_geometry);
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return shapes;
        }

        RE::BSShaderProperty* shaderOf(RE::BSGeometry& a_shape)
        {
            auto* property = a_shape.GetRuntimeData().properties[1].get();
            return property && className(property) == "BSLightingShaderProperty" ? static_cast<RE::BSShaderProperty*>(property) : nullptr;
        }

        /**
         * The full textures of the settler's shapes: none of their diffuse textures is left above its lowest wanted mip.
         */
        void checkTextures(Checks& a_checks, RE::Actor& a_actor)
        {
            const auto count = [&] {
                int textures = 0;
                int coarse = 0;
                for (auto* shape : shapesOf(a_actor.Get3D())) {
                    auto* shader = shaderOf(*shape);
                    auto* material = shader ? static_cast<RE::BSLightingShaderMaterialBase*>(shader->material) : nullptr;
                    auto* texture = material && material->diffuseTexture ? material->diffuseTexture->rendererTexture : nullptr;
                    if (texture) {
                        ++textures;
                        coarse += texture->currentMipLevel > 0 ? 1 : 0;
                    }
                }
                return std::pair{ textures, coarse };
            };
            const auto before = count();
            RE::Main::ForceUpgradeTextures(a_actor.Get3D(), false, true);
            const auto after = count();
            a_checks.that(after.first > 0 && after.second == 0,
                "Main::ForceUpgradeTextures",
                std::format("{} of {} diffuse textures without their first mip, {} of {} after", before.second, before.first, after.second, after.first));
        }

        /**
         * The debris and particle effects of the cells, where SpawnDebris' effects come in through the task queue.
         */
        std::size_t debrisEffects()
        {
            auto* lists = RE::ProcessLists::GetSingleton();
            const RE::BSAutoLock lock{ lists->globalEffectsLock };
            return static_cast<std::size_t>(std::ranges::count_if(lists->globalTempEffects, [](const auto& a_effect) {
                const auto name = className(a_effect.get());
                return name == "BSTempEffectDebris" || name == "BSTempEffectParticle";
            }));
        }

        /**
         * The first debris of the game with pieces, spawned at the settler.
         */
        std::uint32_t spawnDebris(RE::Actor& a_actor)
        {
            RE::NiPoint3 position = a_actor.data.location;
            position.z += 80.0F;
            for (auto* debris : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSDebris>()) {
                if (debris) {
                    debris->SpawnDebris(a_actor.parentCell, position, 3, 1.0F, nullptr);
                    return debris->GetFormID();
                }
            }
            return 0;
        }

        RE::ShaderReferenceEffect* shaderEffectOf(const RE::ObjectRefHandle& a_target, const RE::TESEffectShader* a_shader)
        {
            RE::ShaderReferenceEffect* found = nullptr;
            RE::ProcessLists::GetSingleton()->ForEachShaderEffect([&](RE::ShaderReferenceEffect* a_effect) {
                if (a_effect->target == a_target && a_effect->effectData == a_shader) {
                    found = a_effect;
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        /**
         * The player sent to heal the settler: the player's stimpak, the actor doing the command, and its end. The command crashes
         * the game on a target nothing heals: the settler has the stimpak's keyword for it.
         */
        void checkHeal(Checks& a_checks, RE::PlayerCharacter& a_player, RE::Actor& a_actor)
        {
            const r26_common::LentStimpakKeyword keyword(*a_actor.GetNPC());
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            f4cf::game::addToInventory(a_player, *stimpak, 2);
            if (RE::ActorUtils::GetHealObjectForTarget(a_actor, false) != stimpak) {
                a_checks.that(false, "PlayerCharacter::StartCommandHealTarget", "the stimpak doesn't heal the settler: not called");
                return;
            }
            const auto had = a_player.GetInventoryObjectCount(stimpak);
            a_player.StartCommandHealTarget(a_actor);
            const auto has = a_player.GetInventoryObjectCount(stimpak);
            const auto* doing = a_player.GetActorDoingPlayerCommand();
            const bool finished = doing == nullptr;
            a_player.actorDoingPlayerCommand = a_actor.GetActorHandle();
            const bool set = a_player.GetActorDoingPlayerCommand() == &a_actor;
            a_player.FinishCommandHealTarget();
            const bool cleared = a_player.GetActorDoingPlayerCommand() == nullptr;
            a_checks.that(has == had - 1 && (doing == &a_actor || finished),
                "PlayerCharacter::StartCommandHealTarget",
                std::format("{} stimpaks to {}, the settler is on it {}, done at once {}", had, has, doing == &a_actor, finished));
            a_checks.that(set && cleared, "PlayerCharacter::FinishCommandHealTarget", std::format("the command's actor set {}, cleared {}", set, cleared));
        }

        Step world(Context& ctx)
        {
            auto& run = ctx.state<Run>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                run.object = placeAhead(ctx, *RE::TESForm::GetFormByID<RE::TESObjectCONT>(TOOLBOX), 200.0F);
                run.pin = placeAhead(ctx, *pin, 150.0F);
                return run.settler && run.object && run.pin ? Step::next() : finish(ctx, run, Step::fail("the settler, the toolbox or the pin wasn't placed"));
            }
            const auto settler = run.settler.get();
            const auto object = run.object.get();
            auto* actor = settler ? settler->As<RE::Actor>() : nullptr;
            if (!actor || !object) {
                return finish(ctx, run, Step::fail("the settler or the toolbox is gone"));
            }
            if (run.phase == 0) {
                if (!actor->Get3D() || !object->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh || ctx.step() < 40) {
                    return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("their 3D never loaded"));
                }
                checkPlayer(run.checks, player);
                checkFlush(run.checks, *actor);
                checkPortals(run.checks);
                checkTextures(run.checks, *actor);
                run.debris = debrisEffects();
                run.debrisID = spawnDebris(*actor);
                checkHeal(run.checks, player, *actor);

                const auto held = player.loopingActivateRef;
                const auto had = player.GetInventoryObjectCount(pin);
                player.loopingActivateRef = run.pin;
                player.DoLoopingActivate();
                player.loopingActivateRef = held;
                const auto has = player.GetInventoryObjectCount(pin);
                run.checks.that(has == had + 1, "PlayerCharacter::DoLoopingActivate", std::format("the held pin is picked up: {} to {}", had, has));

                for (auto* shader : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESEffectShader>()) {
                    if (shader) {
                        run.shader = shader;
                        break;
                    }
                }
                if (run.shader) {
                    actor->ApplyEffectShader(run.shader, 20.0F);
                }
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            if (run.phase == 1) {
                const auto effects = debrisEffects();
                if (effects <= run.debris && ctx.step() - run.since < 60) {
                    return Step::next();
                }
                run.checks.that(effects > run.debris && effects <= run.debris + 6,
                    "BGSDebris::SpawnDebris",
                    std::format("{:08X}: {} debris effects to {} after {} frames", run.debrisID, run.debris, effects, ctx.step() - run.since));
                run.phase = 2;
            }
            const auto* effect = run.shader ? shaderEffectOf(run.settler, run.shader) : nullptr;
            if ((!effect || !effect->effectShaderData) && ctx.step() - run.since < 120) {
                return Step::next();
            }
            if (effect && effect->effectShaderData) {
                int before = 0;
                int after = 0;
                const auto shapes = shapesOf(object->Get3D());
                for (auto* shape : shapes) {
                    const auto* shader = shaderOf(*shape);
                    before += shader && shader->effectData == effect->effectShaderData ? 1 : 0;
                }
                run.shader->StartEffectShader(object->Get3D(), effect->effectShaderData, false);
                for (auto* shape : shapes) {
                    const auto* shader = shaderOf(*shape);
                    after += shader && shader->effectData == effect->effectShaderData ? 1 : 0;
                }
                run.checks.that(before == 0 && after > 0,
                    "TESEffectShader::StartEffectShader",
                    std::format("{:08X} on {} of the toolbox's {} shapes, {} before", run.shader->GetFormID(), after, shapes.size(), before));
            } else {
                run.checks.that(false, "TESEffectShader::StartEffectShader", "the settler got no effect shader to take the data of");
            }
            return finish(ctx, run);
        }

        REBENCH_PROBE("R26", "world-things", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "the player's controller, map markers, camera state and held activation; a settler of its own healed by command, his textures and debris; a "
                               "queued task flushed; portals of a navmesh of its own; an effect shader on a toolbox",
            },
            [](Context& ctx) -> Step {
                return world(ctx);
            });

        /**
         * A theft from Codsworth, a unique NPC, with a settler of its own in sight: the player's count of thefts goes up. It leaves a crime, so it runs only by
         * name.
         */
        REBENCH_PROBE("R26", "world-steal-alarm", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 450,
                .byName = true,
                .description = "StealAlarm of three pins of Codsworth's, in front of a settler of its own: the player's count of thefts goes up by three",
            },
            [](Context& ctx) -> Step {
                auto& run = ctx.state<Run>();
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
                if (ctx.step() == 0) {
                    run.settler = placeSettler(ctx);
                    run.pin = placeAhead(ctx, *pin, 150.0F);
                    return run.settler && run.pin ? Step::next() : finish(ctx, run, Step::fail("the settler or the pin wasn't placed"));
                }
                const auto settler = run.settler.get();
                const auto item = run.pin.get();
                auto* actor = settler ? settler->As<RE::Actor>() : nullptr;
                if (!actor || !item || !actor->Get3D() || ctx.step() < 120) {
                    return ctx.step() < 400 ? Step::next() : finish(ctx, run, Step::fail("the settler's 3D never loaded"));
                }
                RE::BGSObjectInstance instance{ pin, nullptr };
                const auto before = player.crimeCounts[0];
                player.StealAlarm(item.get(), &instance, 3, 7, RE::TESForm::GetFormByID(CODSWORTH), false);
                const auto after = player.crimeCounts[0];
                run.checks.that(after == before + 3, "Actor::StealAlarm", std::format("the player's thefts {} to {}", before, after));
                return finish(ctx, run);
            });

        /**
         * What a new level brings, without one: the trainings of the level start at none and the lost health is back. It rolls
         * leveled items anew, so it runs only by name.
         */
        REBENCH_PROBE("R26", "world-level-up", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .byName = true,
                .description = "FinishLevelUp of the player: no training of this level is left counted, and lost health and action points are back",
            },
            [](Context& ctx) -> Step {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto* values = RE::ActorValue::GetSingleton();
                const auto lost = [&](RE::ActorValueInfo& a_value) {
                    return player.GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, a_value);
                };
                const bool god = player.IsGodMode(); // nothing is lost in it
                RE::PlayerCharacter::SetGodMode(false);
                player.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->health, -5.0F);
                player.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *values->actionPoints, -5.0F);
                player.skillTrainingsThisLevel = 3;
                const float health = lost(*values->health);
                const float points = lost(*values->actionPoints);
                player.FinishLevelUp();
                RE::PlayerCharacter::SetGodMode(god);
                Checks checks;
                // of a player who was hurt before, the engine's restoring leaves some hundredths
                constexpr float LEFT = 0.1F;
                // no restoring gives back the health that radiation holds: a thousandth of all of it for each rad
                const float held = -player.GetActorValue(*values->rads) / 1000.0F * player.GetPermanentActorValue(*values->health);
                checks.that(player.skillTrainingsThisLevel == 0 && health < -4.0F && isNear(lost(*values->health), held, LEFT) && isNear(lost(*values->actionPoints), 0.0F, LEFT),
                    "PlayerCharacter::FinishLevelUp",
                    std::format("trainings 3 to {}, health lost {} to {} ({} held by radiation), action points {} to {}",
                        player.skillTrainingsThisLevel,
                        health,
                        lost(*values->health),
                        held,
                        points,
                        lost(*values->actionPoints)));
                checks.report(ctx);
                return checks.result();
            });
    }
}
