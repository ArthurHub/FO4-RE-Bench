// Round 18b (r18b), part classes: the missing RTTI classes declared by their identity. classes-vtable-ids checks every
// RTTI and VTABLE entry of the classes the part declares through the running game's own RTTI; classes-gamepad-device
// checks BSPCGamepadDeviceHandler's device member through the engine's own back pointer.

#include <array>
#include <format>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "RE/Bethesda/BSInputDeviceManager.h"
#include "RE/Bethesda/BSTreeManager.h"
#include "RE/Bethesda/MovementPathManagerNullTracker.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r18b_classes
{
    namespace
    {
        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * The decorated name a type descriptor holds at +0x10, or nothing when the address isn't readable.
         */
        std::optional<std::string> descriptorName(const std::uintptr_t descriptor)
        {
            const auto text = REL::guarded_read<std::array<char, 256>>(descriptor + 0x10);
            if (!text) {
                return std::nullopt;
            }
            return std::string(text->data(), strnlen(text->data(), text->size()));
        }

        /**
         * Counts the entries that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int types = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * The RTTI entry is the type descriptor of the class `decorated` names. An ID of 0 (no Address Library
             * ID on this runtime) is counted, not resolved.
             */
            void type(const std::string_view decorated, const REL::RelocationID& id)
            {
                if (!problem.empty()) {
                    return;
                }
                if (id.id() == 0) {
                    ++withoutId;
                    return;
                }
                const auto name = descriptorName(id.address());
                if (!name) {
                    problem = std::format("RTTI {}: ID {} is at no type descriptor", decorated, id.id());
                } else if (*name != decorated) {
                    problem = std::format("RTTI {}: ID {} is the type descriptor of {}", decorated, id.id(), *name);
                } else {
                    ++types;
                }
            }

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (name->decorated != decorated) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkIds(Context& ctx)
        {
            Checked checked;
            checked.type(".?AVBSPCGamepadDeviceHandler@@", RE::BSPCGamepadDeviceHandler::RTTI);
            checked.entry(".?AVBSPCGamepadDeviceHandler@@", RE::BSPCGamepadDeviceHandler::VTABLE);
            checked.type(".?AVMovementPathManagerNullTracker@@", RE::MovementPathManagerNullTracker::RTTI);
            checked.entry(".?AVMovementPathManagerNullTracker@@", RE::MovementPathManagerNullTracker::VTABLE);
            checked.type(".?AVMemOpsThread@BSSystemMonitor@@", RE::BSSystemMonitor::MemOpsThread::RTTI);
            checked.entry(".?AVMemOpsThread@BSSystemMonitor@@", RE::BSSystemMonitor::MemOpsThread::VTABLE);
            checked.type(".?AVSocketThread@BSSystemMonitor@@", RE::BSSystemMonitor::SocketThread::RTTI);
            checked.entry(".?AVSocketThread@BSSystemMonitor@@", RE::BSSystemMonitor::SocketThread::VTABLE);
            checked.type(".?AVIQueryCullingCamera@BSTreeManager@@", RE::BSTreeManager::IQueryCullingCamera::RTTI);
            checked.entry(".?AVIQueryCullingCamera@BSTreeManager@@", RE::BSTreeManager::IQueryCullingCamera::VTABLE);
            checked.type(".?AVShapeInterface@hkcdGskBase@@", RE::hkcdGskBase::ShapeInterface::RTTI);
            checked.entry(".?AVShapeInterface@hkcdGskBase@@", RE::hkcdGskBase::ShapeInterface::VTABLE);
            checked.type(".?AUIRefit@Build@hkcdSimdTreeUtils@@", RE::hkcdSimdTreeUtils::Build::IRefit::RTTI);
            checked.entry(".?AUIRefit@Build@hkcdSimdTreeUtils@@", RE::hkcdSimdTreeUtils::Build::IRefit::VTABLE);
            ctx.note("type descriptors", std::to_string(checked.types));
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} type descriptors and {} vtables are their class's, {} have no ID here", checked.types, checked.vtables, checked.withoutId));
        }

        /**
         * The gamepad place of BSInputDeviceManager holds a BSPCGamepadDeviceHandler by RTTI. Its device member is
         * empty while no pad is connected; else it is a BSPCGamepadDevice by RTTI whose own +0xB0 points back at the
         * handler (FindConnectedGamepadID writes both on every runtime).
         */
        Step checkGamepadDevice(Context& ctx)
        {
            const auto* manager = RE::BSInputDeviceManager::GetSingleton();
            const auto* gamepad = manager ? manager->GetGamepad() : nullptr;
            const auto rtti = re::rttiName(gamepad);
            ctx.note("gamepad", rtti ? rtti->name : "none");
            if (!rtti) {
                return Step::skip("no gamepad device in BSInputDeviceManager");
            }
            if (rtti->decorated != ".?AVBSPCGamepadDeviceHandler@@") {
                return Step::skip(std::format("the gamepad place holds a {}", rtti->name));
            }
            const auto* handler = static_cast<const RE::BSPCGamepadDeviceHandler*>(gamepad);
            const auto* device = handler->device;
            if (!device) {
                ctx.note("device", "none (no pad connected)");
                return Step::pass("a BSPCGamepadDeviceHandler with no device: no pad is connected");
            }
            const auto deviceRtti = re::rttiName(device);
            ctx.note("device", deviceRtti ? deviceRtti->name : "no object");
            if (!deviceRtti || deviceRtti->decorated != ".?AVBSPCGamepadDevice@@") {
                return Step::fail(std::format("the handler's device is a {}", deviceRtti ? deviceRtti->name : "no object"));
            }
            const auto back = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(device) + 0xB0);
            if (!back || *back != reinterpret_cast<std::uintptr_t>(handler)) {
                return Step::fail("the device's +0xB0 doesn't point back at the handler");
            }
            return Step::pass("the handler's device is a BSPCGamepadDevice that points back at it");
        }
    }

    // every RTTI and VTABLE entry of the classes the part declares, through the running game's RTTI
    REBENCH_PROBE("R18b", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description =
                "Every RE::RTTI and RE::VTABLE entry of the classes r18b's part classes declares: each ID is its class's type descriptor or vtable by RTTI, its parts in order",
        },
        [](Context& ctx) -> Step {
            return checkIds(ctx);
        });

    // BSPCGamepadDeviceHandler's device member, through the device's RTTI and its pointer back at the handler
    REBENCH_PROBE("R18b", "classes-gamepad-device", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSInputDeviceManager's gamepad is a BSPCGamepadDeviceHandler by RTTI; its device member is empty or a BSPCGamepadDevice that points back at it",
        },
        [](Context& ctx) -> Step {
            return checkGamepadDevice(ctx);
        });
}
