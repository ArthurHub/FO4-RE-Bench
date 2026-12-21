// Slice S8: detection and AI. The probes place a settler of their own, who is no enemy, and delete it again.

#include <cmath>
#include <numbers>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/GameSettings.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 1500;
        // what RequestDetectionLevels answers before the first check
        constexpr std::int16_t UNKNOWN_LEVEL = -1000;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        std::string text(const RE::NiPoint3& point)
        {
            return std::format("{:.1f} {:.1f} {:.1f}", point.x, point.y, point.z);
        }

        std::string text(const RE::DetectionLevels& levels)
        {
            return std::format("visual {}, sound {}", levels.visualLevel, levels.soundLevel);
        }

        /**
         * What the game's own condition function answers, by its name in the script function table. NaN without one.
         */
        float askCondition(const std::string_view name, RE::TESObjectREFR* subject, RE::TESForm* parameter)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, parameter, nullptr, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * The settler a probe placed, once its AI runs in full.
         */
        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its AI runs

            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::Actor* actor = nullptr;
            RE::AIProcess* process = nullptr;
            RE::HighProcessData* high = nullptr;
            RE::MiddleHighProcessData* middleHigh = nullptr;
        };

        /**
         * Places the settler in front of the player and facing it on the first call, then waits for its 3D and its high
         * process data. Nothing while it waits; an error text, or an empty one once it is ready.
         */
        std::optional<std::string> findActor(Context& ctx, PlacedActor& placed)
        {
            if (ctx.step() == 0) {
                constexpr float DISTANCE = 250.0f;
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                placed.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = placed.reference ? placed.reference->As<RE::Actor>() : nullptr;
            placed.process = placed.actor ? placed.actor->currentProcess : nullptr;
            placed.high = placed.process ? placed.process->high : nullptr;
            placed.middleHigh = placed.process ? placed.process->middleHigh : nullptr;
            if (placed.high && placed.middleHigh && placed.actor->Get3D()) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (placed.actor->GetHostileToActor(player) || placed.actor->IsInActiveCombat()) {
                    return "the settler is an enemy: is a mod changing its factions?";
                }
                ++placed.since;
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no AI after {} frames: actor {}, process {}", PLACING_FRAMES, placed.actor != nullptr, placed.process != nullptr);
            }
            return std::nullopt;
        }

        /**
         * Deletes the settler and answers with the probe's outcome.
         */
        Step finish(Context& ctx, PlacedActor& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
        }

        /**
         * A probe on a placed settler: check runs each frame from the one its AI runs, and answers when it is done.
         */
        template <class Check>
        Step withActor(Context& ctx, PlacedActor& placed, Check check)
        {
            const auto found = findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return finish(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : finish(ctx, placed, std::move(answer));
        }

        /**
         * The levels of the settler's detection of the player against its highest level and the GetDetected condition. The
         * detection threads may write between two reads, so a difference is asked again.
         */
        std::string compareLevels(RE::Actor& actor, RE::Actor& player, RE::DetectionLevels& levels)
        {
            std::string difference;
            for (int attempt = 0; attempt < 5; ++attempt) {
                levels = actor.RequestDetectionLevels(&player);
                const auto highest = actor.RequestDetectionLevel(&player);
                const float detected = askCondition("GetDetected", &actor, &player);
                const bool isDetected = levels.visualLevel > 0 || levels.soundLevel > 0;
                if (highest == (std::max)(levels.visualLevel, levels.soundLevel) && (detected > 0.5f) == isDetected && !std::isnan(detected)) {
                    return {};
                }
                difference = std::format("{}; RequestDetectionLevel {}, GetDetected {}", text(levels), highest, detected);
            }
            return difference;
        }

        /**
         * What CalculateDetectionFormula found against the two actors themselves. Empty when it fits.
         */
        std::string checkFormula(Context& ctx, RE::Actor& actor, RE::Actor& player)
        {
            RE::DetectionData data{};
            actor.CalculateDetectionFormula(player, data);
            const float light = player.currentProcess->GetActorLightLevel();
            const auto delta = player.data.location - actor.data.location;
            const float flatDistance = std::sqrt(delta.x * delta.x + delta.y * delta.y);
            ctx.note("formula", std::format("{}, type {}", text(data.detectionLevel), std::to_underlying(data.detectionType)));
            ctx.note("light, distance, angle", std::format("{:.2f}, {:.1f}, {:.2f}", data.lightLevel, data.targetDistance, data.targetAngle));
            ctx.note("in sight", std::format("{}, {}, location {}", data.LOS, data.LOS360, std::to_underlying(data.losLocation)));

            if (!common::fEqual(data.lightLevel, light)) {
                return std::format("the formula's light is {}, the player's {}", data.lightLevel, light);
            }
            if (data.visualDetectionDistance < data.targetDistance) {
                return std::format("the player is out of range: {} of {}", data.targetDistance, data.visualDetectionDistance);
            }
            // the engine scales the difference in height, which is small on one floor
            if (data.targetDistance < flatDistance - 1.0f || data.targetDistance > flatDistance + std::abs(delta.z) * 5.0f + 1.0f) {
                return std::format("the formula's distance is {}, the actors' {}", data.targetDistance, flatDistance);
            }
            if (data.targetSneaking && !player.IsSneaking()) {
                return "the formula has the player sneaking";
            }
            if (std::to_underlying(data.losLocation) < 0 || data.losLocation >= RE::ACTOR_LOS_LOCATION::kCount ||
                data.LOS360 != (data.losLocation != RE::ACTOR_LOS_LOCATION::kNone)) {
                return "losLocation and LOS360 don't fit";
            }
            if (data.detectionType == RE::DETECTION_TYPE::kNormal) {
                // the engine rounds the two levels up, and has -1 for 0
                const auto rounded = [](const float level) {
                    const auto up = static_cast<std::int16_t>(std::ceil(level));
                    return up == 0 ? static_cast<std::int16_t>(-1) : up;
                };
                if (data.detectionLevel.visualLevel != rounded(data.visualDetectionLevel) || data.detectionLevel.soundLevel != rounded(data.soundDetectionLevel)) {
                    return std::format("the levels are from {} and {}", data.visualDetectionLevel, data.soundDetectionLevel);
                }
                if (data.detectedLocation.GetDistance(player.data.location) > 1.0f) {
                    return "detected at " + text(data.detectedLocation);
                }
            }
            return {};
        }

        struct DetectionState
        {
            PlacedActor placed;
            bool forced = false;
        };

        /**
         * The process data's fields against the functions that read them and against what the actor does. Empty when they fit.
         */
        std::string checkProcess(Context& ctx, const PlacedActor& placed)
        {
            auto& actor = *placed.actor;
            auto& process = *placed.process;
            auto& high = *placed.high;
            auto& middleHigh = *placed.middleHigh;

            auto* package = process.GetPackageThatIsRunning();
            ctx.note("package", std::format("{}, procedure {}", className(package), process.GetProcedureIndexRunning()));
            if (package && package->GetFormType() != RE::ENUM_FORM_ID::kPACK) {
                return "the running package is no package";
            }
            if (!middleHigh.runOncePackage.package &&
                (package != process.currentPackage.package || process.GetProcedureIndexRunning() != process.currentPackage.currentProcedureIndex)) {
                return "the running package isn't the current one";
            }
            if (process.GetCharController() != middleHigh.charController.get() || !className(process.GetCharController()).starts_with("bhkChar")) {
                return "GetCharController gives " + className(process.GetCharController());
            }

            ctx.note("fade, voice, bump",
                std::format("{} at {:.2f}, {}, {}", std::to_underlying(high.fadeState), high.fadeAlpha, std::to_underlying(high.voiceState), std::to_underlying(high.bumped)));
            ctx.note("movement type", high.currentMovementType.typeName.c_str());
            if (high.fadeState > RE::HighProcessData::FADE_STATE::kOutDelete || high.fadeAlpha < 0.0f || high.fadeAlpha > 1.0f) {
                return "the fade doesn't read right";
            }
            if (high.voiceState > RE::HighProcessData::VOICE_STATE::kFail || high.bumped < RE::HighProcessData::BUMP_TYPE::kNone ||
                high.bumped > RE::HighProcessData::BUMP_TYPE::kBig) {
                return "the voice state or the bump doesn't read right";
            }

            const auto spot = actor.data.location;
            const auto seen = middleHigh.lastSeenPosition;
            process.SetLastSeenLocation(spot);
            const auto* asked = process.GetLastSeenLocation();
            const bool isSeen = asked == &middleHigh.lastSeenPosition && asked->GetDistance(spot) < 0.01f;
            process.SetLastSeenLocation(seen);
            if (!isSeen) {
                return "SetLastSeenLocation and GetLastSeenLocation aren't at lastSeenPosition";
            }

            const float stagger = high.staggerDirection;
            process.SetStaggerDirection(0.25f);
            const bool isStagger = common::fEqual(high.staggerDirection, 0.25f);
            process.SetStaggerDirection(stagger);
            const float speed = middleHigh.desiredSpeed;
            process.SetDesiredSpeed(12.5f);
            const bool isSpeed = common::fEqual(middleHigh.desiredSpeed, 12.5f);
            process.SetDesiredSpeed(speed);
            const float angle = middleHigh.rotation.z;
            process.SetDirection(0.5f);
            const bool isDirection = common::fEqual(middleHigh.rotation.z, 0.5f);
            process.SetDirection(angle);
            if (!isStagger || !isSpeed || !isDirection) {
                return std::format("set elsewhere: stagger {}, speed {}, direction {}", isStagger, isSpeed, isDirection);
            }

            process.ComputeLastTimeProcessed();
            const auto* calendar = RE::Calendar::GetSingleton();
            if (!calendar || !calendar->gameHour || !isClose(process.hourLastProcessed, calendar->gameHour->value, 0.01f)) {
                return std::format("ComputeLastTimeProcessed stamps hour {}", process.hourLastProcessed);
            }

            const RE::BGSEquipIndex INDEX{ 0 };
            if (process.GetCurrentAmmoCount(INDEX) != actor.GetCurrentAmmoCount(INDEX)) {
                return "GetCurrentAmmoCount isn't the actor's";
            }
            if (actor.biped) {
                const auto* bone = process.GetWeaponBone(actor, actor.biped, INDEX);
                ctx.note("weapon bone", bone ? bone->name.c_str() : "none");
                if (bone && !re::rttiName(bone)) {
                    return "GetWeaponBone gives no object";
                }
            }
            if (package) {
                const float radius = package->GetPackageRadiusActorToLocation(&actor, false);
                ctx.note("package location", std::format("{}, radius {}", text(package->GetLocationCoord(&actor)), radius));
                if (!std::isfinite(radius) || radius < 0.0f) {
                    return "the package's radius is none";
                }
            }
            return {};
        }

        /**
         * A noise of the settler's, which only others could hear, against the event the process keeps. Empty when it fits.
         */
        std::string checkNoise(const PlacedActor& placed)
        {
            constexpr std::int32_t LEVEL = 1;
            const auto spot = placed.actor->data.location + RE::NiPoint3(3.0f, 5.0f, 7.0f);
            placed.process->SetActorsDetectionEvent(placed.actor, spot, LEVEL, placed.actor);
            const auto* event = placed.process->GetActorsDetectionEvent();
            if (!event || event != placed.high->actorsGeneratedDetectionEvent) {
                return "the process keeps no detection event";
            }
            if (event->actionValue != LEVEL || event->location.GetDistance(spot) > 0.01f || !(event->ref == placed.handle)) {
                return std::format("the event is level {} at {}", event->actionValue, text(event->location));
            }
            return isClose(event->timeStamp.timeStamp, RE::AITimer::fTimer(), 0.001f)
                       ? ""
                       : std::format("the event is from {}, fTimer is {}", event->timeStamp.timeStamp, RE::AITimer::fTimer());
        }

        /**
         * Whether what the settler knows has an entry for the player, by the form ID.
         */
        bool knowsPlayer(const RE::HighProcessData& high)
        {
            const auto player = RE::PlayerCharacter::GetSingleton()->GetFormID();
            return std::ranges::any_of(high.knowledgeArray, [&](const auto& entry) {
                return entry.first == player && className(entry.second.get()) == "ActorKnowledge";
            });
        }

        struct ProcessState
        {
            PlacedActor placed;
            float clock = 0.0f;
            bool checked = false;
        };
    }

    REBENCH_PROBE("S8", "detection", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler's detection levels of the player agree with RequestDetectionLevel and the GetDetected condition; the formula's light, distance and levels "
                           "fit; ForceDetect makes it 100",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<DetectionState>();
            return withActor(ctx, state.placed, [&] {
                // the detection threads need some frames for the first check
                constexpr std::uint32_t MOST_FRAMES = 400;
                auto& actor = *state.placed.actor;
                auto* player = RE::PlayerCharacter::GetSingleton();
                RE::DetectionLevels levels;
                if (const auto difference = compareLevels(actor, *player, levels); !difference.empty()) {
                    return Step::fail(difference);
                }
                if ((std::max)(levels.visualLevel, levels.soundLevel) == UNKNOWN_LEVEL) {
                    return state.placed.since < MOST_FRAMES ? Step::next() : Step::fail("the settler never checked the player");
                }
                ctx.note("levels", text(levels));
                if (const auto wrong = checkFormula(ctx, actor, *player); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                actor.ForceDetect(player, true, 5.0f);
                if (const auto difference = compareLevels(actor, *player, levels); !difference.empty()) {
                    return Step::fail("forced: " + difference);
                }
                ctx.note("forced", text(levels));
                return levels.visualLevel == 100 && levels.soundLevel == 100 ? Step::pass() : Step::fail("ForceDetect didn't make it 100");
            });
        });

    REBENCH_PROBE("S8", "light-level", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the light level set on a settler's process is HighProcessData::lightLevel, and the GetLightLevel condition rises with it",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                auto& process = *placed.process;
                ctx.note("light", std::format("{:.2f}", process.GetActorLightLevel()));
                float answers[2]{};
                constexpr float LEVELS[2]{ 10.0f, 80.0f };
                for (int i = 0; i < 2; ++i) {
                    process.SetActorLightLevel(LEVELS[i]);
                    if (!common::fEqual(placed.high->lightLevel, LEVELS[i]) || !common::fEqual(process.GetActorLightLevel(), LEVELS[i])) {
                        return Step::fail(std::format("set to {}, lightLevel is {}, GetActorLightLevel {}", LEVELS[i], placed.high->lightLevel, process.GetActorLightLevel()));
                    }
                    answers[i] = askCondition("GetLightLevel", placed.actor, nullptr);
                }
                ctx.note("GetLightLevel", std::format("{:.2f}, {:.2f}", answers[0], answers[1]));
                return answers[1] > answers[0] ? Step::pass() : Step::fail("the condition doesn't follow the light level");
            });
        });

    REBENCH_PROBE("S8", "process-data", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description =
                "a settler's HighProcessData and AIProcess functions agree with each other, with its packages, the calendar, a noise it makes, and its distance from the player",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<ProcessState>();
            return withActor(ctx, state.placed, [&] {
                constexpr std::uint32_t SETTLING_FRAMES = 30;
                constexpr std::uint32_t MOST_FRAMES = 400;
                const auto& placed = state.placed;
                if (placed.since < SETTLING_FRAMES) {
                    state.clock = RE::AITimer::fTimer();
                    return Step::next();
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!state.checked) {
                    if (const auto wrong = checkProcess(ctx, placed); !wrong.empty()) {
                        return Step::fail(wrong);
                    }
                    if (const auto wrong = checkNoise(placed); !wrong.empty()) {
                        return Step::fail(wrong);
                    }
                    state.checked = true;
                }
                // the engine writes these from time to time
                (void)placed.actor->RequestDetectionLevel(player);
                const auto delta = player->data.location - placed.actor->data.location;
                const float distance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
                const float kept = std::sqrt((std::max)(placed.high->distanceSqFromPlayer, 0.0f));
                const float clock = RE::AITimer::fTimer();
                if (!knowsPlayer(*placed.high) || !isClose(kept, distance, distance * 0.2f) || clock <= state.clock) {
                    if (placed.since < MOST_FRAMES) {
                        return Step::next();
                    }
                    return Step::fail(
                        std::format("knows the player {}, distance {:.1f} of {:.1f}, clock {} after {}", knowsPlayer(*placed.high), kept, distance, clock, state.clock));
                }
                ctx.note("distance", std::format("{:.1f} of {:.1f}", kept, distance));
                return Step::pass();
            });
        });

    REBENCH_PROBE("S8", "actor-state", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a fresh settler's handle, health, crippled limbs and anger; unarmed is not melee; the player's line of sight to it is the GetLineOfSight condition's",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                auto& actor = *placed.actor;
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (actor.GetActorHandle().native_handle() != placed.handle.native_handle()) {
                    return Step::fail("GetActorHandle gives another handle");
                }
                if (!isClose(actor.GetHealthPercent(), 1.0f, 0.001f)) {
                    return Step::fail(std::format("its health is {}", actor.GetHealthPercent()));
                }
                if (actor.IsAngryWithPlayer() || RE::CombatFormulas::GetNumCrippledAttackConditions(actor) != 0) {
                    return Step::fail("a fresh settler is angry or crippled");
                }
                if (!common::fEqual(actor.GetDesirability(nullptr, nullptr), 0.0f)) {
                    return Step::fail("no object is desired");
                }
                const bool isUnarmed = RE::CombatUtilities::IsActorUsingUnarmed(&actor);
                ctx.note("unarmed", std::to_string(isUnarmed));
                if (isUnarmed && actor.GetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }) != 0) {
                    return Step::fail("unarmed, with ammo loaded");
                }
                const bool isPathing = actor.IsPathing();
                ctx.note("pathing, valid", std::format("{}, {}", isPathing, actor.IsPathValid()));
                bool isTraced = false;
                const bool isInSight = player->HasLOSToTarget(&actor, isTraced);
                const float condition = askCondition("GetLineOfSight", player, &actor);
                ctx.note("in sight, traced, condition", std::format("{}, {}, {}", isInSight, isTraced, condition));
                if (std::isnan(condition) || (condition > 0.5f) != isInSight || (isInSight && !isTraced)) {
                    return Step::fail("HasLOSToTarget and GetLineOfSight don't agree");
                }
                return Step::pass();
            });
        });

    REBENCH_PROBE("S8", "hit", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a hit of 5 damage with no aggressor, made by the probe, takes about that from a settler's health; a trap's data goes into a hit",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                constexpr float DAMAGE = 5.0f;
                auto& actor = *placed.actor;
                const auto target = actor.GetActorHandle().native_handle();
                {
                    RE::TrapData trap{};
                    trap.trap = placed.handle;
                    trap.damage = 2.0f;
                    trap.leveledDamage = 3.0f;
                    trap.pushBack = 4.0f;
                    trap.material = 0x1234;
                    RE::ScopedHitData hit;
                    hit->InitializeHitData(trap, &actor);
                    ctx.note("trap's hit", std::format("{} damage, push {}, material {:X}", hit->healthDamage, hit->pushBack, hit->material));
                    if (hit->target.native_handle() != target || !(hit->sourceRef == placed.handle) || !common::fEqual(hit->pushBack, 4.0f) || hit->material != 0x1234 ||
                        hit->healthDamage <= 0.0f || hit->healthDamage > DAMAGE) {
                        return Step::fail("the trap's data isn't in the hit");
                    }
                }
                RE::ScopedHitData hit;
                if (hit->aggressor || hit->target || hit->equipIndex.index != 0xFFFFFFFF || hit->damageTypes) {
                    return Step::fail("the constructor makes another hit");
                }
                hit->InitializeHitData(nullptr, &actor, DAMAGE);
                ctx.note("hit", std::format("{} damage, flags {:X}", hit->healthDamage, hit->flags.underlying()));
                if (hit->aggressor || hit->target.native_handle() != target || hit->healthDamage <= 0.0f || hit->healthDamage > DAMAGE) {
                    return Step::fail("InitializeHitData makes another hit");
                }
                const auto& health = *RE::ActorValue::GetSingleton()->health;
                const float before = actor.GetActorValue(health);
                actor.DoHitMe(*hit);
                const float lost = before - actor.GetActorValue(health);
                ctx.note("health", std::format("{:.2f}, {:.2f} lost", before, lost));
                // the difficulty may scale it
                return lost > 0.0f && lost <= DAMAGE * 4.0f ? Step::pass() : Step::fail("DoHitMe took another amount of health");
            });
        });

    // no material has the ID 0, so the event goes through the manager and plays nothing
    REBENCH_PROBE("S8", "impact-manager", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GetSingleton is the game's BGSImpactManager, its history and array read right, and a collision sound without materials goes through it",
        },
        [](Context& ctx) -> Step {
            auto* manager = RE::BGSImpactManager::GetSingleton();
            ctx.note("manager", className(manager));
            if (className(manager) != "BGSImpactManager") {
                return Step::fail("GetSingleton gives another object");
            }
            ctx.note("array", std::format("{} of {}", manager->unk28.size(), manager->unk28.capacity()));
            if (manager->unk28.size() > manager->unk28.capacity() || reinterpret_cast<std::uintptr_t>(manager->collisionSoundHistory) % 8 != 0) {
                return Step::fail("its members don't read right");
            }
            const RE::BGSCollisionSoundEvent event{ 0, 0, RE::PlayerCharacter::GetSingleton()->data.location, 0.0f };
            const auto answer = manager->ProcessEvent(event, nullptr);
            return answer == RE::BSEventNotifyControl::kContinue ? Step::pass() : Step::fail("ProcessEvent stops the event");
        });

    REBENCH_PROBE("S8", "formulas", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description =
                "the sound levels are the iSoundLevel settings; resistances, limb damage, scope drain, aim wobble, weapon speed and aim angles are what their inputs say",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            constexpr std::pair<RE::SOUND_LEVEL, const char*> SOUNDS[] = {
                { RE::SOUND_LEVEL::kLoud, "iSoundLevelLoud" },
                { RE::SOUND_LEVEL::kNormal, "iSoundLevelNormal" },
                { RE::SOUND_LEVEL::kSilent, "iSoundLevelSilent" },
                { RE::SOUND_LEVEL::kVeryLoud, "iSoundLevelVeryLoud" },
                { RE::SOUND_LEVEL::kQuiet, "iSoundLevelQuiet" },
            };
            for (const auto& [level, name] : SOUNDS) {
                const auto setting = game::getIntSetting(name);
                const auto value = RE::AiFormulas::GetSoundLevelValue(level, 2.0f);
                if (!setting || value != *setting * 2) {
                    return Step::fail(std::format("{} is {}, twice the level {}", name, setting.value_or(-1), value));
                }
            }

            const auto& resistance = *RE::ActorValue::GetSingleton()->damageResistance;
            const float bare = RE::CombatFormulas::CalcResistedPercentage(resistance, 20.0f, 0.0f);
            const float armored = RE::CombatFormulas::CalcResistedPercentage(resistance, 20.0f, 50.0f);
            const float heavy = RE::CombatFormulas::CalcResistedPercentage(resistance, 20.0f, 500.0f);
            ctx.note("let through at 0, 50, 500", std::format("{:.3f}, {:.3f}, {:.3f}", bare, armored, heavy));
            if (!isClose(bare, 1.0f, 0.001f) || armored >= bare || heavy >= armored || heavy <= 0.0f) {
                return Step::fail("CalcResistedPercentage doesn't fall with the resistance");
            }

            const auto* parts = player->GetBodyPartData();
            const auto* torso = parts ? parts->partArray[0] : nullptr;
            if (!torso) {
                return Step::fail("the player has no torso");
            }
            const float light = RE::CombatFormulas::CalcTargetedLimbDamage(*player, *torso, 5.0f, nullptr);
            const float strong = RE::CombatFormulas::CalcTargetedLimbDamage(*player, *torso, 50.0f, nullptr);
            ctx.note("limb damage", std::format("{:.2f}, {:.2f}", light, strong));
            if (light < 0.0f || strong < light || strong > 1000.0f) {
                return Step::fail("CalcTargetedLimbDamage doesn't rise with the damage");
            }

            const float drain = RE::CombatFormulas::CalcScopeSteadyActionPointDrain(*player, 1.0f);
            const float twice = RE::CombatFormulas::CalcScopeSteadyActionPointDrain(*player, 2.0f);
            const float wobble = RE::CombatFormulas::CalculateAimModelWobble(player);
            ctx.note("drain, wobble", std::format("{:.3f}, {:.3f}", drain, wobble));
            if (drain > 0.0f || !isClose(twice, 2.0f * drain, 0.001f) || wobble < 0.0f || wobble > 1.0f) {
                return Step::fail("the drain isn't by the second, or the wobble isn't from 0 to 1");
            }

            auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822); // the 10mm pistol
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ weapon, nullptr };
            const float speed = weapon ? RE::CombatFormulas::CalcWeaponAnimationSpeed(player, instance, RE::BGSEquipIndex{ 0 }) : 0.0f;
            ctx.note("weapon speed", std::format("{:.3f}", speed));
            if (speed <= 0.0f || speed > 10.0f) {
                return Step::fail("CalcWeaponAnimationSpeed is out of range");
            }

            float heading = 0.0f;
            float pitch = 0.0f;
            RE::CombatUtilities::GetAimAnglesFromVector(RE::NiPoint3(100.0f, 100.0f, 0.0f), heading, pitch);
            ctx.note("aim", std::format("{:.3f}, {:.3f}", heading, pitch));
            return isClose(heading, std::numbers::pi_v<float> / 4.0f, 0.01f) && std::abs(pitch) < 0.5f ? Step::pass() : Step::fail("GetAimAnglesFromVector gives other angles");
        });

    namespace
    {
        /**
         * The first weapon record with damage types of its own, as an energy weapon has; null when none has.
         */
        RE::TESObjectWEAP* findTypedWeapon()
        {
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (weapon && weapon->weaponData.damageTypes && !weapon->weaponData.damageTypes->empty()) {
                    return weapon;
                }
            }
            return nullptr;
        }

        /**
         * A hit with the player's gun on the settler, the same with a melee attack, and what ClearData leaves of it. Empty
         * when it fits.
         */
        std::string checkWeaponHit(Context& ctx, RE::HitData& hit, RE::Actor& actor, RE::TESObjectWEAP& gun)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ &gun, nullptr };
            hit.InitializeHitData(player, &actor, instance, RE::BGSEquipIndex{ 0 }, false);
            ctx.note("gun's hit", std::format("{:.2f} damage, flags {:#x}", hit.healthDamage, hit.flags.underlying()));
            if (hit.aggressor.native_handle() != player->GetActorHandle().native_handle() || hit.target.native_handle() != actor.GetActorHandle().native_handle()) {
                return "the hit has other actors";
            }
            if (hit.weapon.object != &gun || hit.equipIndex.index != 0 || hit.healthDamage <= 0.0f || hit.flags.all(RE::HitData::Flag::kMeleeAttack)) {
                return "the hit has another weapon, slot or damage, or is melee";
            }
            hit.InitializeHitData(player, &actor, instance, RE::BGSEquipIndex{ 0 }, true);
            if (!hit.flags.all(RE::HitData::Flag::kMeleeAttack)) {
                return "a melee attack isn't marked melee";
            }
            hit.ClearData();
            const bool isCleared = common::fEqual(hit.healthDamage, 0.0f) && !hit.weapon.object && !hit.damageTypes && hit.flags.underlying() == 0 &&
                                   common::fEqual(hit.criticalDamageMult, 1.0f) && hit.damageLimb.underlying() == static_cast<std::uint32_t>(-1);
            return isCleared && hit.aggressor ? "" : "ClearData leaves another hit, or takes the actors";
        }

        /**
         * The damage types of a weapon that has them, the settler's resistance, raised here, taken off as the formula says,
         * the limb, and when the damage is fatal. Empty when it fits.
         */
        std::string checkDamage(Context& ctx, RE::HitData& hit, RE::Actor& actor)
        {
            if (auto* typed = findTypedWeapon()) {
                hit.ApplyDamageTypes({ typed, nullptr }, 1.0f);
                const auto have = hit.damageTypes ? hit.damageTypes->size() : 0;
                ctx.note("damage types", std::format("{} of {:08X}'s {}", have, typed->GetFormID(), typed->weaponData.damageTypes->size()));
                if (have == 0 || have > typed->weaponData.damageTypes->size()) {
                    return "ApplyDamageTypes doesn't add the weapon's types";
                }
            }
            const auto& resistance = *RE::ActorValue::GetSingleton()->damageResistance;
            actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, resistance, 50.0f);
            const float points = actor.GetActorValue(resistance);
            hit.ClearData();
            hit.healthDamage = 100.0f;
            hit.physicalDamage = 100.0f;
            hit.ReduceDamage(true);
            // the share the formula lets through at the resistance the settler has now
            const float through = 100.0f * RE::CombatFormulas::CalcResistedPercentage(resistance, 100.0f, points);
            ctx.note("100 physical",
                std::format("{:.2f} through of {:.2f} at {:.1f} points, {:.2f} resisted, {:.2f} to health",
                    hit.physicalDamage,
                    through,
                    points,
                    hit.resistedPhysicalDamage,
                    hit.healthDamage));
            if (!common::fEqual(hit.totalDamage, 100.0f) || !isClose(hit.physicalDamage + hit.resistedPhysicalDamage, 100.0f, 0.01f) ||
                !isClose(hit.physicalDamage, through, 0.01f) || hit.healthDamage > 100.0f) {
                return "ReduceDamage doesn't take the resisted part off";
            }
            hit.SetTargetedLimb(nullptr);
            ctx.note("limb", std::to_string(static_cast<std::int32_t>(hit.damageLimb.underlying())));
            hit.flags = {};
            hit.healthDamage = 0.01f;
            hit.DetermineOutcome();
            const bool isFatalSmall = hit.flags.all(RE::HitData::Flag::kFatal);
            hit.healthDamage = 1.0e6f;
            hit.DetermineOutcome();
            return !isFatalSmall && hit.flags.all(RE::HitData::Flag::kFatal) ? "" : "DetermineOutcome doesn't mark only the fatal damage";
        }
    }

    // The settler dies of the last hit: the session is never saved, and the probe deletes it
    REBENCH_PROBE("S8", "weapon-hit", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the player's gun makes a hit on a settler with both actors and the weapon; damage types, resistances, limb and a fatal outcome are filled in; "
                           "ClearData clears it, and a fatal hit kills the settler",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                auto& actor = *placed.actor;
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822);
                if (!gun) {
                    return Step::fail("there is no 10mm pistol");
                }
                RE::ScopedHitData hit;
                if (auto wrong = checkWeaponHit(ctx, *hit, actor, *gun); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                if (auto wrong = checkDamage(ctx, *hit, actor); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                RE::ScopedHitData fatal;
                fatal->InitializeHitData(RE::PlayerCharacter::GetSingleton(), &actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                fatal->healthDamage = 1.0e6f;
                actor.DoHitMe(*fatal);
                const float health = actor.GetActorValue(*RE::ActorValue::GetSingleton()->health);
                ctx.note("after the fatal hit", std::format("health {:.1f}, dead {}", health, actor.IsDead(false)));
                return health <= 0.0f || actor.IsDead(false) ? Step::pass() : Step::fail("the fatal hit doesn't kill it");
            });
        });

    namespace
    {
        /**
         * The run-once package, the target and the procedure index of the settler's process, each written and read back
         * through the process data. Empty when it fits.
         */
        std::string checkPackageWrites(Context& ctx, const PlacedActor& placed)
        {
            auto& process = *placed.process;
            auto* actor = placed.actor;
            auto* package = process.currentPackage.package;
            if (!package) {
                return "the settler runs no package";
            }
            process.SetRunOncePackage(package, actor);
            const bool isRunOnce = placed.middleHigh->runOncePackage.package == package && process.GetPackageThatIsRunning() == package;
            process.SetRunOncePackage(nullptr, actor);
            if (!isRunOnce || placed.middleHigh->runOncePackage.package) {
                return "SetRunOncePackage doesn't start and end the package once";
            }

            const RE::ObjectRefHandle player{ RE::PlayerCharacter::GetSingleton() };
            const auto target = process.target;
            process.SetTarget(actor, player);
            const bool isTarget = process.target == player && process.currentPackage.target == player;
            process.SetTarget(actor, target);
            if (!isTarget) {
                return "SetTarget doesn't write the process's target and its package's";
            }

            const auto running = process.GetPackageThatIsRunning();
            const auto index = process.GetProcedureIndexRunning();
            process.AddToProcedureIndexRunning(actor, 1);
            const auto after = process.GetProcedureIndexRunning();
            ctx.note("procedure", std::format("{}, then {}", index, after));
            // past the last procedure the package ends, and the process picks one anew
            return after == index + 1 || process.GetPackageThatIsRunning() != running || after == 0 ? "" : "AddToProcedureIndexRunning doesn't move the procedure on";
        }

        /**
         * The player's loaded rounds written through its process, then put back. Empty when it fits.
         */
        std::string checkAmmoCount(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto held = game::getHeldWeapon(player);
            if (!held || !held->equipped || !player.currentProcess) {
                return "the player holds no gun";
            }
            const RE::BGSEquipIndex index{ held->equipIndex };
            const auto loaded = held->equipped->ammoCount;
            player.currentProcess->SetCurrentAmmoCount(index, loaded + 3);
            const bool isSet = held->equipped->ammoCount == loaded + 3 && player.currentProcess->GetCurrentAmmoCount(index) == loaded + 3;
            player.currentProcess->SetCurrentAmmoCount(index, loaded);
            ctx.note("rounds", std::format("{}, then {}", loaded, loaded + 3));
            return isSet && held->equipped->ammoCount == loaded ? "" : "SetCurrentAmmoCount doesn't write the gun's rounds";
        }
    }

    REBENCH_PROBE("S8", "process-writes", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler's run-once package, target and procedure index, and the player's loaded rounds, written through the process and read in its data; "
                           "Set3DUpdateFlag asks for a 3D update and Update3dModel does it",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                if (placed.since < 30) {
                    return Step::next();
                }
                if (auto wrong = checkPackageWrites(ctx, placed); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                if (auto wrong = checkAmmoCount(ctx); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                const auto before = placed.middleHigh->update3DModel;
                placed.process->Set3DUpdateFlag(RE::RESET_3D_FLAGS::kScale);
                const auto asked = placed.middleHigh->update3DModel;
                if (asked != (before | 0x10)) {
                    return Step::fail(std::format("Set3DUpdateFlag turns {:#x} into {:#x}", before, asked));
                }
                placed.process->Update3dModel(placed.actor, false);
                const auto done = placed.middleHigh->update3DModel;
                ctx.note("3D update flags", std::format("{:#x}, then {:#x}", asked, done));
                return (asked & 0x10) != 0 && (done & 0x10) == 0 ? Step::pass() : Step::fail("Update3dModel leaves the update asked for");
            });
        });
}
