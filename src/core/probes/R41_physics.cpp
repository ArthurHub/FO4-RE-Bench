// What the engine's own calls change in Havok: cloth and its worlds, physics systems made and scaled, a world's step, and eased ragdoll limits.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/bhkPhysicsSystem.h"
#include "RE/Havok/hclWorld.h"
#include "RE/Havok/hkMap.h"
#include "RE/Havok/hkRootLevelContainer.h"
#include "RE/Havok/hknpAction.h"
#include "RE/Havok/hknpWorld.h"
#include "RE/NetImmerse/NiBinaryStream.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiStream.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"

namespace re_bench::probe::r41
{
    namespace
    {
        // ------------------------------------------------------------------------------------------------------------- cloth

        // the list of a mesh's simulated cloths, and the world they are in
        constexpr std::size_t CLOTHS_AT = 0x60;
        constexpr std::size_t CLOTH_COUNT_AT = 0x70;
        constexpr std::size_t CLOTH_WORLD_AT = 0x78;

        std::uint32_t clothsOf(const RE::BSClothExtraData* a_extra)
        {
            return at<std::uint32_t>(a_extra, CLOTH_COUNT_AT);
        }

#if defined(ENABLE_FALLOUT_VR)
        /**
         * Whether each cloth of an extra data that has a set of bones has the switch as wanted.
         */
        bool settleIs(const RE::BSClothExtraData* a_extra, const bool a_wanted)
        {
            constexpr std::size_t SETS_AT = 0x40;
            constexpr std::size_t SET_COUNT_AT = 0x48;
            constexpr std::size_t SETTLES_AT = 0x1B7;
            const auto* const* cloths = at<const std::byte* const*>(a_extra, CLOTHS_AT);
            for (std::uint32_t i = 0; i < clothsOf(a_extra); ++i) {
                if (at<std::int32_t>(cloths[i], SET_COUNT_AT) > 0) {
                    const auto* const* sets = at<const std::byte* const*>(cloths[i], SETS_AT);
                    if (at<bool>(sets[0], SETTLES_AT) != a_wanted) {
                        return false;
                    }
                }
            }
            return true;
        }
#endif

        Rows clothRows()
        {
            return {
                row("BSClothUtils::CreateClothFor3d", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = reinterpret_cast<const RE::BSClothExtraData*>(a_done.result);
                    if (made) {
                        a_tally.check(className(made) == "BSClothExtraData" && clothsOf(made) > 0, "the object's cloth isn't simulated");
                        a_tally.changed();
                    }
                })),
                row("BSClothExtraData::CreateInstance",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(clothsOf(arg<RE::BSClothExtraData>(a_call, 0)));
                        },
                        [](const std::uint32_t a_before, const std::uint32_t a_after, const Call& a_done) {
                            return (a_after != 0) == answer(a_done) && (a_before == 0 || a_after == a_before);
                        },
                        "the answer isn't whether there are cloths now, or some were made twice")),
                row("BSClothExtraData::SetWorld",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* extra = arg<RE::BSClothExtraData>(a_call, 0);
                        if (clothsOf(extra) == 0) {
                            return {};
                        }
                        return [extra, before = at<const void*>(extra, CLOTH_WORLD_AT), wanted = static_cast<const void*>(arg<std::byte>(a_call, 1))](const Call&,
                                   EffectTally& a_tally) {
                            a_tally.became("the cloths' world", before, at<const void*>(extra, CLOTH_WORLD_AT), wanted);
                        };
                    }),
#if defined(ENABLE_FALLOUT_VR)
                row("BSClothExtraData::SetSettleOnTransitionToSim",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* extra = arg<RE::BSClothExtraData>(a_call, 0);
                        const bool wanted = flag(a_call, 1);
                        return [extra, wanted, before = settleIs(extra, wanted)](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether every cloth has the switch", before, settleIs(extra, wanted), true);
                        };
                    }),
