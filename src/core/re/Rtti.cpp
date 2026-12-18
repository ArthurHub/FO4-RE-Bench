#include "core/re/Rtti.h"

#include <array>

#include "REL/Guarded.h"
#include "core/re/RttiName.h"

namespace
{
    // the x64 complete object locator's own RVA, after the 0x14 bytes CommonLibF4's struct has, from which the image's
    // base follows without knowing which module the vtable is in
    constexpr std::uintptr_t COL_SELF_RVA_OFFSET = 0x14;
    // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
    constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;
    constexpr std::size_t MAX_NAME = 512;
}

namespace re_bench::re
{
    /**
     * Reads the class of a polymorphic object from its vtable's complete object locator, the slot before the vtable:
     * no virtual call, and every read guarded, so a wrong pointer gives nullopt, not a crash. It is independent of any
     * binding: what names the class is the compiler's RTTI in the image.
     */
    std::optional<RttiName> rttiName(const void* object)
    {
        if (!object) {
            return std::nullopt;
        }
        const auto vtable = REL::guarded_read<std::uintptr_t>(object);
        if (!vtable || *vtable < sizeof(std::uintptr_t)) {
            return std::nullopt;
        }
        const auto colAddress = REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t));
        if (!colAddress) {
            return std::nullopt;
        }
        const auto col = REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*colAddress);
        const auto selfRva = REL::guarded_read<std::uint32_t>(*colAddress + COL_SELF_RVA_OFFSET);
        if (!col || !selfRva || col->signature != RE::RTTI::CompleteObjectLocator::Signature::x64 || *selfRva > *colAddress) {
            return std::nullopt;
        }
        const auto imageBase = *colAddress - *selfRva;
        const auto typeDescriptor = imageBase + col->typeDescriptor.offset();

        std::array<char, MAX_NAME> buffer{};
        for (std::size_t i = 0; i + 1 < buffer.size(); ++i) {
            const auto c = REL::guarded_read<char>(typeDescriptor + TYPE_DESCRIPTOR_NAME_OFFSET + i);
            if (!c) {
                return std::nullopt;
            }
            if (*c == '\0') {
                break;
            }
            buffer[i] = *c;
        }
        RttiName result{ .decorated = buffer.data() };
        if (result.decorated.empty()) {
            return std::nullopt;
        }
        result.name = demangleTypeName(result.decorated);
        return result;
    }
}
