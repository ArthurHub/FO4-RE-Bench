// What the engine's own calls change in the trees that Scaleform draws the menus from.

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>

#include "RE/Scaleform/Render/Render_TreeNode.h"
#include "RE/Scaleform/Render/Render_Viewport.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        namespace sf = RE::Scaleform::Render;

        // the bits a node's data is marked with when its matrix or its viewport is written: the setters' own
        constexpr std::uint32_t MATRIX = 1;
        constexpr std::uint32_t VIEWPORT = 0x1000;

        /**
         * Some numbers of a node's data that the next capture takes. Asking for them with a setter's own mark changes nothing more than the
         * setter does.
         */
        template <std::size_t Size>
        std::array<std::uint32_t, Size> dataOf(sf::TreeNode* a_node, const std::uint32_t a_mark, const std::size_t a_place)
        {
            std::array<std::uint32_t, Size> values{};
            if (const auto* data = a_node->GetWritableData(a_mark)) {
                std::memcpy(values.data(), reinterpret_cast<const std::byte*>(data) + a_place, sizeof(values));
            }
            return values;
        }

        template <std::size_t Size>
        std::array<std::uint32_t, Size> numbersOf(const void* a_from)
        {
            std::array<std::uint32_t, Size> values{};
            std::memcpy(values.data(), a_from, sizeof(values));
            return values;
        }

        /**
         * The start of a row for a setter of a node's data: what it is given stands there after it.
         */
        template <std::size_t Size>
        Start sets(const std::uint32_t a_mark, const std::size_t a_place, const std::string_view a_wrong)
        {
            return [a_mark, a_place, a_wrong](const Call& a_call) -> Judge {
                auto* node = arg<sf::TreeNode>(a_call, 0);
                return [node, a_mark, a_place, a_wrong, before = dataOf<Size>(node, a_mark, a_place), wanted = numbersOf<Size>(arg<void>(a_call, 1))](const Call&,
                           EffectTally& a_tally) {
                    const auto now = dataOf<Size>(node, a_mark, a_place);
                    a_tally.check(now == wanted, a_wrong);
                    if (before != now) {
                        a_tally.changed();
                    }
                };
            };
        }

        Rows treeRows()
        {
            return {
                row("Scaleform::Render::TreeNode::SetMatrix", Needs::Change, sets<8>(MATRIX, 0x10, "the node's data has another matrix")),
                row("Scaleform::Render::TreeRoot::SetViewport", Needs::Change, sets<11>(VIEWPORT, 0xA0, "the tree's data has another viewport")),
                row("Scaleform::Render::TreeContainer::Insert",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* container = arg<sf::TreeContainer>(a_call, 0);
                        const auto* node = arg<sf::TreeNode>(a_call, 2);
                        return [container, node, before = node->parent, size = container->GetSize()](const Call& a_done, EffectTally& a_tally) {
                            if (!answer(a_done)) {
                                return;
                            }
                            a_tally.check(node->parent == container && container->GetSize() == size + 1, [&] {
                                return std::format("the container has {} children after {}, or isn't the node's parent", container->GetSize(), size);
                            });
                            if (before != node->parent) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(treeRows());
            return all;
        }

        REBENCH_PROBE("R42", "tree-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in the trees the menus are drawn from: run it after a while with the HUD and a few menus opened",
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
