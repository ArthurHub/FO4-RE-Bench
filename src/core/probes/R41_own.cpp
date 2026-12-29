// What functions do to an item of the probe's own and its cell, and calls whose effect a member of the player, the sky or the camera shows.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>

#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/GridCellArray.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/PlayerControls.h"
#include "RE/Bethesda/Precipitation.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Havok/hkbTransitionEffect.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/game/Placing.h"
#include "core/probes/R41_common.h"

namespace re_bench::probe::r41
{
    namespace
    {
        constexpr RE::TESFormID STIMPAK = 0x23736;

        // ------------------------------------------------------------------------------------------------------------ an own item

        /**
         * The 3D pointer of the item is taken away and given back. The probe holds the node, so the engine doesn't free it.
         */
        void judgeSwap(Tally& a_tally, RE::TESObjectREFR& a_item)
        {
            constexpr std::string_view NAME = "TESObjectREFR::Set3DVerySimple";
            const RE::NiPointer<RE::NiAVObject> node(a_item.Get3D());
            a_item.Set3DVerySimple(nullptr);
            a_tally.check(NAME, a_item.Get3D() == nullptr);
            a_item.Set3DVerySimple(node.get());
            a_tally.check(NAME, a_item.Get3D() == node.get());
        }

        /**
         * The cell's count of distant references that wait goes up by one and down again.
         */
        void judgeQueuedCount(Tally& a_tally, RE::TESObjectCELL& a_cell, RE::TESObjectREFR& a_item)
        {
            // a partial cell counts for the worldspace's other one
            constexpr std::uint32_t PARTIAL = 0x2000;
            if (!a_cell.loadedData || (a_cell.formFlags & PARTIAL) != 0) {
                return;
            }
            const volatile auto& count = a_cell.loadedData->queuedDistantRefCount;
            const std::int32_t before = count;
            a_cell.IncQueuedDistantRefCount(&a_item);
            const std::int32_t up = count;
            a_cell.DecQueuedDistantRefCount(&a_item);
            const std::int32_t down = count;
            const auto seen = [&] {
                return std::format("{}, then {}, then {}", before, up, down);
            };
            a_tally.check("TESObjectCELL::IncQueuedDistantRefCount", up == before + 1, seen);
            a_tally.check("TESObjectCELL::DecQueuedDistantRefCount", down == up - 1, seen);
        }

