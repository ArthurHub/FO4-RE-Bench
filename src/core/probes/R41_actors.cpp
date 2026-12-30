// What the engine's own calls change in actors, their processes and controllers, the process lists and the player's camera.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/BGSLoadGameBuffer.h"
#include "RE/Bethesda/BGSSaveGameBuffer.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/Calendar.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"

namespace re_bench::probe::r41
{
    namespace
    {
        // ------------------------------------------------------------------------------------------------- packages and items

        const RE::TESPackage* packageOf(const RE::AIProcess& a_process)
        {
            return a_process.currentPackage.package;
        }

        /**
         * How many stacks an actor wears.
         */
        std::uint32_t wornStacks(const RE::TESObjectREFR& a_actor)
        {
            std::uint32_t count = 0;
            if (const auto* list = a_actor.inventoryList) {
                for (const auto& item : list->data) {
                    for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                        count += stack->IsEquipped() ? 1 : 0;
                    }
                }
            }
            return count;
        }

        /**
         * A yes has to leave the process with a package, and the package becomes another one with a yes. After a no it is another one only
         * where the old one ended, or where one that interrupts it came in. A yes with the package it had says nothing: it starts over.
         */
        Start startsPackage()
        {
            return [](const Call& a_call) -> Judge {
                const auto* process = arg<RE::AIProcess>(a_call, 0);
                const auto* before = packageOf(*process);
                // one made for the moment ends by itself
                if (before && before->IsCreated()) {
                    return {};
                }
                return [process, before](const Call& a_done, EffectTally& a_tally) {
                    const auto* after = packageOf(*process);
                    const bool isOther = after && after != before;
                    a_tally.check(!answer(a_done) || after, "the answer is yes, and there is no package");
                    a_tally.check(answer(a_done) || !isOther || const_cast<RE::TESPackage*>(after)->IsInterruptPackage(), "the package is another one, but the answer is no");
                    if (answer(a_done) && isOther) {
                        a_tally.changed();
                    }
                };
            };
        }

