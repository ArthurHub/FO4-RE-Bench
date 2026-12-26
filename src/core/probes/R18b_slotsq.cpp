// Round 18b (r18b), part slotsq: the renamed slots the PDB or the overloads check alone don't settle.
// slotsq-renamed checks, for every renamed slot, that the vtable of the class the evidence comes from (found through the
// running game's RTTI) holds the named function at that slot, and that CL's member is compiled into that slot (read off
// the vcall thunk a pointer to the member points at), so an overload set in the wrong order fails on the game.
// Generated from the exes.

#include <array>
#include <cstring>
#include <format>
#include <string>
#include <unordered_map>

#include "core/probe/Probe.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r18b_slotsq
{
    namespace
    {
        /**
         * One renamed slot: the evidence class by its decorated RTTI name and the subobject whose vtable holds the slot,
         * the slot, the name, the named function by runtime (og, ng, ae IDs; VR by the OG ID when the VR library has it
         * there, else by its address) and the slot CL's member compiles to (-1 when the thunk isn't read).
         */
        struct Slot
        {
            const char* decorated;
            std::uint32_t offset;
            std::uint32_t slot;
            const char* name;
            std::uint64_t og;
            std::uint64_t ng;
            std::uint64_t vrId;
            std::uint64_t vrOffset;
            std::uint64_t ae;
            std::int32_t declared;
        };

        /**
         * The vtable slot a pointer to a virtual member function calls: MSVC points it at a vcall thunk (`mov rax, [rcx]`
         * then `jmp [rax + disp]`), reached through incremental linking's `jmp rel32` stubs in a Debug build.
         * -1 when the bytes aren't that shape.
         */
        template <class T>
        std::int32_t slotOf(T a_member)
        {
            std::uintptr_t code = 0;
            std::memcpy(&code, &a_member, sizeof(code));
            for (int hop = 0; hop < 4; ++hop) {
                const auto bytes = REL::guarded_read<std::array<std::uint8_t, 5>>(code);
                if (!bytes || (*bytes)[0] != 0xE9) {
                    break;
                }
                std::int32_t rel = 0;
                std::memcpy(&rel, bytes->data() + 1, sizeof(rel));
                code = code + 5 + rel;
            }
            const auto bytes = REL::guarded_read<std::array<std::uint8_t, 32>>(code);
            if (!bytes) {
                return -1;
            }
            const auto& b = *bytes;
            for (std::size_t i = 0; i + 5 < b.size(); ++i) {
                if (b[i] == 0x48 && b[i + 1] == 0x8B && b[i + 2] == 0x01 && b[i + 3] == 0xFF) {
                    if (b[i + 4] == 0x20) {
                        return 0;
                    }
                    if (b[i + 4] == 0x60) {
                        return b[i + 5] / 8;
                    }
                    if (b[i + 4] == 0xA0 && i + 9 < b.size()) {
                        std::int32_t disp = 0;
                        std::memcpy(&disp, &b[i + 5], sizeof(disp));
                        return disp / 8;
                    }
                }
            }
            return -1;
        }

        /**
         * The named function's address on this runtime, 0 when the runtime has no ID for it.
         */
        std::uintptr_t functionAddress(const Slot& a_slot)
        {
#ifdef ENABLE_FALLOUT_VR
            if (REL::Module::IsVR()) {
                if (a_slot.vrId) {
                    return REL::RelocationID(a_slot.og, a_slot.ng, a_slot.vrId, a_slot.ae).address();
                }
                return a_slot.vrOffset ? REL::Module::get().base() + a_slot.vrOffset : 0;
            }
#endif
            const auto id = REL::Module::IsAE() ? a_slot.ae : (REL::Module::IsNG() ? a_slot.ng : a_slot.og);
            return id ? REL::RelocationID(a_slot.og, a_slot.ng, a_slot.og, a_slot.ae).address() : 0;
        }

        /**
         * Every vtable of the module by its class's decorated name and subobject offset: each pointer in .rdata to a
         * complete object locator (signature 1, its self offset matching) is followed by a vtable.
         */
        std::unordered_map<std::string, std::uintptr_t> vtablesByRtti()
        {
            std::unordered_map<std::string, std::uintptr_t> found;
            const auto& module = REL::Module::get();
            const auto base = module.base();
            const auto rdata = module.segment(REL::Segment::rdata);
            const auto end = rdata.address() + rdata.size() - 4 * sizeof(std::uintptr_t);
            for (auto at = rdata.address(); at < end; at += sizeof(std::uintptr_t)) {
                const auto col = *reinterpret_cast<const std::uintptr_t*>(at);
                if (col < rdata.address() || col >= end) {
                    continue;
                }
                const auto* locator = reinterpret_cast<const std::uint32_t*>(col);
                if (locator[0] != 1 || locator[5] != col - base) {
                    continue;
                }
                const auto descriptor = base + locator[3];
                const auto text = REL::guarded_read<std::array<char, 256>>(descriptor + 0x10);
                if (!text) {
                    continue;
                }
                const std::string name(text->data(), strnlen(text->data(), text->size()));
                found.try_emplace(std::format("{}+{:X}", name, locator[1]), at + sizeof(std::uintptr_t));
            }
            return found;
        }

        Step checkSlots(Context& ctx)
        {
            using namespace RE; // the members' parameter types, as CL spells them
            static const Slot slots[] = {
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x2,
                    "IAnimationStreamRead::ReadImpl",
                    1181539,
                    2236352,
                    0,
                    0x1014380,
                    2236352,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(SubgraphIdentifier&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x3,
                    "IAnimationStreamRead::ReadImpl",
                    131199,
                    2236351,
                    0,
                    0x1014320,
                    2236351,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(hkQsTransformf&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x4,
                    "IAnimationStreamRead::ReadImpl",
                    397146,
                    2236350,
                    0,
                    0x10142F0,
                    2236350,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(hkQuaternionf&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x5,
                    "IAnimationStreamRead::ReadImpl",
                    663467,
                    2236349,
                    0,
                    0x10142C0,
                    2236349,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(hkVector4f&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x6,
                    "IAnimationStreamRead::ReadImpl",
                    1022342,
                    2236348,
                    0,
                    0x1014220,
                    2236348,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(BSResource::ID&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x7,
                    "IAnimationStreamRead::ReadImpl",
                    1288461,
                    2236347,
                    0,
                    0x10141F0,
                    2236347,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(float&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x8,
                    "IAnimationStreamRead::ReadImpl",
                    1554689,
                    2236346,
                    1554689,
                    0x0,
                    2236346,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(bool&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0x9,
                    "IAnimationStreamRead::ReadImpl",
                    238307,
                    2236345,
                    0,
                    0x1014190,
                    2236345,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::uint8_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xA,
                    "IAnimationStreamRead::ReadImpl",
                    504242,
                    2236344,
                    0,
                    0x1014160,
                    2236344,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::int16_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xB,
                    "IAnimationStreamRead::ReadImpl",
                    770430,
                    2236343,
                    0,
                    0x1014130,
                    2236343,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::uint16_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xC,
                    "IAnimationStreamRead::ReadImpl",
                    1036136,
                    2236342,
                    0,
                    0x1014100,
                    2236342,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::int32_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xD,
                    "IAnimationStreamRead::ReadImpl",
                    1302129,
                    2236341,
                    1302129,
                    0x0,
                    2236341,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::uint32_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xE,
                    "IAnimationStreamRead::ReadImpl",
                    1568497,
                    2236340,
                    0,
                    0x10140A0,
                    2236340,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(std::uint64_t&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVAnimationStreamLoadGame@@",
                    0x0,
                    0xF,
                    "IAnimationStreamRead::ReadImpl",
                    691080,
                    2236339,
                    0,
                    0x1014080,
                    2236339,
                    slotOf(static_cast<bool (RE::IAnimationStreamRead::*)(BSFixedString&)>(&RE::IAnimationStreamRead::ReadImpl)) },
                { ".?AVPathingCoverLocation@@",
                    0x0,
                    0x1,
                    "PathingCoverLocation::Read",
                    104200,
                    2213091,
                    0,
                    0x77F4A0,
                    2213091,
                    slotOf(static_cast<void (RE::PathingCoverLocation::*)(BSPathingStreamRead&)>(&RE::PathingCoverLocation::Read)) },
                { ".?AVPathingCoverLocation@@",
                    0x0,
                    0x2,
                    "PathingCoverLocation::Write",
                    1234041,
                    2213092,
                    0,
                    0x77F5B0,
                    2213092,
                    slotOf(static_cast<void (RE::PathingCoverLocation::*)(BSPathingStreamWrite&) const>(&RE::PathingCoverLocation::Write)) },
                { ".?AVhknpConstraintCollisionFilter@@",
                    0x0,
                    0x5,
                    "hknpCollisionFilter::IsCollisionEnabled",
                    417371,
                    2261668,
                    0,
                    0x196E280,
                    2261668,
                    slotOf(static_cast<bool (RE::hknpCollisionFilter::*)(std::uint32_t, bool, hknpCollisionFilter::FilterInput&, hknpCollisionFilter::FilterInput&)>(
                        &RE::hknpCollisionFilter::IsCollisionEnabled)) },
                { ".?AVhknpConstraintCollisionFilter@@",
                    0x0,
                    0x7,
                    "hknpCollisionFilter::IsCollisionEnabled",
                    683943,
                    2261667,
                    0,
                    0x196E250,
                    2261667,
                    slotOf(static_cast<bool (RE::hknpCollisionFilter::*)(std::uint32_t, hknpQueryFilterData&, hknpBody&)>(&RE::hknpCollisionFilter::IsCollisionEnabled)) },
                { ".?AVhknpConstraintCollisionFilter@@",
                    0x0,
                    0x8,
                    "hknpCollisionFilter::IsCollisionEnabled",
                    1042766,
                    2261665,
                    0,
                    0x196E1B0,
                    2261665,
                    slotOf(static_cast<bool (RE::hknpCollisionFilter::*)(std::uint32_t, std::uint8_t)>(&RE::hknpCollisionFilter::IsCollisionEnabled)) },
                { ".?AVhknpPairCollisionFilter@@",
                    0x0,
                    0x6,
                    "hknpCollisionFilter::IsCollisionEnabled",
                    777083,
                    2261666,
                    0,
                    0x196E1E0,
                    2261666,
                    slotOf(static_cast<bool (RE::hknpCollisionFilter::*)(std::uint32_t, hknpBodyId, hknpBodyId)>(&RE::hknpCollisionFilter::IsCollisionEnabled)) },
            };
            const auto vtables = vtablesByRtti();
            int checked = 0, noId = 0, unread = 0;
            for (const auto& s : slots) {
                if (s.declared < 0) {
                    ++unread;
                } else if (static_cast<std::uint32_t>(s.declared) != s.slot) {
                    return Step::fail(std::format("{}: CL compiles it into slot {:#x}, the game's is {:#x}", s.name, s.declared, s.slot));
                }
                const auto wanted = functionAddress(s);
                if (!wanted) {
                    ++noId; // the runtime lacks the evidence class (VR has no nsWorkshopMenu::WorkshopMenuPromptRequest)
                    continue;
                }
                const auto vtable = vtables.find(std::format("{}+{:X}", s.decorated, s.offset));
                if (vtable == vtables.end()) {
                    return Step::fail(std::format("{}: no vtable of {} at {:#x} by RTTI", s.name, s.decorated, s.offset));
                }
                const auto inSlot = REL::guarded_read<std::uintptr_t>(vtable->second + s.slot * sizeof(std::uintptr_t));
                if (!inSlot || *inSlot != wanted) {
                    return Step::fail(std::format("{}: slot {:#x} of {}+{:#x} holds {:#x}, the named function is at {:#x}",
                        s.name,
                        s.slot,
                        s.decorated,
                        s.offset,
                        inSlot ? *inSlot - REL::Module::get().base() : 0,
                        wanted - REL::Module::get().base()));
                }
                ++checked;
            }
            ctx.note("slots", std::to_string(checked));
            ctx.note("without an ID", std::to_string(noId));
            ctx.note("thunk not read", std::to_string(unread));
            if (unread) {
                return Step::fail(std::format("{} of CL's members: their vcall thunk wasn't the expected shape, so their slot is unchecked", unread));
            }
            return Step::pass(std::format("{} renamed slots hold their named functions and CL compiles each into it ({} without an ID here)", checked, noId));
        }
    }

    REBENCH_PROBE("R18b", "slotsq-renamed", Safety::Safe,
        {
            .kind = Kind::Read,
            .description = "Each Unk_NN virtual r18b names: the class's vtable slot (by RTTI) holds the named function, and CL's member compiles into that slot",
        },
        checkSlots);
}
