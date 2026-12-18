// Plain std: see RttiName.h.

#include "core/re/RttiName.h"

#include <vector>

namespace re_bench::re
{
    /**
     * The C++ name of an MSVC RTTI type descriptor's decorated name: ".?AVPlayerCharacter@@" is "PlayerCharacter",
     * ".?AUBar@Foo@RE@@" is "RE::Foo::Bar" (MSVC lists the scopes innermost first). A template ("?$") or any other
     * shape is returned as it is, as the decorated name is still the evidence.
     */
    std::string demangleTypeName(const std::string_view decorated)
    {
        if (decorated.size() < 6 || !(decorated.starts_with(".?AV") || decorated.starts_with(".?AU")) || !decorated.ends_with("@@")) {
            return std::string(decorated);
        }
        const auto body = decorated.substr(4, decorated.size() - 6);
        if (body.empty() || body.find('?') != std::string_view::npos) {
            return std::string(decorated);
        }

        std::vector<std::string_view> scopes;
        std::size_t start = 0;
        while (start <= body.size()) {
            const auto end = body.find('@', start);
            scopes.push_back(body.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
            if (end == std::string_view::npos) {
                break;
            }
            start = end + 1;
        }

        std::string name;
        for (auto it = scopes.rbegin(); it != scopes.rend(); ++it) {
            if (it->empty()) {
                return std::string(decorated);
            }
            if (!name.empty()) {
                name += "::";
            }
            name += *it;
        }
        return name;
    }
}
