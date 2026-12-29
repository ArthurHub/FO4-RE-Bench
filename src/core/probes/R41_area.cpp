// What the engine's own calls change in the grid of loaded cells, in distant terrain and in the water system.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSTerrainManager.h"
#include "RE/Bethesda/GridCellArray.h"
#include "RE/Bethesda/NavMesh.h"
#include "RE/Bethesda/NavMeshObstacleCoverManager.h"
#include "RE/Bethesda/TES.h"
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
        using CellState = RE::TESObjectCELL::CELL_STATE;

        // ------------------------------------------------------------------------------------------------ the loaded area

        std::uint32_t attachedCells(const RE::GridCellArray& a_grid)
        {
            std::uint32_t count = 0;
            for (std::uint32_t i = 0; i < a_grid.dimension * a_grid.dimension; ++i) {
                const auto* cell = a_grid.gridCell[i].cell;
                count += cell && cell->cellState.get() == CellState::kAttached ? 1 : 0;
            }
            return count;
        }

        std::uint32_t waitingCells(const RE::GridCellArray& a_grid)
        {
            return a_grid.queuedAttach.size() + a_grid.queuedDetach.size();
        }

        /**
         * How many of the grid's cells have their own 3D and land with data that isn't attached.
         */
        std::uint32_t looseLands(const RE::GridCellArray& a_grid)
        {
            constexpr std::uint32_t ATTACHED = 8;
            std::uint32_t count = 0;
            for (std::uint32_t i = 0; i < a_grid.dimension * a_grid.dimension; ++i) {
                const auto* cell = a_grid.gridCell[i].cell;
                const auto* land = cell && cell->loadedData && cell->loadedData->cell3D ? cell->cellLand : nullptr;
                count += land && land->loadedData && (land->data.flags.underlying() & ATTACHED) == 0 ? 1 : 0;
            }
            return count;
        }

        Rows areaRows()
        {
            return {
                row("TES::SetWorldSpace",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* tes = arg<RE::TES>(a_call, 0);
                        const void* world = arg<RE::TESWorldSpace>(a_call, 1);
                        if (!world) {
                            return {};
                        }
                        return [tes, world, before = static_cast<const void*>(tes->worldSpace)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the loaded world", before, static_cast<const void*>(tes->worldSpace), world);
                        };
                    }),
                row("TES::LoadInterior",
                    Needs::Change,
                    becomes(
                        "the loaded interior",
                        [](const Call& a_call) {
                            return static_cast<const void*>(arg<RE::TES>(a_call, 0)->interiorCell);
                        },
                        [](const Call& a_call) {
                            return static_cast<const void*>(arg<RE::TESObjectCELL>(a_call, 1));
                        })),
                row("TES::LeaveInterior",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* tes = arg<RE::TES>(a_call, 0);
                        return [tes, before = static_cast<const void*>(tes->interiorCell), place = *arg<RE::NiPoint3>(a_call, 1)](const Call&, EffectTally& a_tally) {
                            constexpr float CELL = 4096.0F;
                            const auto x = static_cast<std::int32_t>(std::floor(place.x / CELL));
                            const auto y = static_cast<std::int32_t>(std::floor(place.y / CELL));
                            a_tally.became("the loaded interior", before, static_cast<const void*>(tes->interiorCell), static_cast<const void*>(nullptr));
                            a_tally.check(tes->worldSpace && tes->currentGridX == x && tes->currentGridY == y, [&] {
                                return std::format("the middle of the grid is {}, {}, not {}, {}", tes->currentGridX, tes->currentGridY, x, y);
                            });
                        };
                    }),
                row("TES::DetachGridCells",
                    Needs::Change,
                    becomes(
                        "the count of attached cells",
                        [](const Call& a_call) {
                            return attachedCells(*arg<RE::TES>(a_call, 0)->gridCells);
                        },
                        [](const Call&) {
                            return 0U;
                        })),
                row("TES::HandleQueuedLoadedAreaShift",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* tes = arg<RE::TES>(a_call, 0);
                        return [tes, x = tes->currentGridX, y = tes->currentGridY](const Call&, EffectTally& a_tally) {
                            if (tes->currentGridX == x && tes->currentGridY == y) {
                                return;
                            }
                            a_tally.check(tes->currentGridX == tes->currentQueuedX && tes->currentGridY == tes->currentQueuedY, "the grid isn't where the shift was to");
                            a_tally.check(tes->gridCells->centerX == tes->currentGridX && tes->gridCells->centerY == tes->currentGridY, "the grid's own middle is another one");
                            a_tally.changed();
                        };
                    }),
                // the two numbers are places in the array, not a cell's coordinates; with the queue on the cell waits in it
                row("GridCellArray::AttachToWorld",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* grid = arg<RE::GridCellArray>(a_call, 0);
                        const auto x = number<std::uint32_t>(a_call, 2);
                        const auto y = number<std::uint32_t>(a_call, 3);
                        const auto* cell = x < grid->dimension && y < grid->dimension ? grid->gridCell[x * grid->dimension + y].cell : nullptr;
                        if (!cell) {
                            return {};
                        }
                        return [grid, cell, before = cell->cellState.get()](const Call&, EffectTally& a_tally) {
                            const bool isQueued = std::ranges::any_of(grid->queuedAttach, [cell](const auto& a_one) {
                                return a_one.cell == cell;
                            });
                            const bool isDone = isQueued || cell->cellState.get() >= CellState::kAttaching;
                            a_tally.check(isDone, "the cell is neither attached nor in the queue");
                            if (isDone && before < CellState::kAttaching) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("GridCellArray::AttachAllLand3D",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* grid = arg<RE::GridCellArray>(a_call, 0);
                        return [grid, before = grid->landAttached](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the land is attached", before, grid->landAttached, true);
                            if (!before) {
                                a_tally.check(looseLands(*grid) == 0, "the land of a cell with 3D isn't attached");
                            }
                        };
                    }),
                row("GridCellArray::PerformQueuedCellAttachDetach",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* grid = arg<RE::GridCellArray>(a_call, 0);
                        const auto before = waitingCells(*grid);
                        if (before == 0) {
                            return {};
                        }
                        return [grid, before, all = flag(a_call, 1)](const Call&, EffectTally& a_tally) {
                            const auto now = waitingCells(*grid);
                            a_tally.check(all ? now == 0 : now <= before, [&] {
                                return std::format("{} cells waited, {} wait now", before, now);
                            });
                            if (now != before) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ------------------------------------------------------------------------------------------------- distant terrain

        Rows terrainRows()
        {
            return {
                row("BGSTerrainNode::BuildCellCache", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* node = arg<RE::BGSTerrainNode>(a_done, 0);
                    auto& cells = *arg<RE::BSScrapArray<RE::TESObjectCELL*>>(a_done, 1);
                    const auto level = static_cast<std::int32_t>(node->GetLevel());
                    bool areInside = true;
                    std::uint32_t found = 0;
                    for (auto* cell : cells) {
                        if (cell) {
                            ++found;
                            const auto x = cell->GetDataX();
                            const auto y = cell->GetDataY();
                            areInside &= x >= node->cellX && x < node->cellX + level && y >= node->cellY && y < node->cellY + level;
                        }
                    }
                    a_tally.check(static_cast<std::int32_t>(cells.size()) == level * level && areInside, [&] {
                        return std::format("{} cells for a square of {}, or some outside of it", cells.size(), level);
                    });
                    if (found > 0) {
                        a_tally.changed();
                    }
                })),
                row("BGSTerrainChunk::Attach",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* chunk = arg<RE::BGSTerrainChunk>(a_call, 0);
                        if (!chunk->loaded || !chunk->root) {
                            return {};
                        }
                        return [chunk, before = chunk->attached](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the block is attached", before, chunk->attached, true);
                            a_tally.check(chunk->root && chunk->root->parent && (!chunk->water || chunk->waterAttached), "its node hangs on nothing, or its water isn't there");
                        };
                    }),
                row("BGSTerrainChunk::Detach",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* chunk = arg<RE::BGSTerrainChunk>(a_call, 0);
                        return [chunk, before = chunk->attached](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the block is attached", before, chunk->attached, false);
                            a_tally.check(!chunk->waterAttached && (!chunk->root || !before || !chunk->root->parent), "its node or its water is still in the scene");
                        };
                    }),
                row("BGSTerrainChunk::Prepare",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* chunk = arg<RE::BGSTerrainChunk>(a_call, 0);
                        // one with neither land nor water has nothing to prepare, and keeps its switch
                        if (!chunk->root && !chunk->water) {
                            return {};
                        }
                        return [chunk, before = chunk->prepared](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the block is prepared", before, chunk->prepared, true);
                        };
                    }),
                row("BSNavmeshGrid::Read",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* grid = arg<RE::BSNavmeshGrid>(a_call, 0);
                        return [grid, before = grid->gridSize](const Call&, EffectTally& a_tally) {
                            constexpr std::uint32_t MOST = 0x400;
                            a_tally.check((grid->gridData != nullptr) == (grid->gridSize != 0) && grid->gridSize < MOST, [&] {
                                return std::format("a grid of {}, {} data", grid->gridSize, grid->gridData ? "with" : "without");
                            });
                            const bool hasBounds = grid->gridBoundsMin.x < grid->gridBoundsMax.x && grid->gridBoundsMin.y < grid->gridBoundsMax.y;
                            a_tally.check(grid->gridSize == 0 || hasBounds, "its bounds are inside out");
                            if (grid->gridSize != before) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("NavMeshObstacleCoverManager::ctor", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* made = arg<RE::NavMeshObstacleCoverManager>(a_done, 0);
                    constexpr std::uint32_t FORM_ID = 0x26;
                    constexpr std::uint8_t FORM_TYPE = 0x9A;
                    a_tally.check(a_done.result == a_done.args[0] && made->formID == FORM_ID && static_cast<std::uint8_t>(made->formType.underlying()) == FORM_TYPE,
                        "it has another form ID or type");
                    a_tally.check(className(made) == "NavMeshObstacleCoverManager", "it is something else");
                })),
            };
        }

        // ----------------------------------------------------------------------------------------------------------- water

        Rows waterRows()
        {
            return {
                row(
                    "TESWaterSystem::AddWater",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::TESWaterSystem>(a_call, 0);
                        auto* object = arg<RE::NiAVObject>(a_call, 1);
                        // what has no surface of its own gets a yes and no water
                        if (!object || !object->IsGeometry()) {
                            return {};
                        }
                        return [system, object, form = arg<RE::TESWaterForm>(a_call, 2), had = hasWater(*system, object)](const Call& a_done, EffectTally& a_tally) {
                            const bool has = hasWater(*system, object, form);
                            a_tally.check(!answer(a_done) || has, "it says yes, and the system has no such water");
                            if (!had && has) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThreeIntsFloat),
                row(
                    "TESWaterSystem::AddWaterRecurse",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::TESWaterSystem>(a_call, 0);
                        const auto* object = arg<RE::NiAVObject>(a_call, 1);
                        if (!object) {
                            return {};
                        }
                        return [system, object, before = watersBelow(*system, object)](const Call&, EffectTally& a_tally) {
                            const auto now = watersBelow(*system, object);
                            a_tally.check(now >= before, "waters have gone by it");
                            if (now > before) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThreeIntsFloat),
                row("TESWaterSystem::RemoveWaterRecurse",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::TESWaterSystem>(a_call, 0);
                        const auto* object = arg<RE::NiAVObject>(a_call, 1);
                        if (!object) {
                            return {};
                        }
                        return [system, object, before = watersBelow(*system, object)](const Call&, EffectTally& a_tally) {
                            a_tally.became("the waters below the object", before, watersBelow(*system, object), 0U);
                        };
                    }),
                row("TESWaterSystem::RemoveLODWater",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* system = arg<RE::TESWaterSystem>(a_call, 0);
                        const auto* object = arg<RE::NiAVObject>(a_call, 1);
                        const auto* parent = arg<RE::NiNode>(a_call, 2);
                        if (!object || !object->parent || !parent) {
                            return {};
                        }
                        // the node over the water goes out of the scene, held here so that it can be looked at
                        const RE::NiPointer<RE::NiNode> node(object->parent);
                        return [system, object, parent, node, had = hasWater(*system, object)](const Call&, EffectTally& a_tally) {
                            a_tally.became("whether the system has the water", had, hasWater(*system, object), false);
                            a_tally.check(node->parent != parent, "the water's node still hangs under the one it was to leave");
                        };
                    }),
                row("TESObjectREFR::AddWaterRefToWaterSystem",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* reference = arg<RE::TESObjectREFR>(a_call, 0);
                        const auto* data = reference->loadedData;
                        const auto* object = reference->Get3D();
                        constexpr std::uint16_t HAS_WATER = 8;
                        if (!data || !object || (data->flags & HAS_WATER) != 0) {
                            return {};
                        }
                        const auto* system = RE::TESWaterSystem::GetSingleton();
                        return [reference, data, system, object](const Call&, EffectTally& a_tally) {
                            if (reference->loadedData == data && (data->flags & HAS_WATER) != 0) {
                                a_tally.check(watersBelow(*system, object) > 0, "the reference counts as added, and the system has no water of it");
                                a_tally.changed();
                            }
                        };
                    }),
                row("TESWaterForm::SetWaterMaterial",
                    Needs::Change,
                    becomes(
                        "the form's material",
                        [](const Call& a_call) {
                            return static_cast<const void*>(arg<RE::TESWaterForm>(a_call, 0)->waterShaderMaterial);
                        },
                        [](const Call& a_call) {
                            return static_cast<const void*>(arg<std::byte>(a_call, 1));
                        })),
            };
        }

        /**
         * All of the rows in one set, made on the thread that loads the plugin.
         */
        re::EffectWatches& watches()
        {
            static re::EffectWatches all([] {
                Rows every;
                for (auto part : { areaRows, terrainRows, waterRows }) {
                    for (auto& one : part()) {
                        every.push_back(std::move(one));
                    }
                }
                return every;
            }());
            return all;
        }

        REBENCH_PROBE("R41", "area-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls changed in the loaded area, distant terrain and water: run it after going out of an interior, far through the "
                               "wasteland, and back in",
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
