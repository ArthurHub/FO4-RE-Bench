// Round 17c (int23): the user-approved r15a items the held draft left undrafted. held-node-update runs
// NiAVObject::Update (now the engine's function) on two nodes of its own; held-extra-dtor runs ExtraDataList's engine
// destructor (CL binds it privately, so the probe calls the same IDs) on a list of its own.

#include <array>
#include <cstddef>
#include <cstring>
#include <format>
#include <new>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"

namespace re_bench::probe::r17c_held
{
    namespace
    {
        /**
         * Update on a parent with one child: the child's world translation follows the parent's (the downward pass), and
         * the engine clears the update data's word at +0x12 and dword at +0x14, which CL's former C++ body left alone.
         */
        Step nodeUpdateStep(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> parent{ RE::NiNode::Create(1) };
            RE::NiPointer<RE::NiNode> child{ RE::NiNode::Create(0) };
            if (!parent || !child) {
                return Step::fail("NiNode::Create made no node");
            }
            parent->AttachChild(child.get(), true);
            parent->local.translate = { 10.0F, 0.0F, 0.0F };
            child->local.translate = { 0.0F, 5.0F, 0.0F };
            RE::NiUpdateData data{};
            data.flags = 0x12340000; // the upper word is what the engine clears; bit 9 (no upward pass) stays clear
            data.renderObjects = 7;
            parent->Update(data);
            const auto world = child->world.translate;
            parent->DetachChild(child.get());
            ctx.note("child world", std::format("{} {} {}", world.x, world.y, world.z));
            ctx.note("data after", std::format("flags {:#x}, +0x14 {}", data.flags, data.renderObjects));
            if (!f4cf::common::fEqual(world.x, 10.0F) || !f4cf::common::fEqual(world.y, 5.0F) || !f4cf::common::fEqual(world.z, 0.0F)) {
                return Step::fail("the child's world translation doesn't follow its parent after Update");
            }
            if ((data.flags >> 16) != 0 || data.renderObjects != 0) {
                return Step::fail("Update left the update data's +0x12 / +0x14 as they were (not the engine's function)");
            }
            return Step::pass("the child follows its parent; the engine cleared the update data's +0x12 and +0x14");
        }

        /**
         * The engine's ExtraDataList destructor on a list of the probe's own with an ExtraCount (SetCount, tested): it
         * frees the extras and the presence bits, leaving the base list empty (head null, tail at head, no bits).
         */
        Step extraDtorStep(Context& ctx)
        {
            alignas(RE::ExtraDataList) std::array<std::byte, sizeof(RE::ExtraDataList)> buffer{};
            auto* list = new (buffer.data()) RE::ExtraDataList();
            list->SetCount(5);
            const auto field = [&](std::size_t a_offset) {
                std::uintptr_t value = 0;
                std::memcpy(&value, buffer.data() + a_offset, sizeof(value));
                return value;
            };
            // BaseExtraList at +0x08: head +0x08, tail +0x10, presence bits +0x18
            const auto head = field(0x08);
            const auto bits = field(0x18);
            ctx.note("before", std::format("count {}, head {:#x}, bits {:#x}", list->GetCount(), head, bits));
            if (!head || !bits || list->GetCount() != 5) {
                return Step::fail("SetCount(5) left no extra in the probe's list");
            }
            using dtor_t = void (*)(RE::ExtraDataList*);
            static const REL::Relocation<dtor_t> dtor{ REL::RelocationID(1503170, 2190089) }; // CL's private ExtraDataList::dtor
            dtor(list);
            const auto headAfter = field(0x08);
            const auto tailAfter = field(0x10);
            const auto bitsAfter = field(0x18);
            ctx.note("after",
                std::format("head {:#x}, tail {:#x} (head at {:#x}), bits {:#x}", headAfter, tailAfter, reinterpret_cast<std::uintptr_t>(buffer.data() + 0x08), bitsAfter));
            if (headAfter || bitsAfter || tailAfter != reinterpret_cast<std::uintptr_t>(buffer.data() + 0x08)) {
                return Step::fail("the destructor didn't empty the base list");
            }
            return Step::pass("the engine's destructor freed the extra and the presence bits and emptied the list");
        }
    }

    REBENCH_PROBE("R17c", "held-node-update", Safety::Safe,
        { .kind = Kind::Call, .frameBudget = 5, .description = "NiAVObject::Update (the engine's): a child follows its parent, the update data's +0x12/+0x14 cleared" },
        nodeUpdateStep);

    REBENCH_PROBE("R17c", "held-extra-dtor", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ExtraDataList's engine destructor on a list of the probe's own: its ExtraCount and presence bits freed, the list empty" },
        extraDtorStep);
}
