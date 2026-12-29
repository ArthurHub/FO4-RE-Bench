// What the script machine says about a stack, with a stack and a log of the bench's own.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <vector>

#include "RE/Bethesda/BSScript/ErrorLogger.h"
#include "RE/Bethesda/BSScript/Stack.h"

#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        /**
         * A log that keeps the lines it is given. It has no file and nobody listens to it.
         */
        class OwnLog : public Fake<sizeof(RE::BSScript::ErrorLogger), 4>
        {
        public:
            OwnLog()
            {
                answer(1, &keep);
                s_lines = &lines;
            }

            ~OwnLog()
            {
                s_lines = nullptr;
            }

            std::vector<std::string> lines;

        private:
            static inline std::vector<std::string>* s_lines = nullptr;

            static void keep(void*, const RE::BSScript::ICachedErrorMessage* a_message, std::int32_t)
            {
                RE::BSFixedString text;
                a_message->GetErrorMsg(text);
                s_lines->emplace_back(text.c_str());
            }
        };

        /**
         * What a stack without a real frame is made of.
         */
        struct Numbers
        {
            std::uint32_t id;
            std::uint32_t frames;
            std::uint32_t pages;
            RE::BSScript::Stack::State state;
            RE::BSScript::Stack::FreezeState freeze;
            RE::BSScript::Stack::StackType type;
            std::int32_t returned;
            bool callback;
            bool object;
        };

        std::vector<std::string> linesOf(const Numbers& a_numbers)
        {
            constexpr std::size_t PAGES_SIZE = 0x50;
            static std::uintptr_t s_something = 0;
            Blank<RE::BSScript::Stack> stack;
            stack->stackID = a_numbers.id;
            stack->frames = a_numbers.frames;
            at<std::uint32_t>(&*stack, PAGES_SIZE) = a_numbers.pages;
            stack->state = a_numbers.state;
            stack->freezeState = a_numbers.freeze;
            stack->stackType = a_numbers.type;
            at<std::uint64_t>(&stack->returnValue, 0) = static_cast<std::uint64_t>(RE::BSScript::TypeInfo::RawType::kInt);
            at<std::int32_t>(&stack->returnValue, 8) = a_numbers.returned;
            at<void*>(&stack->callback, 0) = a_numbers.callback ? &s_something : nullptr;
            at<void*>(&stack->objToUnbind, 0) = a_numbers.object ? &s_something : nullptr;
            OwnLog log;
            stack->DumpBaseDebugInfo(*log.as<RE::BSScript::ErrorLogger>());
            return log.lines;
        }

        /**
         * Eight lines: the number, how many frames and pages, the state, the type, what a call gave back, whether somebody waits for the end
         * and whether an object goes with it, and the heading of the frames, which aren't written.
         */
        Step judgeStack(Context& a_ctx)
        {
            constexpr auto BINDING = "BSScript::Stack::DumpBaseDebugInfo";
            constexpr std::size_t LINES = 8;
            using Stack = RE::BSScript::Stack;
            Checks tally;
            const Numbers first{ 86421, 57, 38, Stack::State::kFinished, Stack::FreezeState::kFrozen, Stack::StackType::kNormal, -97531, true, false };
            const Numbers second{ 13579, 26, 49, Stack::State::kRunning, Stack::FreezeState::kUnfrozen, Stack::StackType::kInitEvent, 24680, false, true };
            const auto one = linesOf(first);
            const auto other = linesOf(second);
            const auto joined = [](const std::vector<std::string>& a_lines) {
                std::string all;
                for (const auto& line : a_lines) {
                    all += line + "|";
                }
                return all;
            };
            tally.check(BINDING, one.size() == LINES && other.size() == LINES, [&] {
                return std::format("it writes {} and {} lines: {}", one.size(), other.size(), joined(one));
            });
            if (one.size() == LINES && other.size() == LINES) {
                const auto says = [&](const std::size_t a_line, const std::vector<const char*>& a_first, const std::vector<const char*>& a_second) {
                    const auto hasAll = [](const std::string& a_text, const std::vector<const char*>& a_parts) {
                        std::size_t from = 0;
                        for (const auto* part : a_parts) {
                            from = a_text.find(part, from);
                            if (from == std::string::npos) {
                                return false;
                            }
                            ++from;
                        }
                        return true;
                    };
                    tally.check(BINDING, hasAll(one[a_line], a_first) && hasAll(other[a_line], a_second), [&] {
                        return std::format("line {} is '{}' and '{}'", a_line, one[a_line], other[a_line]);
                    });
                };
                says(0, { "86421" }, { "13579" });
                says(1, { "57", "38" }, { "26", "49" });
                says(2, { "Finished", "Frozen" }, { "Running", "Unfrozen" });
                says(4, { "-97531" }, { "24680" });
                // the two that say yes or no say the opposite of each other, and the other way round for the second stack
                const auto end = [](const std::string& a_text) {
                    return a_text.substr(a_text.rfind(' ') + 1);
                };
                tally.check(BINDING, end(one[5]) == end(other[6]) && end(one[6]) == end(other[5]) && end(one[5]) != end(one[6]) && one[3] != other[3] && one[7] == other[7], [&] {
                    return std::format("the lines are {} and {}", joined(one), joined(other));
                });
            }
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-stack", Safety::Mutating,
            { .kind = Kind::Call, .description = "what the script machine writes about a stack of the bench's own, in a log of its own" }, judgeStack);
    }
}