        Rows behaviorRows()
        {
            return {
                row("AIProcess::CheckForNewPackagePriv", Needs::Change, startsPackage()),
                row("AIProcess::CheckForNewPackage", Needs::Change, startsPackage()),
                row("Actor::InitiateMovementBlockedPackage",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto isBlocked = [actor = arg<RE::Actor>(a_call, 0)] {
                            constexpr std::uint8_t MOVEMENT_BLOCKED = 36;
                            auto* process = actor->currentProcess;
                            const auto* package = process ? process->GetPackageThatIsRunning() : nullptr;
                            return package && at<std::uint8_t>(package, 0x24) == MOVEMENT_BLOCKED;
                        };
                        // one that waits already is left as it is, or its package ends
                        if (isBlocked()) {
                            return {};
                        }
                        return [isBlocked](const Call&, EffectTally& a_tally) {
                            if (isBlocked()) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    }),
                row("Actor::RemoveActorWornItem",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(wornStacks(*arg<RE::Actor>(a_call, 0)));
                        },
                        [](const std::uint32_t a_before, const std::uint32_t a_after, const Call&) {
                            return a_after <= a_before;
                        },
                        "more is worn than before")),
                // the place itself comes later, through the task queue: seen here is only that a yes has its furniture
                row("Actor::InitializeChairBedQuickPosition",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* actor = arg<RE::Actor>(a_call, 0);
                        const auto* process = actor->currentProcess;
                        const auto* data = process ? process->middleHigh : nullptr;
                        const auto furniture = data ? held<RE::TESObjectREFR>(data->occupiedFurniture) : RE::NiPointer<RE::TESObjectREFR>();
                        return [furniture](const Call& a_done, EffectTally& a_tally) {
                            constexpr std::int32_t PLACED = 1;
                            constexpr std::int32_t WAITS = 2;
                            const auto given = static_cast<std::int32_t>(a_done.result);
                            if (given == 0) {
                                return;
                            }
                            a_tally.check((given == PLACED || given == WAITS) && furniture, "it is placed without furniture");
                            a_tally.check(given != WAITS || !furniture || !furniture->Get3D(), "it waits for furniture that has its 3D");
                            a_tally.changed();
                        };
                    }),
                row("Actor::CreateDismemberedLimbs",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) -> std::optional<std::uint16_t> {
                            const auto* actor = arg<RE::Actor>(a_call, 0);
                            const auto* extra = actor->extraList && actor->Get3D() ? actor->extraList->GetByType<RE::ExtraDismemberedLimbs>() : nullptr;
                            return extra ? std::optional(extra->appliedTo3D) : std::nullopt;
                        },
                        [](const std::uint16_t a_before, const std::uint16_t a_after, const Call& a_done) {
                            const auto* extra = arg<RE::Actor>(a_done, 0)->extraList->GetByType<RE::ExtraDismemberedLimbs>();
                            return (a_after & a_before) == a_before && (a_after & ~extra->limbs) == 0;
                        },
                        "the 3D lost a limb that the actor has, or got one back")),
                // one without leveled templates, or one that has its own already, is left alone
                row("TESActorBaseData::CalcTemplateForRef",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* reference = arg<RE::TESObjectREFR>(a_call, 1);
                        if (!reference || !reference->extraList) {
                            return {};
                        }
                        const auto has = [reference] {
                            return reference->extraList->HasType(RE::EXTRA_DATA_TYPE::kLeveledCreature);
                        };
                        return [has, had = has()](const Call&, EffectTally& a_tally) {
                            a_tally.check(!had || has(), "the reference has lost what its templates gave it");
                            if (!had && has()) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------- the frame's update

        // where a mesh's cloth keeps the cloth world it is in
        constexpr std::size_t CLOTH_WORLD_AT = 0x78;

        /**
         * How far a fade may go in one call: the alpha moves one way, by its state, and stays between 0 and 1.
         */
        bool fadesRight(const RE::AIProcess::FADE_STATE a_state, const float a_before, const float a_after)
        {
            using State = RE::AIProcess::FADE_STATE;
            constexpr float ROUNDING = 1e-4F;
            const bool appears = a_state == State::kIn || a_state == State::kTeleportIn;
            const bool isInside = a_after >= -ROUNDING && a_after <= 1.0F + ROUNDING;
            // an actor who went through a door comes back from nothing in the same call
            const bool turns = a_state == State::kTeleportOut;
            return isInside && (appears ? a_after >= a_before - ROUNDING : turns || a_state == State::kNormal || a_after <= a_before + ROUNDING);
        }

        Rows updateRows()
        {
            return {
                row(
                    "AIProcess::FadeUpdate",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* process = arg<RE::AIProcess>(a_call, 0);
                        if (!process->high || !process->middleHigh) {
                            return {};
                        }
                        const auto state = process->GetFadeState();
                        if (state == RE::AIProcess::FADE_STATE::kNormal) {
                            return {};
                        }
                        return [process, state, before = process->GetFadeAlpha()](const Call& a_done, EffectTally& a_tally) {
                            if (!process->high) {
                                return;
                            }
                            using State = RE::AIProcess::FADE_STATE;
                            const auto after = process->GetFadeAlpha();
                            a_tally.check(fadesRight(state, before, after), [&] {
                                return std::format("the alpha went from {} to {} in state {}", before, after, std::to_underlying(state));
                            });
                            // a fade that ends in a door, or in the actor's own end, answers yes while it goes on
                            const auto now = process->GetFadeState();
                            const bool isLeaving = now != State::kNormal && now != State::kIn && now != State::kOut;
                            a_tally.check(answer(a_done) ? isLeaving || state == State::kTeleportOut : !isLeaving, [&] {
                                return std::format("answers {}, and the state went from {} to {}", answer(a_done), std::to_underlying(state), std::to_underlying(now));
                            });
                            if (!isNear(before, after, 1e-5F)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisIntFloat),
                row("AIProcess::CalculateLightValue",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* process = arg<RE::AIProcess>(a_call, 0);
                        const auto* actor = arg<RE::Actor>(a_call, 1);
                        if (!actor || !process->high || !process->middleHigh || !process->middleHigh->calcLight) {
                            return {};
                        }
                        return [process](const Call&, EffectTally& a_tally) {
                            if (!process->high || process->middleHigh->calcLight) {
                                return;
                            }
                            a_tally.check(process->high->lightLevel >= 0.0F, "the light on the actor is below 0");
                            a_tally.changed();
                        };
                    }),
                // the time of the pushes that wear off runs down, and the push ends with it
                row("bhkCharacterController::IntegrateStep",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* controller = arg<RE::bhkCharacterController>(a_call, 0);
                        const float before = controller->velocityTime;
                        if (before <= 0.0F) {
                            return {};
                        }
                        const float step = at<float>(controller, 0x158);
                        return [controller, before, wanted = (std::max)(0.0F, before - step)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the time left of a push", before, controller->velocityTime, wanted);
                        };
                    }),
                row(
                    "ProcessLists::UpdateClothLOD",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // the count is the fifth argument, the time the sixth
                        const auto* count = arg<std::uint32_t>(a_call, 4);
                        const auto* time = arg<float>(a_call, 5);
                        const auto* process = arg<RE::Actor>(a_call, 1)->currentProcess;
                        const auto* data = process ? process->middleHigh : nullptr;
                        if (!data) {
                            return {};
                        }
                        return [count, time, data, countBefore = *count, timeBefore = *time](const Call&, EffectTally& a_tally) {
                            // one without a cloth of its own counts, too, and gets no world
                            std::uint32_t simulated = 0;
                            std::uint32_t all = 0;
                            for (const auto* cloth : data->clothExtraDataCache) {
                                all += cloth ? 1 : 0;
                                simulated += cloth && at<const void*>(cloth, CLOTH_WORLD_AT) ? 1 : 0;
                            }
                            a_tally.check(*count >= countBefore + simulated && *count <= countBefore + all, [&] {
                                return std::format("the count went from {} to {}, with {} cloths of which {} are simulated", countBefore, *count, all, simulated);
                            });
                            a_tally.check(*time >= timeBefore, "the time they take has fallen");
                            if (*count != countBefore && simulated > 0) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisIntTwoFloats),
                row("Actor::ModifyMovementTypeBasedOnAnimationState",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* type = arg<RE::Movement::TypeData>(a_call, 1);
                        return [type, before = type->defaultData](const Call&, EffectTally& a_tally) {
                            // walking and running in the four directions take the clip's own speed; standing, sprinting and turning stay
                            constexpr std::size_t DIRECTIONS = 4;
                            constexpr std::size_t WALK = 1;
                            constexpr std::size_t RUN = 2;
                            bool differ = false;
                            bool holds = true;
                            for (std::size_t direction = 0; direction < 7; ++direction) {
                                for (std::size_t speed = 0; speed < 4; ++speed) {
                                    const bool isSame = isNear(before.speeds[direction][speed], type->defaultData.speeds[direction][speed], 1e-3F);
                                    differ |= !isSame;
                                    holds &= isSame || (direction < DIRECTIONS && (speed == WALK || speed == RUN));
                                }
                            }
                            a_tally.check(holds, "a speed other than walking and running in a direction has changed");
                            if (differ) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("Actor::ModifyMovementTypeBasedOnCurrentState",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* actor = arg<RE::Actor>(a_call, 0);
                        const auto* type = arg<RE::Movement::TypeData>(a_call, 1);
                        return [actor, type, before = type->defaultData](const Call&, EffectTally& a_tally) {
                            bool differ = false;
                            bool holds = true;
                            for (std::size_t direction = 0; direction < 7; ++direction) {
                                for (std::size_t speed = 0; speed < 4; ++speed) {
                                    const float was = before.speeds[direction][speed];
                                    const float is = type->defaultData.speeds[direction][speed];
                                    differ |= !isNear(was, is, 1e-3F);
                                    holds &= is >= 0.0F && std::isfinite(is) && (was > 0.0F || is >= was);
                                }
                            }
                            a_tally.check(holds, "a speed below 0, or none at all");
                            if (differ) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------- the lists

        /**
         * In how many of the game's crimes a reference is the victim or the criminal. By pointer: the reference may be on its way out, and
         * asking it for a handle would make it a new one.
         */
        std::uint32_t crimesOf(const RE::TESObjectREFR* a_reference)
        {
            std::uint32_t count = 0;
            for (auto* list : RE::ProcessLists::GetSingleton()->globalCrimes) {
                if (!list) {
                    continue;
                }
                for (auto* crime : *list) {
                    const RE::TESObjectREFR* victim = crime && crime->victim ? crime->victim.get().get() : nullptr;
                    const RE::TESObjectREFR* criminal = crime && crime->criminal ? crime->criminal.get().get() : nullptr;
                    count += a_reference == victim || a_reference == criminal ? 1 : 0;
                }
            }
            return count;
        }

        Rows listRows()
        {
            return {
                row("ProcessLists::NullOutActorInCrimeList",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            const auto* reference = arg<RE::TESObjectREFR>(a_call, 1);
                            return reference ? std::optional(crimesOf(reference)) : std::nullopt;
                        },
                        [](const std::uint32_t, const std::uint32_t a_after, const Call&) {
                            return a_after == 0;
                        },
                        "a crime still names the reference")),
                row("ActorValueInfo::ctor", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = reinterpret_cast<const RE::ActorValueInfo*>(a_done.result);
                    const auto* name = arg<const char>(a_done, 2);
                    // the constructor adds this one of its own
                    constexpr auto MADE = static_cast<std::int32_t>(0x80000000);
                    if (made != arg<RE::ActorValueInfo>(a_done, 0)) {
                        a_tally.check(false, "it gives another object than its own");
                        return;
                    }
                    a_tally.check(className(made) == "ActorValueInfo", "it gives no actor value");
                    // the member and not GetFormEditorID, whose place in the vtable a mod that keeps editor names takes
                    const auto* kept = at<RE::BSStringT<char>>(made, REL::Module::IsNG() ? 0x88 : 0x68).c_str();
                    a_tally.check(!name || (kept && _stricmp(kept, name) == 0), [&] {
                        return std::format("'{}' was asked for, its editor name is '{}'", name ? name : "", kept ? kept : "(none)");
                    });
                    a_tally.check(static_cast<std::uint32_t>(made->GetAVType()) == number<std::uint32_t>(a_done, 3) &&
                                      (made->GetFlags().underlying() & ~MADE) == (number<std::int32_t>(a_done, 4) & ~MADE),
                        "it has another type or other flags than it was given");
                    a_tally.check(made->GetOldActorValue() == number<std::int32_t>(a_done, 1), "it has another index than it was given");
                })),
                // the change record's flag says whether the save has the data; the form keeps it packed
                row("TESAIForm::LoadGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* form = arg<RE::TESAIForm>(a_call, 0);
                        const auto* buffer = arg<RE::BGSLoadFormBuffer>(a_call, 1);
                        constexpr std::uint32_t HAS_DATA = 8;
                        constexpr std::uint32_t SIZE = 0x18;
                        if ((buffer->changeFlags & HAS_DATA) == 0) {
                            return {};
                        }
                        const auto saved = readAt<std::array<std::uint8_t, SIZE>>(buffer->buffer, buffer->bufferPosition);
                        return [form, buffer, saved, before = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            a_tally.check(buffer->bufferPosition == before + SIZE, "it read another number of bytes");
                            const auto& data = form->aiData;
                            // a confidence there is none of becomes the lowest, a morality there is none of is left out
                            constexpr std::uint8_t CONFIDENCES = 5;
                            constexpr std::uint8_t MORALITIES = 4;
                            const std::uint32_t confidence = saved[1] < CONFIDENCES ? saved[1] : 0;
                            a_tally.check(data.aggression == (saved[0] & 3U) && data.confidence == confidence && data.energy == saved[2], [&] {
                                return std::format("the save has {}, {}, {}, the form {}, {}, {}",
                                    saved[0],
                                    saved[1],
                                    saved[2],
                                    std::uint32_t(data.aggression),
                                    std::uint32_t(data.confidence),
                                    std::uint32_t(data.energy));
                            });
                            a_tally.check((saved[3] >= MORALITIES || data.morality == saved[3]) && data.assistance == (saved[5] & 3U) && data.useAggroRadius == (saved[6] & 1U) &&
                                              data.noSlowApproach == (saved[0x14] & 1U),
                                "its morality, assistance or one of its switches isn't the save's");
                            bool areRadii = true;
                            for (std::size_t i = 0; i < std::size(data.aggroRadius); ++i) {
                                const auto radius = readAt<std::uint32_t>(saved.data(), 8 + i * sizeof(std::uint32_t));
                                areRadii &= data.aggroRadius[i] == (std::min)(radius, 0xFFFFU);
                            }
                            a_tally.check(areRadii, "one of the three distances isn't the save's");
                            a_tally.changed();
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------------- the camera

        /**
         * Whether the camera's switches and the change of its view are those of a new game.
         */
        bool isAsAtStart(const RE::PlayerCamera& a_camera)
        {
            const bool areSwitches = a_camera.freeRotationReady && a_camera.adjustFOV && !a_camera.bowZoomedIn && !a_camera.zeroOutPitch;
            return areSwitches && isNear(a_camera.fovAdjustCurrent, 0.0F) && isNear(a_camera.fovAdjustTarget, 0.0F) && isNear(a_camera.fovAdjustPerSec, 0.0F) &&
                   isNear(a_camera.fovAnimatorAdjust, 0.0F) && isNear(a_camera.timeInPitchZero, 0.0F);
        }

        bool followsPlayer(const RE::PlayerCamera& a_camera)
        {
            const auto target = a_camera.cameraTarget ? a_camera.cameraTarget.get() : RE::NiPointer<RE::Actor>();
            return target.get() == RE::PlayerCharacter::GetSingleton();
        }

        /**
         * The angle of view a load leaves: the save's own, and in VR that of the setting, which is put over it.
         */
        std::optional<float> loadedFOV([[maybe_unused]] const float a_saved, [[maybe_unused]] const std::string_view a_setting)
        {
#ifdef ENABLE_FALLOUT_VR
            const auto* setting = RE::GetINISetting(a_setting);
            return setting ? std::optional(setting->GetFloat()) : std::nullopt;
#else
            return a_saved;
#endif
        }

        Rows cameraRows()
        {
            return {
                row("PlayerCamera::Revert",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* camera = arg<RE::PlayerCamera>(a_call, 0);
                        return [camera, before = isAsAtStart(*camera) && followsPlayer(*camera)](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether its switches and its view are those of the start", before, isAsAtStart(*camera) && followsPlayer(*camera), true);
                        };
                    }),
                // allowAutoVanityMode, freeRotationReady, then the two angles of view
                row("PlayerCamera::LoadGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* camera = arg<RE::PlayerCamera>(a_call, 0);
                        const auto* buffer = arg<RE::BGSLoadFormBuffer>(a_call, 1);
                        const auto from = buffer->bufferPosition;
                        const auto ready = readAt<std::uint8_t>(buffer->buffer, from + 1);
                        const auto world = loadedFOV(readAt<float>(buffer->buffer, from + 2), "fDefaultWorldFOV:Display");
                        const auto first = loadedFOV(readAt<float>(buffer->buffer, from + 2 + sizeof(float)), "fDefault1stPersonFOV:Display");
                        if (!world || !first) {
                            return {};
                        }
                        return [camera, buffer, from, ready, world = *world, first = *first](const Call&, EffectTally& a_tally) {
                            a_tally.check(isNear(camera->worldFOV, world, 0.01F) && isNear(camera->firstPersonFOV, first, 0.01F), [&] {
                                return std::format("{} and {} degrees were due, the camera has {} and {}", world, first, camera->worldFOV, camera->firstPersonFOV);
                            });
                            a_tally.check(camera->freeRotationReady == (ready != 0) && buffer->bufferPosition > from + 10, "it read less than its own fields");
                            a_tally.changed();
                        };
                    }),
                row("PlayerCamera::SaveGame",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* camera = arg<RE::PlayerCamera>(a_call, 0);
                        const auto* buffer = arg<RE::BGSSaveGameBuffer>(a_call, 1);
                        return [camera, buffer, from = buffer->bufferPosition](const Call&, EffectTally& a_tally) {
                            const bool wrote = buffer->bufferPosition > from + 10;
                            const auto world = wrote ? readAt<float>(buffer->buffer, from + 2) : 0.0F;
                            const auto first = wrote ? readAt<float>(buffer->buffer, from + 2 + sizeof(float)) : 0.0F;
                            a_tally.check(wrote && isNear(world, camera->worldFOV, 0.01F) && isNear(first, camera->firstPersonFOV, 0.01F), [&] {
                                return std::format("{} bytes with {} and {} degrees, the camera has {} and {}",
                                    buffer->bufferPosition - from,
                                    world,
                                    first,
                                    camera->worldFOV,
                                    camera->firstPersonFOV);
                            });
                            a_tally.changed();
                        };
                    }),
                row("PlayerCharacter::UpdateCamera",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(arg<RE::PlayerCharacter>(a_call, 0)->pivotToFaceCamera);
                        },
                        [](const float a_before, const float a_after, const Call&) {
                            return a_after >= 0.0F && a_after <= (std::max)(a_before, 0.0F) + 1e-4F;
                        },
                        "the time in which the player turns to the camera doesn't run down")),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { behaviorRows, updateRows, listRows, cameraRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "actor-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description =
                    "what the engine's own calls changed in actors, their processes, the crimes and the camera: run it after a town, a fight, lost limbs, a theft and a load",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
