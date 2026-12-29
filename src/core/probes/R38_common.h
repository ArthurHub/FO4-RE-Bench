#pragma once

// What the probes of R38 share: a tally that asks for both answers of a question, and the records of the game's main plugin, read from the file.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSTEvent.h"

#include "core/probe/Probe.h"

namespace re_bench::probe::r38
{
    /**
     * Counts the checks of each binding. A binding counts as judged only when enough of them held and, for a question, when both of its
     * answers were seen: an address that always answers the same can't pass. A binding the scene had nothing for is noted "0 ok", which
     * RoundClose doesn't credit.
     */
    class Tally
    {
    public:
        /**
         * One check of a_binding against something it didn't make. a_seen is asked for only when it doesn't hold.
         */
        void check(const std::string_view a_binding, const bool a_holds, const std::function<std::string()>& a_seen = {})
        {
            auto& entry = _entries[std::string(a_binding)];
            ++entry.checks;
            if (!a_holds && entry.wrong++ == 0) {
                entry.first = a_seen ? a_seen() : "doesn't hold";
            }
        }

        /**
         * One answer of a yes-or-no question and what it has to be.
         */
        void answer(const std::string_view a_binding, const bool a_answer, const bool a_wanted, const std::function<std::string()>& a_seen = {})
        {
            auto& entry = _entries[std::string(a_binding)];
            entry.isQuestion = true;
            ++(a_wanted ? entry.yes : entry.no);
            check(a_binding, a_answer == a_wanted, [&] {
                return std::format("answers {}, not {}{}{}", a_answer, a_wanted, a_seen ? ": " : "", a_seen ? a_seen() : "");
            });
        }

        /**
         * One answer that may be null, and what it has to be. Null alone proves nothing, so it counts as the "no" of a question.
         */
        template <class T, class U>
        void pointer(const std::string_view a_binding, const T* a_answer, const U* a_wanted, const std::function<std::string()>& a_seen = {})
        {
            const auto* answer = static_cast<const void*>(a_answer);
            const auto* wanted = static_cast<const void*>(a_wanted);
            auto& entry = _entries[std::string(a_binding)];
            entry.isQuestion = true;
            ++(wanted ? entry.yes : entry.no);
            check(a_binding, answer == wanted, [&] {
                return std::format("gives {:p}, not {:p}{}{}", answer, wanted, a_seen ? ": " : "", a_seen ? a_seen() : "");
            });
        }

        [[nodiscard]] bool isWrong() const
        {
            return std::ranges::any_of(_entries, [](const auto& entry) {
                return entry.second.wrong > 0;
            });
        }