#endif
                row("hclWorld::addClothInstance",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::hclWorld>(a_call, 0);
                        const auto* cloth = arg<RE::hclClothInstance>(a_call, 1);
                        return [world, cloth, before = world->clothInstances.size()](const Call&, EffectTally& a_tally) {
                            const auto& cloths = world->clothInstances;
                            a_tally.became("the count of the world's cloths", before, cloths.size(), before + 1);
                            a_tally.check(cloths.size() > 0 && cloths[cloths.size() - 1] == cloth, "the last one is another cloth");
                        };
                    }),
            };
        }

        // --------------------------------------------------------------------------------------------------- systems and files

        Rows systemRows()
        {
            return {
                // the stream's own place says how much was read
                row("bhkStream::LoadBinary",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* stream = arg<RE::NiStream>(a_call, 0);
                        const auto* object = arg<const void*>(a_call, 1);
                        const auto* reader = stream->istr;
                        if (!reader) {
                            return {};
                        }
                        return [reader, object, before = reader->absoluteCurrentPos](const Call& a_done, EffectTally& a_tally) {
                            constexpr std::uint32_t COUNT_ONLY = 4;
                            const auto read = static_cast<std::uint32_t>(reader->absoluteCurrentPos - before);
                            const auto said = static_cast<std::uint32_t>(a_done.result);
                            a_tally.check(said == read, [&] {
                                return std::format("it says {} bytes, the stream went on by {}", said, read);
                            });
                            a_tally.check(said <= COUNT_ONLY || *object, "a block with data gave no object");
                            if (said > COUNT_ONLY) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("hknpPhysicsSystemData::ScaleSystem", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* out = arg<RE::hknpPhysicsSystemData>(a_done, 0);
                    const auto* in = arg<RE::hknpPhysicsSystemData>(a_done, 1);
                    const float scale = at<float>(arg<std::byte>(a_done, 2), 0);
                    a_tally.check(a_done.result == a_done.args[0], "it doesn't answer the copy");
                    bool isScaled = out->bodyCinfos.size() == in->bodyCinfos.size() && out->constraintCinfos.size() == in->constraintCinfos.size();
                    // a body at the middle, or a scale of 1, shows nothing
                    bool hasMoved = false;
                    for (std::int32_t i = 0; isScaled && i < static_cast<std::int32_t>(in->bodyCinfos.size()); ++i) {
                        for (std::size_t axis = 0; axis < 3; ++axis) {
                            const float from = at<float>(&in->bodyCinfos[i].position, axis * sizeof(float));
                            const float to = at<float>(&out->bodyCinfos[i].position, axis * sizeof(float));
                            isScaled &= isNear(to, from * scale, 1e-3F + std::abs(from) * 1e-3F);
                            hasMoved |= !isNear(to, from, 1e-2F);
                        }
                    }
                    a_tally.check(isScaled, [&] {
                        return std::format("the copy's bodies aren't where a scale of {} puts them", scale);
                    });
                    if (hasMoved) {
                        a_tally.changed();
                    }
                })),
                // each entry of the game's map goes into Havok's
                row("AddStateMachineTemplateToMap",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* from = arg<RE::BSTHashMap<std::uint16_t, RE::hkbStateMachine*>>(a_call, 0);
                        const auto* to = arg<std::byte>(a_call, 1);
                        // hkMap: its entries, then the count of the used ones
                        constexpr std::size_t USED_AT = 8;
                        constexpr std::uint32_t WITHOUT_OWNERSHIP = 0x7FFFFFFF;
                        const auto used = [to] {
                            return at<std::uint32_t>(to, USED_AT) & WITHOUT_OWNERSHIP;
                        };
                        if (from->size() == 0) {
                            return {};
                        }
                        return [from, used, before = used(), count = static_cast<std::uint32_t>(from->size())](const Call&, EffectTally& a_tally) {
                            const auto now = used();
                            a_tally.check(from->size() == count, "the map it reads has changed");
                            a_tally.check(now >= before && now <= before + count && now >= count, [&] {
                                return std::format("{} state machines, and Havok's map went from {} to {}", count, before, now);
                            });
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // --------------------------------------------------------------------------------------------------------- the step

        using Stage = RE::hknpWorld::SimulationStage;

        std::uint32_t stageOf(const RE::hknpWorld* a_world)
        {
            return at<std::uint32_t>(&a_world->simulationStage, 0);
        }

        constexpr std::uint32_t stage(const Stage a_stage)
        {
            return static_cast<std::uint32_t>(a_stage);
        }

        Rows stepRows()
        {
            return {
                row("hknpWorld::PreCollide",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::hknpWorld>(a_call, 0);
                        const auto before = stageOf(world);
                        if (before != stage(Stage::kDone) && before != stage(Stage::kPostSolve)) {
                            return {};
                        }
                        return [world, before](const Call&, EffectTally& a_tally) {
                            a_tally.became("the world's stage", before, stageOf(world), stage(Stage::kCollide));
                        };
                    }),
                row("hknpWorld::GenerateCollideTasks",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::hknpWorld>(a_call, 0);
                        const auto* data = arg<const void*>(a_call, 3);
                        const auto before = stageOf(world);
                        return [world, data, before](const Call&, EffectTally& a_tally) {
                            const auto now = stageOf(world);
                            if (before == stage(Stage::kPostCollide)) {
                                a_tally.check(*data, "the first half is over, and there is nothing for the solver");
                                a_tally.changed();
                            } else {
                                a_tally.check(now >= stage(Stage::kCollide) && now <= stage(Stage::kPostCollide), [&] {
                                    return std::format("the world's stage went from {:#x} to {:#x}", before, now);
                                });
                            }
                        };
                    }),
                row("hknpWorld::GenerateSolveTasks",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::hknpWorld>(a_call, 0);
                        const auto* data = arg<const void*>(a_call, 1);
                        const auto before = stageOf(world);
                        const bool hadData = *data != nullptr;
                        return [world, data, before, hadData](const Call&, EffectTally& a_tally) {
                            const auto now = stageOf(world);
                            // the call after the last solve ends the step, and hands the solver's data back
                            if (before == stage(Stage::kPostSolve)) {
                                a_tally.became("the world's stage", before, now, stage(Stage::kDone));
                                a_tally.check(!*data || !hadData, "the step is over, and the solver's data is still there");
                            } else {
                                a_tally.check(now >= before && now >= stage(Stage::kPreSolve), [&] {
                                    return std::format("the world's stage went from {:#x} to {:#x}", before, now);
                                });
                            }
                        };
                    }),
                // -1 seconds: the limits aren't on their way back
                row("hknpEaseConstraintsAction::LoosenConstraints",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto isOnItsWay = [action = arg<RE::hknpEaseConstraintsAction>(a_call, 0)] {
                            return !isNear(action->duration, -1.0F) || !isNear(action->timePassed, 0.0F);
                        };
                        return [isOnItsWay, before = isOnItsWay()](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the limits are on their way back", before, isOnItsWay(), false);
                        };
                    }),
                row(
                    "hknpEaseConstraintsAction::RestoreConstraints",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* action = arg<RE::hknpEaseConstraintsAction>(a_call, 0);
                        return [action, before = action->duration, wanted = a_call.floats[0]](const Call&, EffectTally& a_tally) {
                            a_tally.became("the time the limits take", before, action->duration, wanted);
                            a_tally.check(isNear(action->timePassed, 0.0F), "some of it is over already");
                        };
                    },
                    re::WatchShape::ThisIntFloat),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { clothRows, systemRows, stepRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "physics-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls changed in cloth, physics systems, the step of a world and eased limits: run it after a town and a death",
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
