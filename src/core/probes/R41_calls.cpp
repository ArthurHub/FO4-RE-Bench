// The functions of the R41 rows whose start has no room for a hook: watched at each of their calls instead.

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/ActiveEffect.h"
#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWaterForm.h"
#include "RE/Bethesda/TESWaterObject.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"
#include "core/probes/R41_water.h"

namespace re_bench::probe::r41
{
    namespace
    {
        // ------------------------------------------------------------------------------------------------ the watches at the calls

        /**
         * The judges of this thread's calls that haven't returned.
         */
        OpenCalls<Judge>& openCalls()
        {
            thread_local OpenCalls<Judge> open;
            return open;
        }

        /**
         * One function that is watched at every direct call of it.
         */
        struct CallEntry
        {
            re::EffectRow row;
            std::string name;
            EffectTally tally;
            re::Watch* watch = nullptr;

            explicit CallEntry(re::EffectRow a_row)
                : row(std::move(a_row)),
                  name("effect at the calls of " + std::string(row.binding)),
                  tally(row.needs)
            {}
        };

        /**
         * Writes a hook on every call of an entry's function. The after-check goes in first: a call that has a before without an after would
         * leave its judge open.
         */
        void installAtCalls(CallEntry& a_entry)
        {
            if (a_entry.watch) {
                return;
            }
            const auto function = a_entry.row.function();
            a_entry.watch = &re::installWatch({ .binding = a_entry.name, .function = function, .shape = a_entry.row.shape, .sites = d_common::callsOf(function) }, true);
            if (!a_entry.watch->written()) {
                return;
            }
            a_entry.watch->setAfter([own = &a_entry](const Call& a_call) {
                if (const auto judge = openCalls().pop(own); judge && *judge) {
                    (*judge)(a_call, own->tally);
                }
            });
            a_entry.watch->setBefore([own = &a_entry](const Call& a_call) {
                openCalls().push(own, own->tally.wantsMore() ? own->row.start(a_call) : Judge());
            });
        }

        // --------------------------------------------------------------------------------------------------------- the rows

