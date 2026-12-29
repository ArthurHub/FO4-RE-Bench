// What functions of the script VM, the lights and culling, and combat do, seen where the engine calls them.

#include <algorithm>
#include <vector>

#include "core/probes/R39_common.h"

namespace re_bench::probe::r39
{
    namespace
    {
        using namespace RE::BSScript;
        using VM = RE::BSScript::Internal::VirtualMachine;

        std::vector<re::EffectRow> scriptRows()
        {
            return {
                // the caller holds the VM's locks, so nobody else moves the stack meanwhile. It stays frozen while another has its object
                row("BSScript::Internal::VirtualMachine::AttemptStackThaw",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stack = arg<Stack>(a_call, 1);
                        return [stack, before = static_cast<std::int32_t>(stack->freezeState.underlying())](const Call& a_done, EffectTally& a_tally) {
                            const auto now = static_cast<std::int32_t>(stack->freezeState.underlying());
                            a_tally.check(answer(a_done) && (now == 0 || now == before), "the stack's freeze state is neither the old one nor 0");
                            if (before != 0 && now == 0) {
                                constexpr std::uint32_t AFTER_THAW = 4;
                                a_tally.check(stack->owningTasklet && at<std::uint32_t>(stack->owningTasklet.get(), 0x28) == AFTER_THAW, "its tasklet doesn't go on for a thaw");
                                a_tally.changed();
                            }
                        };
                    }),
                // a new tasklet begins with the reason 2, one the stack had goes on with 5
                row("BSScript::Internal::VirtualMachine::StartScriptExecution",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stack = arg<Stack>(a_call, 1);
                        return [stack, before = stack->owningTasklet.get()](const Call& a_done, EffectTally& a_tally) {
                            const auto* now = stack->owningTasklet.get();
                            a_tally.check(answer(a_done) && now && now->stack == stack, "the stack has no tasklet of its own after it");
                            a_tally.check(!before || now == before, "it took another tasklet than the stack's");
                            if (!before && now) {
                                a_tally.changed();
                            }
                        };
                    }),
                // whoever queues a message holds the queue's lock until it is counted, and the caller holds it here
                row("BSScript::Internal::VirtualMachine::PopNextFunctionMessage",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* message = arg<Internal::FunctionMessage>(a_call, 1);
                        return [message, waiting = arg<VM>(a_call, 0)->uiWaitingFunctionMessages](const Call& a_done, EffectTally& a_tally) {
                            a_tally.answered(answer(a_done), waiting > 0, "with that many waiting");
                            a_tally.check(!answer(a_done) || message->stack, "the message it took has no stack");
                        };
                    }),
                row("BSScript::Internal::VirtualMachine::CallOnInit",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto object = *arg<RE::BSTSmartPointer<Object>>(a_call, 1);
                        if (!object) {
                            return {};
                        }
                        // a stack for OnInit takes the next number; other stacks end meanwhile, so their count says nothing
                        return [object, vm = arg<VM>(a_call, 0), next = arg<VM>(a_call, 0)->nextStackID, before = object->initialized != 0](const Call&, EffectTally& a_tally) {
                            const bool marked = object->initialized != 0;
                            a_tally.check(marked || vm->nextStackID != next, "the object isn't initialized, and no stack was made for its OnInit");
                            if (!before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the clocks lie 10 bytes further on 1.11.240
                row("GameVM::UpdateTime",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        if (re::runtimeIndex() == 1) {
                            return {};
                        }
                        const std::size_t shift = re::runtimeIndex() == 2 ? 0x10 : 0;
                        const auto* played = &at<std::uint32_t>(arg<void>(a_call, 0), 0x60C + shift);
                        const auto* withMenus = &at<std::uint32_t>(arg<void>(a_call, 0), 0x610 + shift);
                        return [=, playedBefore = *played, allBefore = *withMenus](const Call&, EffectTally& a_tally) {
                            const auto all = *withMenus - allBefore;
                            a_tally.check(all <= 5000, "a frame of more than five seconds");
                            a_tally.became("the time out of menus", playedBefore, *played, playedBefore + (RE::Main::GetSingleton()->inMenuMode ? 0U : all));
                        };
                    }),
            };
        }