        /**
         * The place and the cell for the path finding, against the item's own.
         */
        void judgePathing(Tally& a_tally, RE::TESObjectCELL& a_cell, RE::TESObjectREFR& a_item)
        {
            auto* pathing = RE::Pathing::GetSingleton();
            if (!pathing) {
                return;
            }
            const auto place = a_item.GetPosition();
            const auto* world = a_item.GetWorldSpace();
            const auto part = [](const float a_value) {
                return static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(a_value / 4096.0F))) & 0xFFFF;
            };
            const std::uint32_t worldID = world ? world->GetFormID() : 0;
            const std::uint32_t key = world ? (part(place.x) << 16) | part(place.y) : a_cell.GetFormID();
            const auto isOwn = [&](const RE::BSPathingCell* a_found) {
                const auto* cell = a_found && className(a_found) == "PathingCell" ? static_cast<const RE::PathingCell*>(a_found) : nullptr;
                return cell && cell->worldSpaceID == worldID && cell->cellKey == key;
            };
            RE::BSTSmartPointer<RE::BSPathingCell> cell;
            // a cell without paths has none: nothing tells that from a call that does nothing
            if (!pathing->GetPathingCell(&a_item, cell) && !cell) {
                return;
            }
            a_tally.check("Pathing::GetPathingCell", isOwn(cell.get()), [&] {
                return std::format("it isn't the cell {:x} of {:x}", key, worldID);
            });
            const auto location = pathing->MakePathingLocationInCell(place, &a_cell);
            a_tally.check("Pathing::MakePathingLocationInCell", (location.location - place).Length() < 0.1F && isOwn(location.cell.get()), [&] {
                return std::format("at {}, not {}, or another cell", text(location.location), text(place));
            });
        }

        /**
         * The answer for each cell of the grid and the interior, against the entry the cell holds: loaded, and with its data.
         */
        void judgeVisibility(Tally& a_tally, RE::TESObjectCELL& a_own)
        {
            const auto judge = [&](const RE::TESObjectCELL& a_cell) {
                constexpr std::uint32_t STATE = 0x70000000;
                constexpr std::uint32_t LOADED = 0x30000000;
                constexpr std::uint32_t LOADED_TOO = 0x40000000;
                const void* entry = a_cell.visibilityData;
                const std::uint32_t state = entry ? at<std::uint32_t>(entry, 0x0C) & STATE : 0;
                const bool isLoaded = (state == LOADED || state == LOADED_TOO) && at<const void*>(entry, 0x20);
                a_tally.answer("TESObjectCELL::HasPrecomputedVisibilityData", a_cell.HasPrecomputedVisibilityData(), isLoaded);
            };
            judge(a_own);
            // cells that aren't loaded, for the answer no
            for (const auto* cell : RE::TESDataHandler::GetSingleton()->interiorCells) {
                if (cell && !cell->visibilityData) {
                    judge(*cell);
                    break;
                }
            }
            const auto* tes = RE::TES::GetSingleton();
            const auto* grid = tes && !tes->interiorCell ? tes->gridCells : nullptr;
            for (std::uint32_t i = 0; grid && i < grid->dimension * grid->dimension; ++i) {
                if (const auto* cell = grid->gridCell[i].cell) {
                    judge(*cell);
                }
            }
        }

        /**
         * How high the item's body is, in Havok units.
         */
        std::optional<float> heightOf(const RE::TESObjectREFR& a_item)
        {
            const auto* node = a_item.Get3D();
            const auto* collision = node ? RE::bhkUtilFunctions::FindFirstCollisionObject(node) : nullptr;
            const auto* world = a_item.parentCell ? a_item.parentCell->GetbhkWorld() : nullptr;
            if (!collision || !world || !world->worldNP) {
                return std::nullopt;
            }
            const RE::hknpBSWorld::ReadLock lock{ *world->worldNP };
            return world->worldNP->GetBodyPosition(collision->GetBodyId()).z;
        }

        REBENCH_PROBE("R41", "own-item", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "What functions do to an item of the probe's own and the cell it lies in: its 3D, its body, its place for the path finding" },
            [](Context& ctx) -> Step {
                static Phase phase;
                static Tally tally;
                static RE::ObjectRefHandle handle;
                static float before = 0.0F;
                constexpr std::string_view MOVED = "bhkWorld::UpdatePosition";
                // how far the node is lifted, in game units
                constexpr float LIFT = 60.0F;
                if (ctx.step() == 0) {
                    tally = {};
                    auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                    const auto& player = *RE::PlayerCharacter::GetSingleton();
                    const RE::NiPoint3 ahead{ std::sin(player.data.angle.z) * 100.0F, std::cos(player.data.angle.z) * 100.0F, 60.0F };
                    handle = stimpak ? f4cf::game::placeInWorld(*stimpak, player.data.location + ahead, 0.0F) : RE::ObjectRefHandle{};
                    const auto placed = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                    if (!placed) {
                        return Step::fail("the item wasn't placed");
                    }
                    ctx.ownRef(placed->GetFormID());
                    return phase.to(ctx, 0);
                }
                const auto item = handle.get();
                const auto finish = [&] {
                    removeSettler(ctx, handle);
                    return tally.result(ctx);
                };
                const auto height = item ? heightOf(*item) : std::nullopt;
                if (!height) {
                    return phase.waited(ctx) > 400 ? finish() : Step::next();
                }
                if (phase.at == 0) {
                    if (phase.waited(ctx) < 120) {
                        return Step::next();
                    }
                    judgeQueuedCount(tally, *item->parentCell, *item);
                    judgePathing(tally, *item->parentCell, *item);
                    judgeVisibility(tally, *item->parentCell);
                    auto& node = *item->Get3D();
                    before = *height;
                    tally.answer(MOVED, RE::bhkWorld::UpdatePosition(nullptr, true, true), false);
                    node.local.translate.z += LIFT;
                    node.world.translate.z += LIFT;
                    tally.answer(MOVED, RE::bhkWorld::UpdatePosition(&node, true, true), true);
                    // it marks the bodies, and the next update of their nodes moves them
                    RE::NiUpdateData update;
                    node.Update(update);
                    return phase.to(ctx, 1);
                }
                const float lifted = *height - before;
                tally.check(MOVED, lifted > LIFT * RE::BS_TO_HK_SCALE * 0.7F && lifted < LIFT * RE::BS_TO_HK_SCALE * 1.3F, [&] {
                    return std::format("the body rose {:.3f}, not about {:.3f}", lifted, LIFT * RE::BS_TO_HK_SCALE);
                });
                judgeSwap(tally, *item);
                return finish();
            });

        // --------------------------------------------------------------------------------------------- the player, the ground and members

        /**
         * There is ground around the player's feet, of a material the game has a form for, and none far up in the air.
         */
        void judgeGround(Tally& a_tally)
        {
            constexpr std::string_view NAME = "TES::GetMaterialType";
            auto* tes = RE::TES::GetSingleton();
            const auto feet = RE::PlayerCharacter::GetSingleton()->GetPosition();
            std::uint32_t material = 0;
            for (const float x : { 0.0F, 80.0F, -80.0F }) {
                for (const float y : { 0.0F, 80.0F, -80.0F }) {
                    material = material ? material : tes->GetMaterialType(feet + RE::NiPoint3{ x, y, 0.0F });
                }
            }
            const auto& all = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMaterialType>();
            const bool isKnown = std::ranges::any_of(all, [material](const RE::BGSMaterialType* a_one) {
                return a_one && a_one->materialID == material;
            });
            // the floor of a test cell can be without one: nothing tells that from a call that does nothing
            if (material != 0) {
                a_tally.answer(NAME, isKnown, true, [&] {
                    return std::format("a material of the ground ({:#x})", material);
                });
            }
            a_tally.answer(NAME, tes->GetMaterialType(feet + RE::NiPoint3{ 0.0F, 0.0F, 30000.0F }) != 0, false);
        }

        /**
         * A button held for less than the first delay starts no power attack, one held for longer starts one, and the next comes only after
         * the second delay. The settings' own numbers are the limits. The game gives the handler its two settings with a press, so they are
         * lent to it here.
         */
        void judgePowerAttacks(Tally& a_tally)
        {
            const auto* controls = RE::PlayerControls::GetSingleton();
            auto* handler = controls ? controls->attackHandler : nullptr;
            using Delay = RE::SettingT<RE::INISettingCollection>;
            auto* initial = static_cast<Delay*>(RE::GetINISetting("fInitialPowerAttackDelay:Controls"));
            auto* subsequent = static_cast<Delay*>(RE::GetINISetting("fSubsequentPowerAttackDelay:Controls"));
            if (!handler || !initial || !subsequent) {
                a_tally.check("AttackBlockHandler::HandlePowerAttacks", false, [] {
                    return std::string("the player's controls have no handler of attacks, or the game no such settings");
                });
                return;
            }
            // without a hand the action is one past the last default object, and the game reads beyond its table
            using State = std::remove_reference_t<decltype(handler->checkForPowerAttack)>;
            const Swapped<State> keptState(handler->checkForPowerAttack, State(RE::AttackBlockHandler::POWER_ATTACK_STATE::kRight));
            const Swapped<Delay*> keptInitial(handler->initialDelay, initial);
            const Swapped<Delay*> keptSubsequent(handler->subsequentDelay, subsequent);
            const float first = initial->GetFloat();
            const float next = subsequent->GetFloat();
            const Swapped<std::uint32_t> kept(handler->numPowerAttacks, 0);
            const auto held = [&](const float a_seconds, const std::uint32_t a_wanted) {
                handler->HandlePowerAttacks(a_seconds);
                a_tally.check("AttackBlockHandler::HandlePowerAttacks", handler->numPowerAttacks == a_wanted, [&] {
                    return std::format("{} attacks after {:.2f} s, not {}", handler->numPowerAttacks, a_seconds, a_wanted);
                });
            };
            held(first * 0.5F, 0);
            held(first + 0.05F, 1);
            held(first + next * 0.5F, 1);
            held(first + next + 0.05F, 2);
        }

        /**
         * One step of a blending effect of the probe's own: the time in it goes up by the step, and the time left down. The context is read
         * only for the pose at the start, which the effect has marked as done.
         */
        void judgeTransition(Tally& a_tally)
        {
            r38::Blank<RE::hkbBlendingTransitionEffect> effect;
            // stands in for the node's sync info: a duration of 0, and a time the update adds to
            alignas(16) std::array<std::byte, 0x100> syncInfo{};
            alignas(16) std::array<std::byte, 0x100> context{};
            at<void*>(&*effect, 0x78) = syncInfo.data();
            effect->timeRemaining = 1.0F;
            effect->timeInTransition = 0.5F;
            effect->RE::hkbBlendingTransitionEffect::Update(*reinterpret_cast<const RE::hkbContext*>(context.data()), 0.25F);
            a_tally.check("hkbBlendingTransitionEffect::Update", fEqual(effect->timeRemaining, 0.75F) && fEqual(effect->timeInTransition, 0.75F), [&] {
                return std::format("{} s left and {} s in it, not 0.75 each", effect->timeRemaining, effect->timeInTransition);
            });
        }

        /**
         * The map the wet surfaces reflect, set to another one and back.
         */
        void judgeWetness(Tally& a_tally)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky || !sky->precip) {
                return;
            }
            const RE::BSFixedString before = sky->precip->wetnessEnvMap;
            const RE::BSFixedString other("Shared\\Cubemaps\\OutsideOldTownReflectCubeMap_e.dds");
            const RE::BSFixedString third("Shared\\Cubemaps\\mipblur_DefaultOutside1.dds");
            const auto& wanted = before == other ? third : other;
            sky->SetWetnessEnvMap(wanted);
            const RE::BSFixedString set = sky->precip->wetnessEnvMap;
            sky->SetWetnessEnvMap(before);
            a_tally.check("Sky::SetWetnessEnvMap", set == wanted && sky->precip->wetnessEnvMap == before, [&] {
                return std::format("'{}' after setting '{}'", set.c_str(), wanted.c_str());
            });
        }

        /**
         * The camera, put into its vanity state, leaves it for the state it began with. Not in VR: PlayerCamera::PopState answers null while
         * the headset runs, so the call changes nothing there. A camera with a state to come back to is left alone: the call would use it up.
         */
        void judgeVanity([[maybe_unused]] Tally& a_tally)
        {
#ifndef ENABLE_FALLOUT_VR
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera) {
                return;
            }
            const auto before = camera->currentState;
            const auto vanity = camera->cameraStates[RE::CameraStates::kAutoVanity];
            if (!before || !vanity || before == vanity || !camera->tempReturnStates.empty()) {
                return;
            }
            camera->SetState(vanity.get());
            const bool isVanity = camera->currentState == vanity;
            camera->StopAutoVanityMode();
            a_tally.check("PlayerCamera::StopAutoVanityMode", isVanity && camera->currentState && camera->currentState != vanity, [&] {
                return std::format("vanity mode before {}, after {}", isVanity, camera->currentState == vanity);
            });
            camera->SetState(before.get());
