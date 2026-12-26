#include "core/probe/UserText.h"

#include <algorithm>
#include <cctype>

namespace
{
    /**
     * Whether two characters of a path or a name are the same to Windows: in any case, and either slash.
     */
    bool same(const char left, const char right)
    {
        const auto plain = [](const char value) {
            return value == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
        };
        return plain(left) == plain(right);
    }

    /**
     * Whether a character may be part of a word: a letter, a digit, an underscore, or a byte of a letter beyond ASCII.
     */
    bool inWord(const char value)
    {
        const auto byte = static_cast<unsigned char>(value);
        return std::isalnum(byte) || value == '_' || byte >= 0x80;
    }

    /**
     * The text with each `what` that stands by itself replaced: no word goes on behind it, nor in front of it.
     */
    std::string replaceWhole(const std::string_view text, const std::string_view what, const std::string_view with)
    {
        if (what.empty()) {
            return std::string(text);
        }
        std::string result;
        auto from = text.begin();
        while (true) {
            const auto found = std::search(from, text.end(), what.begin(), what.end(), same);
            result.append(from, found);
            if (found == text.end()) {
                return result;
            }
            const auto after = found + static_cast<std::ptrdiff_t>(what.size());
            const bool whole = (found == text.begin() || !inWord(*(found - 1))) && (after == text.end() || !inWord(*after));
            if (whole) {
                result.append(with);
                from = after;
            } else {
                result.push_back(*found);
                from = found + 1;
            }
        }
    }
}

namespace re_bench::probe
{
    /**
     * The text with the user's profile folder as %USERPROFILE% and the bare user name as <user>, in any case and with
     * either slash. The name counts only as a whole word: a short one is a part of others. An empty argument replaces
     * nothing.
     */
    std::string withoutUser(const std::string_view text, std::string_view profile, const std::string_view user)
    {
        while (!profile.empty() && same(profile.back(), '\\')) {
            profile.remove_suffix(1);
        }
        return replaceWhole(replaceWhole(text, profile, "%USERPROFILE%"), user, "<user>");
    }
}