        std::vector<re::EffectRow> lightRows()
        {
            return {
                row("BSCullingGroup::SetCamera",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* group = arg<RE::BSCullingGroup>(a_call, 0);
                        return [group, given = arg<const RE::NiCamera>(a_call, 1), before = static_cast<const RE::NiCamera*>(group->camera)](const Call&, EffectTally& a_tally) {
                            a_tally.check(group->camera == given, "the group's camera isn't the one it was given");
                            if (before != given) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSCompoundFrustum::SetCamera",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* frustum = arg<RE::BSCompoundFrustum>(a_call, 0);
                        const auto* camera = arg<const RE::NiCamera>(a_call, 1);
                        if (!camera) {
                            return {};
                        }
                        return [frustum, camera, before = frustum->viewPosition.x](const Call&, EffectTally& a_tally) {
                            const auto& place = camera->world.translate;
                            a_tally.became("where it looks from", before, frustum->viewPosition.x, place.x);
                            a_tally.check(isNear(frustum->viewPosition.y, place.y, 0.01F) && isNear(frustum->viewPosition.z, place.z, 0.01F), "its place isn't the camera's");
                            a_tally.check(frustum->camera == camera && frustum->freePlane == 0 && frustum->freeOp == 0 && !frustum->skipViewFrustum,
                                "it keeps another camera, or planes and operators from before");
                        };
                    }),
                row("ShadowSceneNode::SetSunLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto* given = arg<const void>(a_call, 1);
                        if (!given) {
                            return {};
                        }
                        const auto* before = scene->sunLight ? static_cast<const void*>(scene->sunLight->light.get()) : nullptr;
                        return [scene, given, before](const Call&, EffectTally& a_tally) {
                            a_tally.check(scene->sunLight && scene->sunLight->light.get() == given, "the scene's sun isn't made around the light it was given");
                            if (before != given) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("ShadowSceneNode::SetCloudSunLight",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* scene = arg<RE::ShadowSceneNode>(a_call, 0);
                        const auto* given = arg<const void>(a_call, 1);
                        if (!given) {
                            return {};
                        }
                        const auto* before = scene->cloudSunLight ? static_cast<const void*>(scene->cloudSunLight->light.get()) : nullptr;
                        return [scene, given, before](const Call&, EffectTally& a_tally) {
                            a_tally.check(scene->cloudSunLight && scene->cloudSunLight->light.get() == given, "the clouds' light isn't made around the one it was given");
                            if (before != given) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSLight::CreateConeGeometry",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* light = arg<RE::BSLight>(a_call, 0);
                        return [light, before = light->geometry.get()](const Call&, EffectTally& a_tally) {
                            a_tally.check(light->geometry && (!before || light->geometry.get() == before), "the light has no cone, or lost the one it had");
                            if (!before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        std::vector<re::EffectRow> combatRows()
        {
            return {
                row("CombatGroup::RemoveTarget",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* target = arg<RE::Actor>(a_call, 1);
                        if (!target) {
                            return {};
                        }
                        const auto left = [group = arg<RE::CombatGroup>(a_call, 0), target] {
                            return std::ranges::count_if(group->targets, [&](const auto& a_target) {
                                return a_target.actor.get().get() == target;
                            });
                        };
                        return [left, before = left()](const Call&, EffectTally& a_tally) {
                            a_tally.became("how often he is a target", before, left(), std::ptrdiff_t{ 0 });
                        };
                    }),
                row("CombatController::AddAimController",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto& list = arg<RE::CombatController>(a_call, 0)->aimControllers;
                        return [&list, aim = arg<RE::CombatAimController>(a_call, 1), before = std::ranges::count(list, arg<RE::CombatAimController>(a_call, 1))](const Call&,
                                   EffectTally& a_tally) {
                            a_tally.became("how often it is in the list", before, std::ranges::count(list, aim), before + 1);
                        };
                    }),
                row("CombatController::RemoveAimController",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* controller = arg<RE::CombatController>(a_call, 0);
                        const auto* aim = arg<RE::CombatAimController>(a_call, 1);
                        return [controller, aim, before = std::ranges::count(controller->aimControllers, aim)](const Call&, EffectTally& a_tally) {
                            a_tally.became("how often it is in the list", before, std::ranges::count(controller->aimControllers, aim), (std::max)(before - 1, std::ptrdiff_t{ 0 }));
                            a_tally.check(before != 1 || (controller->aimController != aim && controller->aimPointController != aim), "the one that is gone still aims");
                        };
                    }),
                row("CombatController::AddTargetSelector",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto& list = arg<RE::CombatController>(a_call, 0)->targetSelectors;
                        return [&list, selector = arg<RE::CombatTargetSelector>(a_call, 1), before = list.size()](const Call&, EffectTally& a_tally) {
                            a_tally.became("the number of selectors", before, list.size(), before + 1);
                            a_tally.check(!list.empty() && list.back() == selector, "the last selector isn't the one it was given");
                        };
                    }),
                // a gun or a bow by its record: a pair with anything else has to be refused
                row("CombatInventory::AddCompositeItem",
                    Needs::BothAnswers,
                    [](const Call& a_call) -> Judge {
                        const auto* object = arg<RE::BGSObjectInstance>(a_call, 1)->object;
                        const auto* weapon = object && object->GetFormType() == RE::ENUM_FORM_ID::kWEAP ? static_cast<const RE::TESObjectWEAP*>(object) : nullptr;
                        const bool shoots = weapon && (weapon->weaponData.type == RE::WEAPON_TYPE::kBow || weapon->weaponData.type == RE::WEAPON_TYPE::kGun);
                        return [shoots](const Call& a_done, EffectTally& a_tally) {
                            // a gun can still be refused, for one the actor can't use
                            if (!shoots || answer(a_done)) {
                                a_tally.answered(answer(a_done), shoots, "for a gun or a bow, or something else");
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(joined({ scriptRows(), lightRows(), combatRows() }));
            return all;
        }

        /**
         * An array nothing holds any more but the VM is gone after each of the two cleanups, and one the probe still holds is not.
         */
        Step freesArrays(Context& ctx)
        {
            Tally tally;
            auto* game = RE::GameVM::GetSingleton();
            const auto held = game ? game->GetVM() : nullptr;
            auto* vm = static_cast<VM*>(held.get());
            if (!vm) {
                return Step::fail("there is no VM");
            }
            const auto has = [vm](const Array* a_array) {
                const RE::BSAutoLock lock{ vm->arraysLock };
                return std::ranges::any_of(vm->arrays, [&](const auto& a_entry) {
                    return a_entry.get() == a_array;
                });
            };
            const auto judge = [&](const std::string_view a_binding, const auto& a_clean) {
                RE::BSTSmartPointer<Array> kept;
                RE::BSTSmartPointer<Array> dropped;
                const TypeInfo type(TypeInfo::RawType::kInt);
                if (!vm->CreateArray(type, 3, kept) || !vm->CreateArray(type, 5, dropped) || !kept || !dropped) {
                    return;
                }
                const auto* gone = dropped.get();
                dropped.reset();
                const bool waited = has(gone);
                a_clean();
                tally.check(a_binding, waited && !has(gone) && has(kept.get()), [&] {
                    return std::format("the array was {}in the VM's list before, the dropped one is {} and the held one {}",
                        waited ? "" : "not ",
                        has(gone) ? "still there" : "gone",
                        has(kept.get()) ? "there" : "gone");
                });
            };
            constexpr float LONG_ENOUGH = 1000.0F;
            judge("BSScript::Internal::VirtualMachine::ProcessArrayCleanup", [&] {
                // one call goes over a part of the list, from where the last one stopped
                for (int i = 0; i < 4; ++i) {
                    (void)vm->ProcessArrayCleanup(LONG_ENOUGH);
                }
            });
            judge("BSScript::Internal::VirtualMachine::ForceFullGarbageCollection", [&] {
                vm->ForceFullGarbageCollection();
            });
            return tally.result(ctx);
        }

        REBENCH_PROBE("R39", "script-cleanup", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the VM's two cleanups free an array the probe let go and leave the one it holds",
            },
            freesArrays);

        REBENCH_PROBE("R39", "world-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls of the VM's, the lights' and combat's functions changed: run it after a load, a fight and a script's work",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& ctx) -> Step {
                return watches().judge(ctx);
            });
    }
}
