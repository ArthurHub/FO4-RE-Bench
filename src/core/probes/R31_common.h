#pragma once

// What the R31 probes share: whether an object is of a class, its bases included, by the RTTI of the game's image.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/re/RttiName.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r31_common
{
    namespace detail
    {
        /**
         * The class a type descriptor names; empty when it can't be read.
         */
        inline std::string typeName(const std::uintptr_t a_descriptor)
        {
            constexpr std::uintptr_t NAME = 0x10;
            std::string text;
            for (std::size_t i = 0; i < 511; ++i) {
                const auto letter = REL::guarded_read<char>(a_descriptor + NAME + i);
                if (!letter) {
                    return {};
                }
                if (*letter == '\0') {
                    break;
                }
                text += *letter;
            }
            return text.empty() ? text : re::demangleTypeName(text);
        }

        /**
         * Whether two names are one class, one of them perhaps without the namespaces the other has.
         */
        inline bool isSameClass(const std::string_view a_name, const std::string_view a_class)
        {
            const auto endsWith = [](const std::string_view a_long, const std::string_view a_short) {
                return a_long.size() > a_short.size() + 2 && a_long.ends_with(a_short) && a_long.substr(0, a_long.size() - a_short.size()).ends_with("::");
            };
            return !a_name.empty() && (a_name == a_class || endsWith(a_name, a_class) || endsWith(a_class, a_name));
        }
    }

    /**
     * Whether a_class is among the classes the object at a_object is made of, the complete class and each of its bases. The
     * pointer may be to any base with a vtable. A mod's own class counts by the engine's name of its base, whatever
     * namespace the mod's headers have it in. Every read is guarded, so a wrong pointer answers false.
     */
    inline bool isA(const void* a_object, const std::string_view a_class)
    {
        const auto vtable = a_object ? REL::guarded_read<std::uintptr_t>(a_object) : std::nullopt;
        const auto locatorAt = vtable && *vtable > sizeof(std::uintptr_t) ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
        const auto locator = locatorAt ? REL::guarded_read<std::array<std::uint32_t, 6>>(*locatorAt) : std::nullopt;
        // signature 1 is x64's; the last field is the locator's own RVA, from which the image's base follows
        if (!locator || (*locator)[0] != 1 || (*locator)[5] > *locatorAt) {
            return false;
        }
        const auto base = *locatorAt - (*locator)[5];
        const auto hierarchy = REL::guarded_read<std::array<std::uint32_t, 4>>(base + (*locator)[4]);
        if (!hierarchy) {
            return false;
        }
        for (std::uint32_t i = 0; i < (*hierarchy)[2] && i < 128; ++i) {
            const auto descriptor = REL::guarded_read<std::uint32_t>(base + (*hierarchy)[3] + i * sizeof(std::uint32_t));
            const auto type = descriptor ? REL::guarded_read<std::uint32_t>(base + *descriptor) : std::nullopt;
            if (type && detail::isSameClass(detail::typeName(base + *type), a_class)) {
                return true;
            }
        }
        return false;
    }
}
