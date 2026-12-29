// What the engine's own calls change in cells and worldspaces.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSGrassManager.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R41_common.h"
#include "core/probes/R41_table.h"

namespace re_bench::probe::r41
{
    namespace
    {
        using CellState = RE::TESObjectCELL::CELL_STATE;

        CellState stateOf(const RE::TESObjectCELL& a_cell)
        {
            return a_cell.cellState.get();
        }

        // ------------------------------------------------------------------------------------------------------ one cell

        /**
         * The key of an exterior cell in its worldspace's map, by its place in the grid.
         */
        std::uint32_t keyOf(RE::TESObjectCELL& a_cell)
        {
            std::int32_t x = 0;
            std::int32_t y = 0;
            a_cell.GetDataXandY(x, y);
            return static_cast<std::uint32_t>(x) << 16 | (static_cast<std::uint32_t>(y) & 0xFFFF);
        }

        Rows cellRows()
        {
            return {
                row("TESObjectCELL::AttachToWorld",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 0);
                        const auto* root = arg<RE::NiNode>(a_call, 1);
                        return [cell, root, before = stateOf(*cell)](const Call&, EffectTally& a_tally) {
                            a_tally.check(stateOf(*cell) >= CellState::kAttaching && !cell->cellDetached, "the cell isn't being attached after it");
                            if (before >= CellState::kAttaching) {
                                return;
                            }
                            const auto* node = cell->loadedData ? cell->loadedData->cell3D.get() : nullptr;
                            a_tally.check(!root || !node || node->parent == root, "the cell's node hangs on another one than was given");
                            a_tally.changed();
                        };
                    }),
                row("TESObjectCELL::Detach",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 0);
                        if (stateOf(*cell) != CellState::kAttached) {
                            return {};
                        }
                        return [cell](const Call&, EffectTally& a_tally) {
                            a_tally.became("the cell's state",
                                static_cast<std::int32_t>(CellState::kAttached),
                                static_cast<std::int32_t>(stateOf(*cell)),
                                static_cast<std::int32_t>(CellState::kLoaded));
                            a_tally.check(cell->cellDetached && (!cell->loadedData || !cell->loadedData->refsFullyLoaded), "it still counts as one with all of its references");
                        };
                    }),
                row("TESObjectCELL::CreateCellData",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(static_cast<const void*>(arg<RE::TESObjectCELL>(a_call, 0)->cellData));
                        },
                        [](const void*, const void* a_after, const Call&) {
                            return a_after != nullptr;
                        },
                        "the cell has no data after it")),
                row("TESObjectCELL::CreateWorld", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* world = reinterpret_cast<const RE::bhkWorld*>(a_done.result);
                    const auto center = *arg<RE::NiPoint3>(a_done, 0);
                    const RE::NiPoint3 wanted{ center.x, center.y, arg<RE::TESObjectCELL>(a_done, 1) ? center.z : 0.0F };
                    RE::NiPoint3 origin;
                    // Havok moves the middle by whole steps of the broad phase
                    float step = 1.0F;
                    if (world && world->worldNP) {
                        world->GetOrigin(origin);
                        const auto& scale = world->worldNP->intSpaceUtil.bitScaleInv;
                        step += (std::max)({ scale.x, scale.y, scale.z }) * RE::HK_TO_BS_SCALE;
                    }
                    a_tally.check(world && world->worldNP && isNear(origin, wanted, step), [&] {
                        return std::format("a world with its middle at {}, asked for at {}", text(origin), text(wanted));
                    });
                })),
                // it moves only when the point is further off than the border of the world's inner part
                row("TESObjectCELL::MoveExteriorWorld",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cells = RE::ExteriorCellSingleton::GetSingleton();
                        const auto* world = cells ? cells->exteriorWorld.get() : nullptr;
                        if (!world) {
                            return {};
                        }
                        RE::NiPoint3 before;
                        world->GetOrigin(before);
                        return [world, before, point = *arg<RE::NiPoint3>(a_call, 0)](const Call&, EffectTally& a_tally) {
                            RE::NiPoint3 now;
                            world->GetOrigin(now);
                            // the border around the middle, 63488 units on each side, and a rounding
                            constexpr float BORDER = 63488.0F + 2.0F;
                            a_tally.check(std::abs(point.x - now.x) <= BORDER && std::abs(point.y - now.y) <= BORDER, [&] {
                                return std::format("the world's middle is at {}, too far from {}", text(now), text(point));
                            });
                            if (!isNear(before, now, 1.0F)) {
                                a_tally.changed();
                            }
                        };
                    }),
                // the getter asks for the same entry that the load fills in
                row("TESObjectCELL::LoadAndAttachVisibilityData",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(arg<RE::TESObjectCELL>(a_call, 0)->HasPrecomputedVisibilityData());
                        },
                        [](const bool a_before, const bool a_after, const Call& a_done) {
                            const auto* cell = arg<RE::TESObjectCELL>(a_done, 0);
                            return (a_after || !a_before) && (!a_after || cell->visibilityData);
                        },
                        "the cell's visibility isn't there after it")),
                row("TESObjectCELL::PerformCellNodeAttach",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* reference = arg<RE::TESObjectREFR>(a_call, 1);
                        const auto* node = reference ? reference->Get3D() : nullptr;
                        const auto* parent = arg<RE::NiNode>(a_call, 2);
                        // one that looks for a room may end under the room's node
                        if (!node || flag(a_call, 3)) {
                            return {};
                        }
                        return [reference, node, parent, before = static_cast<const void*>(node->parent)](const Call&, EffectTally& a_tally) {
                            if (reference->Get3D() == node) {
                                a_tally.became("the node over the reference's 3D", before, static_cast<const void*>(node->parent), static_cast<const void*>(parent));
                            }
                        };
                    }),
                // done once nothing is queued any more, after a count of frames that this very call counts down
                row("TESObjectCELL::UpdateAllRefsLoaded",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 0);
                        const auto* data = cell->loadedData;
                        // other threads change the counts of what is queued: only a cell that waits for nothing is judged
                        if (!data || (data->refsFullyLoaded && !data->decalsQueued) || data->queuedRefCount != 0 || data->criticalQueuedRefCount != 0 ||
                            at<std::uint32_t>(data, 0x210) == 0) {
                            return {};
                        }
                        return [cell, data, before = data->refsFullyLoaded, delay = data->refsAttachedDelay](const Call&, EffectTally& a_tally) {
                            if (cell->loadedData != data) {
                                return;
                            }
                            if (delay != 0) {
                                a_tally.became("the frames that are left", delay, data->refsAttachedDelay, delay - 1);
                                a_tally.check(data->refsFullyLoaded == before, "the cell counts as loaded before the frames are over");
                            } else {
                                a_tally.became("whether all references are there", before, data->refsFullyLoaded, true);
                            }
                        };
                    }),
                row("TESObjectCELL::ClearReference3D",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* cell = arg<RE::TESObjectCELL>(a_call, 0);
                        const auto* data = cell->loadedData;
                        if (!data) {
                            return {};
                        }
                        return [cell, data, had = data->cell3D != nullptr](const Call&, EffectTally& a_tally) {
                            if (cell->loadedData == data) {
                                a_tally.became("whether the cell has 3D", had, data->cell3D != nullptr, false);
                                const bool hasNone = std::ranges::none_of(cell->references, [](const auto& a_one) {
                                    return a_one && a_one.get() != RE::PlayerCharacter::GetSingleton() && a_one->Get3D();
                                });
                                a_tally.check(hasNone, "a reference of it still has its 3D");
                            }
                        };
                    }),
                row("TESObjectCELL::LoadAllTempData",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            constexpr std::uint16_t TEMP_DATA_THERE = 0x10;
                            return std::optional((arg<RE::TESObjectCELL>(a_call, 0)->cellFlags.underlying() & TEMP_DATA_THERE) != 0);
                        },
                        [](const bool, const bool a_after, const Call&) {
                            return a_after;
                        },
                        "the cell doesn't say that its references are there")),
                row("TESObjectLAND::Attach3D",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            constexpr std::uint32_t ATTACHED = 8;
                            const auto* land = arg<RE::TESObjectLAND>(a_call, 0);
                            return land->loadedData ? std::optional((land->data.flags.underlying() & ATTACHED) != 0) : std::nullopt;
                        },
                        [](const bool a_before, const bool a_after, const Call& a_done) {
                            const auto* data = arg<RE::TESObjectLAND>(a_done, 0)->loadedData;
                            const bool hasParents = std::ranges::all_of(data->mesh, [](const RE::NiNode* a_quad) {
                                return !a_quad || a_quad->parent;
                            });
                            return (a_after || !a_before) && (!a_after || hasParents);
                        },
                        "a quarter of the land hangs on nothing")),
                row("BGSGrassManager::RemoveCellGrass",
                    Needs::Change,
                    becomes(
                        "whether the cell has grass",
                        [](const Call& a_call) {
                            const auto& extra = arg<RE::TESObjectCELL>(a_call, 1)->extraList;
                            return extra && extra->HasType(RE::EXTRA_DATA_TYPE::kCellGrassData);
                        },
                        [](const Call&) {
                            return false;
                        })),
                row("BGSGrassManager::AddCellGrass",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            const auto& extra = arg<RE::TESObjectCELL>(a_call, 1)->extraList;
                            return std::optional(extra && extra->HasType(RE::EXTRA_DATA_TYPE::kCellGrassData));
                        },
                        [](const bool a_before, const bool a_after, const Call&) {
                            return a_after || !a_before;
                        },
                        "the cell has lost its grass by it")),
            };
        }

        // ------------------------------------------------------------------------------------------------- the worldspace

        /**
         * Whether a reference is in the lists of persistent references that its worldspace keeps by place, or in the one of those that move.
         */
        bool isPersistentOf(const RE::TESWorldSpace& a_world, const RE::TESObjectREFR* a_reference)
        {
            const auto has = [a_reference](const auto& a_list) {
                return std::ranges::any_of(a_list, [a_reference](const auto& a_one) {
                    return a_one.get() == a_reference;
                });
            };
            if (has(a_world.mobilePersistentRefs)) {
                return true;
            }
            for (const auto& entry : a_world.fixedPersistentRefMap) {
                if (entry.second && has(*entry.second)) {
                    return true;
                }
            }
            return false;
        }

        /**
         * How many multibounds of a worldspace's references hang on nothing.
         */
        std::uint32_t looseBounds(const RE::TESWorldSpace& a_world)
        {
            std::uint32_t count = 0;
            for (const auto& entry : *a_world.multiboundRefMap) {
                count += entry.second && !entry.second->parent ? 1 : 0;
            }
            return count;
        }

        Rows worldspaceRows()
        {
            return {
                row("TESWorldSpace::AddCell",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* world = arg<RE::TESWorldSpace>(a_call, 0);
                        auto* cell = arg<RE::TESObjectCELL>(a_call, 1);
                        if (!cell || cell->IsInterior()) {
                            return {};
                        }
                        const auto isThere = [world, cell] {
                            return cell->GetPersistentCell() ? world->persistentCell == cell : world->GetCellFromKey(keyOf(*cell)) == cell;
                        };
                        return [world, cell, isThere, before = isThere()](const Call& a_done, EffectTally& a_tally) {
                            const bool now = isThere();
                            a_tally.check(answer(a_done) ? now && cell->worldSpace == world : now == before, "the answer isn't whether the worldspace has the cell now");
                            if (now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESWorldSpace::ReleaseCell",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* world = arg<RE::TESWorldSpace>(a_call, 0);
                        auto* cell = arg<RE::TESObjectCELL>(a_call, 1);
                        if (!cell || cell->IsInterior()) {
                            return {};
                        }
                        const auto key = keyOf(*cell);
                        return [world, cell, key, had = world->GetCellFromKey(key) == cell](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the map has the cell", had, world->GetCellFromKey(key) == cell, false);
                            a_tally.check(!had || !cell->worldSpace, "the cell still names the worldspace");
                        };
                    }),
                row("TESWorldSpace::RemoveFromPersistentRefData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::TESWorldSpace>(a_call, 0);
                        const auto* reference = arg<RE::TESObjectREFR>(a_call, 1);
                        // it asks for the reference's list by its place now, and leaves some alone: only one that was there and goes is judged
                        if (!reference || !isPersistentOf(*world, reference)) {
                            return {};
                        }
                        return [world, reference](const Call&, EffectTally& a_tally) {
                            if (!isPersistentOf(*world, reference)) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESWorldSpace::CreatePortalGraph",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(static_cast<const void*>(arg<RE::TESWorldSpace>(a_call, 0)->portalGraph.get()));
                        },
                        [](const void*, const void* a_after, const Call& a_done) {
                            const auto* world = arg<RE::TESWorldSpace>(a_done, 0);
                            return a_after && world->multiboundNode && world->portalSharedNode && world->multiboundRefMap && world->refMultiboundMap;
                        },
                        "the worldspace has no portal graph, or no nodes for it")),
                row("TESWorldSpace::ClearPortalGraph",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::TESWorldSpace>(a_call, 0);
                        // one that something else holds, too, is left alone
                        const auto* graph = world->portalGraph.get();
                        if (!graph || at<std::uint32_t>(graph, 8) != 1) {
                            return {};
                        }
                        return [world](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether it has a portal graph", true, world->portalGraph != nullptr, false);
                            a_tally.check(!world->multiboundNode && !world->portalSharedNode, "the graph's nodes are still there");
                        };
                    }),
                row("TESWorldSpace::AttachMultiBoundNodes",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* world = arg<RE::TESWorldSpace>(a_call, 0);
                        if (!world->multiboundNode || !world->portalGraph || !world->multiboundRefMap) {
                            return {};
                        }
                        return [world, before = looseBounds(*world)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the count of multibounds that hang on nothing", before, looseBounds(*world), 0U);
                        };
                    }),
                row("TESWorldSpace::LoadLowResMaxHeightData",
                    Needs::Change,
                    looksAt(
                        [](const Call& a_call) {
                            return std::optional(static_cast<const void*>(arg<RE::TESWorldSpace>(a_call, 0)->maxHeightData));
                        },
                        [](const void* a_before, const void* a_after, const Call&) {
                            return !a_before || a_after == a_before;
                        },
                        "data that was there has been read again")),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { cellRows, worldspaceRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "cell-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls changed in cells and worldspaces: run it after going out of an interior, far through the wasteland, and back in",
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