#endif
        }

        REBENCH_PROBE("R41", "own-calls", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .description = "Calls whose effect a member shows at once: the ground, held attacks, a transition, the wet surfaces' map, vanity mode" },
            [](Context& ctx) -> Step {
                Tally tally;
                judgeGround(tally);
                judgePowerAttacks(tally);
                judgeTransition(tally);
                judgeWetness(tally);
                judgeVanity(tally);
                // half a second to run down, for the watch of PlayerCharacter::UpdateCamera
                RE::PlayerCharacter::GetSingleton()->pivotToFaceCamera = 0.5F;
                return tally.result(ctx);
            });

        // ------------------------------------------------------------------------------------------------------------ rain

        /**
         * A weather with rain, snow or the like that isn't the current one.
         */
        RE::TESWeather* rainyWeather(const RE::Sky& a_sky)
        {
            const auto& weathers = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWeather>();
            const auto found = std::ranges::find_if(weathers, [&](const RE::TESWeather* a_weather) {
                return a_weather && a_weather != a_sky.currentWeather && a_weather->precipitationData;
            });
            return found == weathers.end() ? nullptr : *found;
        }

        REBENCH_PROBE("R41", "rain-flush", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "exterior" },
                .frameBudget = 1200,
                .description = "Makes it rain and takes the rain's particles out of the scene; the weather is put back" },
            [](Context& ctx) -> Step {
                static Phase phase;
                static RE::TESWeather* before = nullptr;
                auto* sky = RE::Sky::GetSingleton();
                if (!sky || !sky->precip) {
                    return Step::skip("no sky");
                }
                if (ctx.step() == 0) {
                    auto* rain = rainyWeather(*sky);
                    before = sky->currentWeather;
                    if (!rain || !before) {
                        return Step::skip("no weather with rain");
                    }
                    sky->ForceWeather(rain, false);
                    return phase.to(ctx, 0);
                }
                auto& rain = *sky->precip;
                if (!rain.particles) {
                    if (phase.waited(ctx) < 900) {
                        return Step::next();
                    }
                    sky->ForceWeather(before, false);
                    return Step::skip("no particles were made");
                }
                rain.FlushAll();
                const bool isGone = !rain.particles && !rain.previousParticles;
                sky->ForceWeather(before, false);
                ctx.note("Precipitation::FlushAll", isGone ? "1 ok" : "WRONG");
                return isGone ? Step::pass("the particles are gone") : Step::fail("there are still particles after FlushAll");
            });
    }
}