        /**
         * Notes every binding. Fails with those that were wrong; else passes when at least one was judged, and names the ones that weren't.
         */
        Step result(Context& a_ctx) const
        {
            std::string wrong;
            std::string unjudged;
            std::uint32_t judged = 0;
            for (const auto& [binding, entry] : _entries) {
                if (entry.wrong > 0) {
                    a_ctx.note(binding, std::format("WRONG {} of {}, first: {}", entry.wrong, entry.checks, entry.first));
                    wrong += (wrong.empty() ? "" : "; ") + binding + ": " + entry.first;
                } else if (entry.isQuestion && (entry.yes == 0 || entry.no == 0)) {
                    a_ctx.note(binding, std::format("0 ok, not judged: only one answer in {} cases ({} yes, {} no)", entry.checks, entry.yes, entry.no));
                    unjudged += (unjudged.empty() ? "" : ", ") + binding;
                } else {
                    a_ctx.note(binding, entry.isQuestion ? std::format("{} ok ({} yes, {} no)", entry.checks, entry.yes, entry.no) : std::format("{} ok", entry.checks));
                    ++judged;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (judged == 0) {
                return Step::skip("nothing here to judge them by");
            }
            return Step::pass(std::format("{} bindings judged{}{}", judged, unjudged.empty() ? "" : "; not judged: ", unjudged));
        }

    private:
        struct Entry
        {
            std::uint32_t checks = 0;
            std::uint32_t wrong = 0;
            std::uint32_t yes = 0;
            std::uint32_t no = 0;
            bool isQuestion = false;
            std::string first;
        };

        std::map<std::string, Entry> _entries;
    };

    /**
     * Where a probe with several phases is, and since which frame: ctx.step() moves on with every Step::next(), so it can't count them.
     */
    struct Phase
    {
        std::uint32_t at = 0;
        std::uint32_t since = 0;

        Step to(const Context& a_ctx, const std::uint32_t a_phase)
        {
            at = a_phase;
            since = a_ctx.frame();
            return Step::next();
        }

        [[nodiscard]] std::uint32_t waited(const Context& a_ctx) const
        {
            return a_ctx.frame() - since;
        }
    };

    /**
     * Zeroed memory in place of an object of T, for a function that reads or writes members only. The object is never built or destroyed.
     */
    template <class T>
    class Blank
    {
    public:
        T& operator*()
        {
            return *reinterpret_cast<T*>(_bytes.data());
        }

        T* operator->()
        {
            return &**this;
        }

    private:
        alignas(16) std::array<std::byte, sizeof(T)> _bytes{};
    };

    /**
     * A sink that keeps what a_keep takes of each event its source sends while it is registered (any thread). It takes the fields and not
     * the event, whose pointers are only good until the send is over.
     */
    template <class Event, class Kept>
    class Sink final : public RE::BSTEventSink<Event>
    {
    public:
        Sink(RE::BSTEventSource<Event>* a_source, std::function<Kept(const Event&)> a_keep)
            : _source(a_source),
              _keep(std::move(a_keep))
        {
            if (_source) {
                _source->RegisterSink(this);
            }
        }

        Sink(const Sink&) = delete;
        Sink& operator=(const Sink&) = delete;

        ~Sink() override
        {
            if (_source) {
                _source->UnregisterSink(this);
            }
        }

        RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
        {
            const std::scoped_lock lock(_lock);
            _events.push_back(_keep(a_event));
            return RE::BSEventNotifyControl::kContinue;
        }

        [[nodiscard]] std::vector<Kept> events() const
        {
            const std::scoped_lock lock(_lock);
            return _events;
        }

    private:
        RE::BSTEventSource<Event>* _source;
        std::function<Kept(const Event&)> _keep;
        mutable std::mutex _lock;
        std::vector<Kept> _events;
    };

    /**
     * Puts a value into a member for as long as it lives, then the one it had.
     */
    template <class T>
    class Swapped
    {
    public:
        Swapped(T& a_member, const T& a_value)
            : _member(a_member),
              _before(a_member)
        {
            _member = a_value;
        }

        Swapped(const Swapped&) = delete;
        Swapped& operator=(const Swapped&) = delete;

        ~Swapped()
        {
            _member = _before;
        }

    private:
        T& _member;
        T _before;
    };

    /**
     * Gives one object a copy of its own vtable for as long as it lives, so that a few of its slots can be the probe's functions. It copies
     * the first SLOTS of them and the RTTI before them; the engine calls the object as before.
     */
    template <std::size_t SLOTS>
    class OwnVtable
    {
    public:
        explicit OwnVtable(void* a_object)
            : _object(static_cast<const std::uintptr_t**>(a_object)),
              _before(*_object)
        {
            std::memcpy(_table.data(), _before - 1, sizeof(_table));
            *_object = _table.data() + 1;
        }

        OwnVtable(const OwnVtable&) = delete;
        OwnVtable& operator=(const OwnVtable&) = delete;

        ~OwnVtable()
        {
            *_object = _before;
        }

        template <class Function>
        void set(const std::size_t a_slot, Function* a_function)
        {
            _table.at(a_slot + 1) = reinterpret_cast<std::uintptr_t>(a_function);
        }

    private:
        std::array<std::uintptr_t, SLOTS + 1> _table{};
        const std::uintptr_t** _object;
        const std::uintptr_t* _before;
    };

    /**
     * An extra made as the engine's constructors make one: zeroed on the game's heap, with its class's vtable and its type. The list it
     * is added to owns it.
     */
    template <class T>
    T* makeExtra()
    {
        constexpr std::size_t TYPE_AT = 0x12;
        auto* memory = static_cast<std::byte*>(RE::malloc(sizeof(T)));
        std::memset(memory, 0, sizeof(T));
        auto* extra = reinterpret_cast<T*>(memory);
        RE::stl::emplace_vtable(extra);
        memory[TYPE_AT] = static_cast<std::byte>(T::TYPE);
        return extra;
    }

    /**
     * Deletes a list of the probe's own with the extras still in it.
     */
    inline void destroyList(RE::ExtraDataList* a_list)
    {
        {
            const RE::BSAutoWriteLock lock{ a_list->extraRWLock };
            a_list->extraData.RemoveAllDefault(true);
        }
        delete a_list;
    }

    // ------------------------------------------------------------------------------------------------ the main plugin's records

    using Bytes = std::vector<std::uint8_t>;

    /**
     * One record of a plugin file: its form ID and its fields by their four letters, in the file's order.
     */
    struct Record
    {
        std::uint32_t id = 0;
        std::vector<std::pair<std::string, Bytes>> fields;

        [[nodiscard]] const Bytes* field(const std::string_view a_type) const
        {
            const auto found = std::ranges::find(fields, a_type, &std::pair<std::string, Bytes>::first);
            return found == fields.end() ? nullptr : &found->second;
        }

        /**
         * The a_index-th 32-bit number of a field, 0 when the record doesn't have it.
         */
        [[nodiscard]] std::uint32_t number(const std::string_view a_type, const std::size_t a_index = 0) const
        {
            const auto* bytes = field(a_type);
            std::uint32_t value = 0;
            if (bytes && bytes->size() >= (a_index + 1) * sizeof(value)) {
                std::memcpy(&value, bytes->data() + a_index * sizeof(value), sizeof(value));
            }
            return value;
        }
    };

    namespace detail
    {
        template <class T>
        T read(const Bytes& a_bytes, const std::size_t a_at)
        {
            T value{};
            if (a_at + sizeof(T) <= a_bytes.size()) {
                std::memcpy(&value, a_bytes.data() + a_at, sizeof(T));
            }
            return value;
        }

        inline Record readRecord(const Bytes& a_group, std::size_t a_at, const std::size_t a_end, const std::uint32_t a_id)
        {
            constexpr std::size_t HEAD = 6;
            Record record{ .id = a_id, .fields = {} };
            std::uint32_t large = 0;
            while (a_at + HEAD <= a_end) {
                std::string type(reinterpret_cast<const char*>(a_group.data() + a_at), 4);
                std::size_t size = read<std::uint16_t>(a_group, a_at + 4);
                a_at += HEAD;
                if (type == "XXXX") {
                    // the size of the next field, which its own 16 bits can't hold
                    large = read<std::uint32_t>(a_group, a_at);
                    a_at += size;
                    continue;
                }
                size = large != 0 ? large : size;
                large = 0;
                if (a_at + size > a_end) {
                    break;
                }
                record.fields.emplace_back(std::move(type), Bytes(a_group.begin() + static_cast<std::ptrdiff_t>(a_at), a_group.begin() + static_cast<std::ptrdiff_t>(a_at + size)));
                a_at += size;
            }
            return record;
        }
    }

    // the game's main plugin is first in the load order, so the form IDs in it are the ones in the game
    inline constexpr std::string_view MAIN_PLUGIN = "Fallout4.esm";

    /**
     * The records of one type in the game's main plugin ("COBJ"), by form ID, read from the file and not through the engine. Compressed
     * ones are left out. For types whose group holds nothing but records.
     */
    inline std::unordered_map<std::uint32_t, Record> readMainPlugin(const std::string_view a_type)
    {
        constexpr std::size_t HEAD = 24;
        constexpr std::uint32_t COMPRESSED = 0x40000;
        std::unordered_map<std::uint32_t, Record> records;
        std::ifstream file("Data/" + std::string(MAIN_PLUGIN), std::ios::binary);
        Bytes head(HEAD);
        const auto next = [&] {
            return static_cast<bool>(file.read(reinterpret_cast<char*>(head.data()), HEAD));
        };
        const auto letters = [](const Bytes& a_bytes, const std::size_t a_at) {
            return std::string_view(reinterpret_cast<const char*>(a_bytes.data() + a_at), 4);
        };
        if (!next() || letters(head, 0) != "TES4") {
            return records;
        }
        file.seekg(detail::read<std::uint32_t>(head, 4), std::ios::cur);
        while (next() && letters(head, 0) == "GRUP") {
            const std::size_t size = detail::read<std::uint32_t>(head, 4) - HEAD;
            if (letters(head, 8) != a_type) {
                file.seekg(static_cast<std::streamoff>(size), std::ios::cur);
                continue;
            }
            Bytes group(size);
            file.read(reinterpret_cast<char*>(group.data()), static_cast<std::streamsize>(size));
            for (std::size_t at = 0; at + HEAD <= group.size();) {
                const std::size_t length = detail::read<std::uint32_t>(group, at + 4);
                if (letters(group, at) == "GRUP") {
                    at += length;
                    continue;
                }
                const auto flags = detail::read<std::uint32_t>(group, at + 8);
                const auto id = detail::read<std::uint32_t>(group, at + 12);
                const auto end = (std::min)(at + HEAD + length, group.size());
                if (letters(group, at) == a_type && (flags & COMPRESSED) == 0) {
                    records.emplace(id, detail::readRecord(group, at + HEAD, end, id));
                }
                at = end;
            }
            break;
        }
        return records;
    }

    /**
     * Whether the main plugin alone has the form's record, so that no other plugin has changed it.
     */
    inline bool isMainPluginOnly(const RE::TESForm& a_form)
    {
        const auto* files = a_form.sourceFiles.array;
        return files && files->size() == 1 && (*files)[0] && (*files)[0]->GetFilename() == MAIN_PLUGIN;
    }

    /**
     * Calls a_visit(form, record) for each form of class T whose record only the main plugin has.
     */
    template <class T, class Visit>
    std::size_t forEachRecord(const std::string_view a_type, Visit&& a_visit)
    {
        std::size_t count = 0;
        for (const auto& [id, record] : readMainPlugin(a_type)) {
            auto* form = RE::TESForm::GetFormByID<T>(id);
            if (form && isMainPluginOnly(*form)) {
                a_visit(*form, record);
                ++count;
            }
        }
        return count;
    }
}