        Rows callRows()
        {
            return {
                // a crime of somebody else gets the faction, and no bounty
                row("Actor::AddCrimeTrackingFactionCrimeGold",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* crime = arg<RE::Crime>(a_call, 1);
                        if (!crime) {
                            return {};
                        }
                        const auto criminal = crime->criminal ? crime->criminal.get() : RE::NiPointer<RE::Actor>();
                        const bool byPlayer = criminal && criminal.get() == RE::PlayerCharacter::GetSingleton();
                        return [crime, byPlayer, faction = crime->crimeFaction, gold = crime->crimeGoldAdded](const Call&, EffectTally& a_tally) {
                            a_tally.check(!faction || crime->crimeFaction == faction, "a crime that had its faction has another");
                            a_tally.check(byPlayer || crime->crimeGoldAdded == gold, "a crime that isn't the player's has another bounty");
                            if ((!faction && crime->crimeFaction) || crime->crimeGoldAdded != gold) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("PlayerCamera::MovePhysicsBodyToWorld",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* camera = arg<RE::PlayerCamera>(a_call, 0);
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 2);
                        auto* world = cell ? cell->GetbhkWorld() : nullptr;
                        if (!world) {
                            return {};
                        }
                        const void* wanted = world->worldNP._ptr;
                        if (!wanted) {
                            return {};
                        }
                        return [camera, wanted, before = static_cast<const void*>(camera->physicsWorld._ptr)](const Call&, EffectTally& a_tally) {
                            constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
                            const void* now = camera->physicsWorld._ptr;
                            a_tally.check(now == wanted && at<std::uint32_t>(&camera->cameraBodyID, 0) != NO_BODY, "the camera's body isn't in the new cell's world");
                            if (now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESWaterSystem::AddLODWater",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::TESWaterSystem>(a_call, 0);
                        const auto* object = arg<RE::NiAVObject>(a_call, 1);
                        const auto* parent = arg<RE::NiNode>(a_call, 3);
                        const auto* bound = arg<RE::NiNode>(a_call, 4);
                        if (!object || !arg<RE::TESWorldSpace>(a_call, 2) || !bound) {
                            return {};
                        }
                        return [system, object, parent, bound, had = hasWater(*system, object)](const Call&, EffectTally& a_tally) {
                            // a worldspace without distant water gets none
                            const bool has = hasWater(*system, object);
                            a_tally.check((has || !had) && (!has || bound->parent == parent), "the water's node isn't under the one it was given");
                            if (has && !had) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESWorldSpace::AssignPersistentRefsToCell",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 1);
                        if (!cell) {
                            return {};
                        }
                        return [cell, before = cell->references.size()](const Call&, EffectTally& a_tally) {
                            const auto now = cell->references.size();
                            bool areItsOwn = true;
                            for (auto i = before; i < now; ++i) {
                                areItsOwn &= cell->references[i] && cell->references[i]->parentCell == cell;
                            }
                            a_tally.check(now >= before && areItsOwn, "the cell lost references, or got ones that are another cell's");
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the actor value moves the way the change says; a resistance or a perk may make it smaller
                row(
                    "ValueModifierEffect::ModifyActorValue",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* effect = arg<RE::ValueModifierEffect>(a_call, 0);
                        auto* actor = arg<RE::Actor>(a_call, 1);
                        auto* asked = arg<RE::ActorValueInfo>(a_call, 3);
                        auto* value = asked ? asked : effect->actorValue;
                        if (!actor || !value) {
                            return {};
                        }
                        return [actor, value, by = a_call.floats[0], before = actor->GetActorValue(*value)](const Call&, EffectTally& a_tally) {
                            const float now = actor->GetActorValue(*value);
                            const float moved = now - before;
                            a_tally.check(isNear(moved, 0.0F, 1e-3F) || (moved > 0.0F) == (by > 0.0F), [&] {
                                return std::format("a change by {} moved the value from {} to {}", by, before, now);
                            });
                            if (!isNear(moved, 0.0F, 1e-3F)) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThisIntFloat),
            };
        }

        std::vector<std::unique_ptr<CallEntry>>& entries()
        {
            static auto all = [] {
                std::vector<std::unique_ptr<CallEntry>> made;
                for (auto& one : callRows()) {
                    made.push_back(std::make_unique<CallEntry>(std::move(one)));
                }
                return made;
            }();
            return all;
        }

        REBENCH_PROBE("R41", "call-site-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls changed, for the functions that can only be hooked at their calls: run it after a theft, a wound, a way through the "
                               "wasteland and a door",
                .atLoad =
                    [] {
                        for (auto& entry : entries()) {
                            installAtCalls(*entry);
                        }
                    },
            },
            [](Context& a_ctx) -> Step {
                std::string wrong;
                std::uint32_t judged = 0;
                for (const auto& entry : entries()) {
                    const std::string binding(entry->row.binding);
                    if (!entry->watch || !entry->watch->written()) {
                        wrong += std::format("{} isn't watched: {}; ", binding, entry->watch ? entry->watch->failure() : "the hooks weren't written at load");
                        continue;
                    }
                    a_ctx.note(binding, std::format("{} (called {} times)", entry->tally.text(), entry->watch->calls()));
                    if (entry->tally.state() == EffectState::Wrong) {
                        wrong += std::format("{}: {}; ", binding, entry->tally.text());
                    }
                    judged += entry->tally.state() == EffectState::Judged ? 1 : 0;
                }
                if (!wrong.empty()) {
                    return Step::fail(wrong);
                }
                return judged > 0 ? Step::pass(std::format("{} functions did what they say", judged)) : Step::skip("the engine called none of them with something to judge yet");
            });
    }
}
