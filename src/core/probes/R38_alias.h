#pragma once

// A reference of the probe's own in the place of what a running quest's alias holds, for functions that find their reference by an alias.

#include <cstdint>

#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESObjectREFRs.h"

#include "core/probes/DCommon.h"

namespace re_bench::probe::r38
{
    /**
     * Puts a reference in the place of the one a running quest's alias holds, for as long as it lives. Only the handle changes: the
     * alias's data stays on the reference it was given to.
     */
    class AliasSwap
    {
    public:
        explicit AliasSwap(const RE::ObjectRefHandle& a_reference)
            : _mine(a_reference)
        {
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || !quest->HasFlag(RE::QuestFlag::kEnabled) || quest->HasFlag(RE::QuestFlag::kStageWait) || quest->promoteTask) {
                    continue;
                }
                for (std::uint32_t i = 0; i < quest->aliases.size(); ++i) {
                    auto* alias = quest->aliases[i];
                    if (!alias || d_common::className(alias) != "BGSRefAlias" || alias->flags.any(RE::BGSBaseAlias::FLAGS::kSceneOptional)) {
                        continue;
                    }
                    if (quest->GetAliasIndex(alias->aliasID) != i || quest->aliasedHandles.size() <= i || quest->aliasedHandles[i].empty()) {
                        continue;
                    }
                    RE::ObjectRefHandle held;
                    quest->GetAliasedRef(&held, alias->aliasID);
                    if (!held || held == RE::PlayerCharacter::GetSingleton()->GetHandle()) {
                        continue;
                    }
                    _quest = quest;
                    _index = i;
                    _alias = alias;
                    _held = held;
                    swap(_held, _mine);
                    return;
                }
            }
        }

        AliasSwap(const AliasSwap&) = delete;
        AliasSwap& operator=(const AliasSwap&) = delete;

        ~AliasSwap()
        {
            if (_quest) {
                swap(_mine, _held);
            }
        }

        [[nodiscard]] RE::TESQuest* quest() const
        {
            return _quest;
        }

        [[nodiscard]] std::uint32_t alias() const
        {
            return _alias->aliasID;
        }

        [[nodiscard]] RE::BGSBaseAlias& record() const
        {
            return *_alias;
        }

    private:
        void swap(const RE::ObjectRefHandle& a_from, const RE::ObjectRefHandle& a_to) const
        {
            const RE::BSAutoWriteLock lock{ _quest->aliasAccessLock };
            _quest->SwapAliasedRefsAt(_index, a_from, a_to);
        }

        RE::ObjectRefHandle _mine;
        RE::ObjectRefHandle _held;
        RE::TESQuest* _quest = nullptr;
        std::uint32_t _index = 0;
        RE::BGSBaseAlias* _alias = nullptr;
    };
}
