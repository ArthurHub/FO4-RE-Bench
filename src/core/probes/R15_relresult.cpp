// R15 relresult: REL returns a member function's class result by moving it out of the place the engine wrote it to, then
// destroying that place. BGSLocalizedStrings::ScrapStringBuffer is the one such result that owns memory (a block of the
// thread's scrap heap): these probes check that the block the caller holds isn't freed by that destroy.

#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "core/probe/Probe.h"

namespace re_bench::probe::r15_relresult
{
    namespace
    {
        /**
         * A localized description to resolve: the string the form holds and the file whose string tables have it.
         */
        struct Described
        {
            const RE::BGSLocalizedStringDL* text = nullptr;
            RE::TESFile* file = nullptr;
        };

        /**
         * Up to a_count armors whose description is a string-table ID in a delocalized file (as R14/files-localized-
         * description picks them).
         */
        std::vector<Described> findDescribed(std::size_t a_count)
        {
            std::vector<Described> found;
            for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                auto* description = armor ? static_cast<RE::TESDescription*>(armor) : nullptr;
                auto* file = armor ? armor->GetDescriptionOwnerFile() : nullptr;
                if (!description || !file || description->descriptionText.id == 0 || !file->IsDelocalized()) {
                    continue;
                }
                found.push_back({ &description->descriptionText, file });
                if (found.size() >= a_count) {
                    break;
                }
            }
            return found;
        }

        /**
         * Whether the scrap block a_buffer holds covers a_ptr: from the block's start to the end of its string.
         */
        bool covers(const RE::BGSLocalizedStrings::ScrapStringBuffer& a_buffer, const void* a_ptr)
        {
            const auto begin = reinterpret_cast<std::uintptr_t>(a_buffer.buffer.GetPtr());
            const auto end = reinterpret_cast<std::uintptr_t>(a_buffer.GetString()) + std::string_view(a_buffer.GetString()).size() + 1;
            const auto at = reinterpret_cast<std::uintptr_t>(a_ptr);
            return begin <= at && at < end;
        }

        // ---- R15/relresult-scrap-string: two live ScrapStringBuffer results never share a block

        Step scrapStringStep(Context& ctx)
        {
            // two descriptions with different texts, so a block given out twice shows as the first text overwritten
            const auto described = findDescribed(64);
            if (described.size() < 2) {
                return Step::skip("needs two armors with localized descriptions");
            }
            const void* firstBlock = nullptr;
            bool compared = false;
            {
                auto first = described[0].text->ResolveID(*described[0].file);
                const std::string firstText = first.GetString();
                firstBlock = first.buffer.GetPtr();
                if (firstText.empty()) {
                    return Step::fail("ResolveID of a localized description gave no text");
                }
                ctx.note("first", std::format("{:p}: {}", firstBlock, std::string_view(firstText).substr(0, 40)));
                for (std::size_t i = 1; i < described.size(); ++i) {
                    auto other = described[i].text->ResolveID(*described[i].file);
                    if (other.GetString() == firstText) {
                        continue;
                    }
                    // the first result is alive: a block given out again overlaps it only if REL's destroy freed it
                    if (covers(first, other.buffer.GetPtr()) || covers(other, first.buffer.GetPtr())) {
                        return Step::fail(
                            std::format("a second ResolveID got a block at {:p} inside the live first result's {:p}: the first was freed under "
                                        "its caller",
                                other.buffer.GetPtr(),
                                firstBlock));
                    }
                    if (first.GetString() != firstText) {
                        return Step::fail("the live first result's text changed after a second ResolveID");
                    }
                    // GetText resolves through ResolveID: the same text in a block of its own while the first is alive
                    auto again = described[0].text->GetText(*described[0].file);
                    if (std::string_view(again.GetString()) != firstText) {
                        return Step::fail(std::format("GetText gave '{}', ResolveID '{}'", std::string_view(again.GetString()).substr(0, 40), firstText.substr(0, 40)));
                    }
                    if (covers(first, again.buffer.GetPtr())) {
                        return Step::fail("GetText's result shares the live ResolveID result's block");
                    }
                    ctx.note("second", std::format("{:p}, GetText's {:p}", other.buffer.GetPtr(), again.buffer.GetPtr()));
                    compared = true;
                    break;
                }
                if (first.GetString() != firstText) {
                    return Step::fail("the first result's text changed while it was alive");
                }
            }
            if (!compared) {
                return Step::skip("every localized description found has the same text");
            }
            // every result is gone: the scrap heap gives the first block out again when its one free came last (a
            // replaced scrap heap, Buffout 4's or Addictol's, needn't): a fact, not judged
            const auto after = described[0].text->ResolveID(*described[0].file);
            ctx.note("after release", after.buffer.GetPtr() == firstBlock ? "the first block is given out again" : std::format("another block, {:p}", after.buffer.GetPtr()));
            return Step::pass();
        }
    }

    REBENCH_PROBE("R15", "relresult-scrap-string", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BGSLocalizedStringDL::ResolveID and GetText (ScrapStringBuffer results REL moves out of the engine's place): two live results never "
                           "share a scrap block and the first keeps its text" },
        scrapStringStep);
}
