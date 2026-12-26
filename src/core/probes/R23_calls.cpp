// Round 23 (r23), direct calls: what the engine itself seldom calls in a test session, called by the probe on actors, groups and
// buffers of its own, or on the player with what it has already. The ones that last (a wake-up, a yield, an autosave) run only
// by name.

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r23_calls
{
    namespace
    {
        using namespace d_common;
        using Why = std::optional<std::string>;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        float valueOf(const RE::ActorValueInfo* a_value)
        {
            return a_value ? player().GetActorValue(*a_value) : 0.0F;
        }

        // =========================================================================================================
        // the player

        /**
         * One of the player's own face tints set to the value and color it has.
         */
        Why sameTint(Context& ctx)
        {
            auto* tints = player().tintingData;
            const RE::BGSCharacterTint::Entry* entry = nullptr;
            if (tints) {
                // one that shows: a strength of 0 takes the tint out of the list
                const auto found = std::ranges::find_if(tints->entriesA, [](const auto* a_entry) {
                    return a_entry && a_entry->tingingValue > 0;
                });
                entry = found != tints->entriesA.end() ? *found : nullptr;
            }
            if (!entry) {
                ctx.note("SetTintingData", "not called: the player has no tint that shows");
                return std::nullopt;
            }
            const auto id = entry->idLink;
            const auto value = static_cast<float>(entry->tingingValue) / 100.0F;
            const int was = entry->tingingValue;
            const auto count = tints->entriesA.size();
            const bool palette = className(entry).contains("Palette");
            const auto color = palette ? static_cast<const RE::BGSCharacterTint::PaletteEntry*>(entry)->tintingColor : 0;
            player().SetTintingData(id, value, color);
            const auto* after = player().tintingData->GetEntryByID(id);
            ctx.note("SetTintingData", std::format("tint {} of {}: {} -> {}", id, count, was, after ? after->tingingValue : 255));
            return after && std::abs(static_cast<int>(after->tingingValue) - was) <= 1 && player().tintingData->entriesA.size() == count
                       ? std::nullopt
                       : Why("SetTintingData with the tint's own value changed it");
        }

        Why journal(Context& ctx)
        {
            RE::TESQuestStageItem* item = nullptr;
            std::size_t before = 0;
            for (auto* entry : player().questLog) {
                item = item ? item : entry;
                ++before;
            }
            const auto count = [] {
                std::size_t entries = 0;
                for ([[maybe_unused]] const auto* entry : player().questLog) {
                    ++entries;
                }
                return entries;
            };
            const auto logged = [](const RE::TESQuestStageItem* a_item) {
                for (const auto* entry : player().questLog) {
                    if (entry == a_item) {
                        return true;
                    }
                }
                return false;
            };
            if (item) {
                player().AddQuestStageItem(item);
            }
            const auto again = count();
            // a stage's entry the journal hasn't: it comes to the top
            RE::TESQuestStageItem* fresh = nullptr;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || fresh) {
                    continue;
                }
                for (auto* stage : quest->stages) {
                    auto* candidate = stage && !stage->items.empty() ? stage->items[0] : nullptr;
                    if (candidate && candidate->hasLogEntry && !logged(candidate)) {
                        fresh = candidate;
                    }
                    if (fresh) {
                        break;
                    }
                }
            }
            if (!fresh) {
                return "no quest has a stage with a log entry";
            }
            player().AddQuestStageItem(fresh);
            const auto after = count();
            const bool top = *player().questLog.begin() == fresh;
            ctx.note("journal entries before / one again / a new one", std::format("{} / {} / {}, on top {}", before, again, after, top));
            return again == before && after == before + 1 && top ? std::nullopt : Why("AddQuestStageItem doubles an entry or doesn't put a new one on top");
        }

        Why shield(Context& ctx)
        {
            const bool out = player().GetWeaponMagicDrawn();
            player().HideShield();
            player().ShowShield();
            ctx.note("HideShield, ShowShield", out ? "with a weapon out" : "with no weapon out");
            return player().Get3D(false) ? std::nullopt : Why("the player's 3D is gone");
        }

        Why aliases(Context& ctx)
        {
            std::uint32_t asked = 0;
            std::uint32_t given = 0;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!quest || asked >= 40) {
                    continue;
                }
                const RE::BSAutoReadLock lock(quest->aliasAccessLock);
                for (const auto* alias : quest->aliases) {
                    if (alias && className(alias) == "BGSLocAlias" && asked < 40) {
                        const auto* location = quest->FindLocForAlias(static_cast<const RE::BGSLocAlias*>(alias), nullptr);
                        ++asked;
                        given += location != nullptr;
                        if (location && location->GetFormType() != RE::ENUM_FORM_ID::kLCTN) {
                            return "FindLocForAlias gives a form that is no location";
                        }
                    }
                }
            }
            ctx.note("location aliases asked / with a location now", std::format("{} / {}", asked, given));
            return asked ? std::nullopt : Why("no quest has a location alias");
        }

        Why buffer(Context& ctx)
        {
            std::vector<std::uint8_t> source(4096);
            for (std::size_t i = 0; i < source.size(); ++i) {
                source[i] = static_cast<std::uint8_t>(i % 7);
            }
            std::vector<std::uint8_t> out(8192, 0xCD);
            const auto size = RE::BGSSaveLoadUtilities::CompressBuffer(source.data(), 4096, out.data(), 8192);
            std::uint8_t few[8192];
            const auto tiny = RE::BGSSaveLoadUtilities::CompressBuffer(source.data(), 16, few, 8192);
            // a zlib stream begins with 78, its first two bytes divide by 31, and it ends with the source's Adler-32
            std::uint32_t low = 1;
            std::uint32_t high = 0;
            for (const auto byte : source) {
                low = (low + byte) % 65521;
                high = (high + low) % 65521;
            }
            const auto end = size >= 6 && size <= out.size() ? out.data() + size - 4 : out.data();
            const auto adler = static_cast<std::uint32_t>(end[0]) << 24 | static_cast<std::uint32_t>(end[1]) << 16 | static_cast<std::uint32_t>(end[2]) << 8 | end[3];
            const bool zlib = out[0] == 0x78 && (out[0] * 256 + out[1]) % 31 == 0 && adler == (high << 16 | low);
            ctx.note("4096 bytes compressed / 16 bytes / head", std::format("{} / {} / {:02X} {:02X}", size, tiny, out[0], out[1]));
            return size > 0 && size < 400 && tiny == 0 && zlib ? std::nullopt : Why("CompressBuffer isn't a zlib stream of its size");
        }

        /**
         * The time of a topic's speech challenge, kept by the topic info's form ID.
         */
        Why challenge(Context& ctx)
        {
            RE::TESTopicInfo* info = nullptr;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (topic && topic->numTopicInfos > 0 && topic->topicInfos && topic->topicInfos[0]) {
                    info = topic->topicInfos[0];
                    break;
                }
            }
            if (!info) {
                return "no topic has an info";
            }
            player().AddRepeatableSpeechChallengeTopicInfo(info);
            const auto& times = player().currentSpeechRepeatMap;
            const auto found = times.find(info->GetFormID());
            if (found == times.end()) {
                return "AddRepeatableSpeechChallengeTopicInfo kept no time for the info";
            }
            const auto hour = RE::Calendar::GetSingleton()->GetHour();
            ctx.note("speech challenge / the calendar's hour", std::format("{:08X} at {} {} / {}", info->GetFormID(), found->second.date, found->second.hour, hour));
            return std::abs(found->second.hour - hour) < 0.01F ? std::nullopt : Why("the speech challenge's hour isn't the calendar's");
        }

        /**
         * An NPC's face details, set to another texture set and back.
         */
        Why faceDetails(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            const auto& npcs = data->GetFormArray<RE::TESNPC>();
            const auto& sets = data->GetFormArray<RE::BGSTextureSet>();
            const auto npc = std::ranges::find_if(npcs, [](const RE::TESNPC* a_npc) {
                return a_npc && a_npc->headRelatedData;
            });
            if (npc == npcs.end() || sets.empty()) {
                return "no NPC has head data";
            }
            auto* const was = (*npc)->headRelatedData->faceDetails;
            auto* const other = sets[0] == was ? sets[1] : sets[0];
            (*npc)->SetFaceDetails(other);
            const bool set = (*npc)->headRelatedData->faceDetails == other;
            (*npc)->SetFaceDetails(was);
            ctx.note("SetFaceDetails", std::format("NPC {:08X}, was {}", (*npc)->GetFormID(), was ? "set" : "null"));
            return set && (*npc)->headRelatedData->faceDetails == was ? std::nullopt : Why("SetFaceDetails didn't set the NPC's face details");
        }

        Step playerStep(Context& ctx)
        {
            if (const auto why = firstOf({ sameTint(ctx), journal(ctx), shield(ctx), aliases(ctx), buffer(ctx), challenge(ctx), faceDetails(ctx) })) {
                return Step::fail(*why);
            }
            return Step::pass("the player's tints, journal and shield, the aliases, the buffer, the speech challenge and the face details answer as said");
        }

        // =========================================================================================================
        // a settler of the probe's own

        struct SettlerRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::string wrong;
        };

        Step settler(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const bool ready = actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh;
            if (run.phase == 0) {
                if (!ready) {
                    return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process isn't there"));
                }
                ctx.note("ChangeGunState to alert / drawn", std::format("{} / {}", actor->ChangeGunState(RE::GUN_STATE::kAlert), actor->ChangeGunState(RE::GUN_STATE::kDrawn)));
                actor->DoReset3D(false, 0, 0);
                const bool greets = actor->StartGreetingPlayer(nullptr, true);
                const auto target = actor->dialogueItemTarget.get();
                ctx.note("StartGreetingPlayer", std::format("{}, dialogue target {}", greets, className(target.get())));
                if (greets && target.get() != static_cast<RE::TESObjectREFR*>(&player())) {
                    return finish(Step::fail("StartGreetingPlayer says it greets and the player isn't its dialogue target"));
                }
                RE::TaskQueueInterface::GetSingleton()->QueueActorGreetPlayer(*actor, nullptr);
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            if (!actor || !actor->currentProcess) {
                return finish(Step::fail("the settler is gone"));
            }
            if (run.phase == 1) {
                if (ctx.frame() - run.since < 20 || !ready) {
                    return ctx.frame() - run.since < 200 ? Step::next() : finish(Step::fail("DoReset3D left the settler without its 3D"));
                }
                actor->currentProcess->StartCombatFleePackage(actor, &player());
                run.phase = 2;
                run.since = ctx.frame();
                return Step::next();
            }
            const auto* package = actor->GetCurrentPackage();
            const bool flees = package && className(package) == "FleePackage";
            if (!flees && ctx.frame() - run.since < 60) {
                return Step::next();
            }
            ctx.note("package after StartCombatFleePackage",
                package ? std::format("{} {:08X}, type {}", className(package), package->GetFormID(), package->data.packType) : "none");
            return finish(flees ? Step::pass("the settler's 3D came back, it greeted and it flees") : Step::fail("StartCombatFleePackage gave it no flee package"));
        }

        // =========================================================================================================
        // two combat groups of the probe's own

        struct GroupsRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t first = 0;
            std::uint32_t second = 0;
            std::uint32_t since = 0;
        };

        Step groups(Context& ctx)
        {
            auto& run = ctx.state<GroupsRun>();
            auto* all = RE::CombatManager::GetSingleton();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->Get3D()) {
                return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D isn't there"));
            }
            if (!run.first) {
                auto* one = all->CreateCombatGroup();
                auto* two = all->CreateCombatGroup();
                if (!one || !two || one == two) {
                    return finish(Step::fail("CreateCombatGroup gave no two groups"));
                }
                run.first = one->id;
                run.second = two->id;
                run.since = ctx.frame();
                std::string wrong;
                const auto check = [&](const bool a_holds, const std::string_view a_what) {
                    if (!a_holds) {
                        wrong += std::format("{}{}", wrong.empty() ? "" : "; ", a_what);
                    }
                };
                const bool added = all->AddMemberToGroup(*actor, one);
                check(added && one->IsMember(actor), "AddMemberToGroup didn't make the settler a member");
                check(all->AddMemberToGroup(*actor, one) && one->members.size() == 1, "AddMemberToGroup adds a member twice");
                const bool can = RE::CombatGroup::CanMergeGroups(one, two);
                const bool merged = RE::CombatGroup::MergeGroups(one, two);
                ctx.note("the groups can merge / did", std::format("{} / {}, members {} and {}", can, merged, one->members.size(), two->members.size()));
                check(can == merged, "MergeGroups does what CanMergeGroups denies");
                check(!merged || one->members.size() + two->members.size() == 1, "the merge lost or doubled the member");
                one->RemoveMember(actor);
                two->RemoveMember(actor);
                check(!one->IsMember(actor) && !two->IsMember(actor), "RemoveMember left the settler a member");
                const auto searches = one->searchCount;
                one->StartSearch();
                const auto started = one->searchCount;
                one->ClearSearch();
                ctx.note("search count before / started / cleared", std::format("{} / {} / {}", searches, started, one->searchCount));
                if (!wrong.empty()) {
                    return finish(Step::fail(wrong));
                }
                return Step::next();
            }
            if ((all->GetCombatGroup(run.first) || all->GetCombatGroup(run.second)) && ctx.frame() - run.since < 120) {
                return Step::next();
            }
            ctx.note("frames until they were gone", std::to_string(ctx.frame() - run.since));
            return finish(all->GetCombatGroup(run.first) || all->GetCombatGroup(run.second) ? Step::fail("a group without members is still there")
                                                                                            : Step::pass("the settler joined a group once and left it, the groups merge as said"));
        }

        // =========================================================================================================
        // by name only

        /**
         * Turns a bool setting off for its lifetime.
         */
        class Off
        {
        public:
            explicit Off(const char* a_name)
                : _setting(RE::GetINISetting(a_name)),
                  _was(_setting && _setting->GetBinary())
            {
                set(false);
            }

            ~Off()
            {
                set(_was);
            }

            Off(const Off&) = delete;
            Off(Off&&) = delete;
            Off& operator=(const Off&) = delete;
            Off& operator=(Off&&) = delete;

            [[nodiscard]] bool found() const
            {
                return _setting != nullptr;
            }

        private:
            void set(const bool a_on)
            {
                if (_setting) {
                    _setting->SetBinary(a_on);
                }
            }

            RE::Setting* _setting;
            bool _was;
        };

        Step wakeUp(Context& ctx)
        {
            // a wake-up queues the autosave the setting asks for: the player's saves stay as they are
            const Off rest("bSaveOnRest");
            const Off wait("bSaveOnWait");
            const Off travel("bSaveOnTravel");
            if (ctx.step() == 0) {
                if (!rest.found() || !wait.found()) {
                    return Step::skip("no setting for the autosave after a rest: the wake-up would write a save");
                }
                player().WakeUp();
                return Step::next();
            }
            if (ctx.step() < 60) {
                return Step::next();
            }
            ctx.note("sit or sleep state after", std::to_string(static_cast<int>(player().DoGetSitSleepState())));
            return player().Get3D(false) && !player().IsDead(false) ? Step::pass("the player is up after WakeUp") : Step::fail("the player isn't well after WakeUp");
        }

        /**
         * A faction that charges the player for an assault, or null.
         */
        RE::TESFaction* crimeFaction()
        {
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (faction && faction->crimeData.crimevalues.assaultCrimeGold > 0) {
                    return faction;
                }
            }
            return nullptr;
        }

        std::size_t crimes()
        {
            std::size_t count = 0;
            for (const auto* list : RE::ProcessLists::GetSingleton()->globalCrimes) {
                if (list) {
                    for (const auto* crime : *list) {
                        count += crime != nullptr;
                    }
                }
            }
            return count;
        }

        /**
         * A settler of the probe's own charges the player with an assault and fights it, and the player yields: its combat flag
         * is cleared at once. Whether the settler gives up is its own choice, so that is only noted. The bounty stays.
         */
        Step yield(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto reference = run.handle.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const bool ready = actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->middleHigh;
            if (run.phase == 0) {
                if (!ready) {
                    return ctx.step() < 180 ? Step::next() : finish(Step::fail("the settler's 3D or AI process isn't there"));
                }
                auto* faction = crimeFaction();
                if (!faction || !actor->GetNPC()) {
                    return finish(Step::fail("no faction charges for an assault"));
                }
                // an earlier probe's assault leaves a bounty and the player the faction's enemy, who is charged with no new crime
                const bool wasEnemy = faction->GetPCAnEnemy();
                player().SetCrimeGoldValue(faction, true, 0);
                player().SetCrimeGoldValue(faction, false, 0);
                if (wasEnemy) {
                    faction->SetPCAnEnemy(false, true);
                }
                ctx.note("before: the faction's enemy / crimes / jail sentence / escaping",
                    std::format("{:08X} {} / {} / {} / {}", faction->GetFormID(), wasEnemy, crimes(), player().jailSentence, player().escaping != 0));
                actor->GetNPC()->crimeFaction = faction;
                actor->SetFactionRank(faction, 0);
                player().crimeReporting = true;
                run.phase = 1;
                run.since = ctx.frame();
                return Step::next();
            }
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            const auto waited = ctx.frame() - run.since;
            if (run.phase == 1) {
                // the yield works only within seconds of a crime charged to the player: it is tried again until it does
                if (waited % 60 == 30) {
                    actor->AttackAlarm(&player(), false);
                    actor->StartCombat(&player());
                }
                const bool fights = player().playerInCombat && actor->IsInCombat();
                const auto charged = crimes();
                if (fights) {
                    player().AttemptYield(false);
                }
                if (!fights || player().playerInCombat) {
                    if (waited < 700) {
                        return Step::next();
                    }
                    ctx.note("the player / the settler fights / crimes / yield timer",
                        std::format("{} / {} / {} / {}", player().playerInCombat != 0, actor->IsInCombat(), charged, player().yieldTimer));
                    return finish(fights ? Step::fail("the player's combat flag is still set after the yield") : Step::skip("the settler started no fight with the player"));
                }
                ctx.note("yielded after / crimes / yield timer", std::format("{} frames / {} / {}", waited, charged, player().yieldTimer));
                run.phase = 2;
                run.since = ctx.frame();
                return Step::next();
            }
            if (waited < 60) {
                return Step::next();
            }
            ctx.note("a second later the player / the settler fights / yield timer", std::format("{} / {} / {}", player().IsInCombat(), actor->IsInCombat(), player().yieldTimer));
            return finish(Step::pass("the yield took the player out of its fight"));
        }

        Step questDone(Context& ctx)
        {
            RE::TESQuest* done = nullptr;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (quest && quest->QCompletionXP() > 0.0F) {
                    done = quest;
                    break;
                }
            }
            if (!done) {
                return Step::fail("no quest gives experience");
            }
            const auto* experience = RE::ActorValue::GetSingleton()->experience;
            const auto before = valueOf(experience);
            player().OnQuestCompleted(*done);
            const auto after = valueOf(experience);
            ctx.note("experience", std::format("{:08X} gives {}: {} -> {}", done->GetFormID(), done->QCompletionXP(), before, after));
            return after > before ? Step::pass("OnQuestCompleted gave the quest's experience") : Step::fail("OnQuestCompleted gave no experience");
        }

        /**
         * An autosave under a player ID of the probe's own, so that the rotation of the three autosaves touches none of the
         * player's; the files go again.
         */
        Step autosave(Context& ctx)
        {
            constexpr std::uint64_t OWN_ID = 0xBE9C0B29;
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            std::string folder;
            {
                char path[260]{};
                manager->GetSaveDirectoryPath(path);
                folder = path;
            }
            const auto mine = std::format("{:08X}", OWN_ID);
            const auto files = [&] {
                std::vector<std::filesystem::path> found;
                std::error_code error;
                for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
                    if (entry.path().filename().string().contains("_" + mine)) {
                        found.push_back(entry.path());
                    }
                }
                return found;
            };
            const auto was = manager->currentPlayerID;
            manager->currentPlayerID = OWN_ID;
            manager->Autosave();
            manager->currentPlayerID = was;
            const auto made = files();
            for (const auto& file : made) {
                ctx.note("made", file.filename().string());
                std::error_code error;
                std::filesystem::remove(file, error);
            }
            manager->BuildSaveGameList(was);
            const bool named = std::ranges::any_of(made, [](const auto& a_file) {
                return a_file.filename().string().starts_with("Autosave");
            });
            return named && files().empty() ? Step::pass("Autosave wrote an autosave, which is deleted again") : Step::fail("Autosave wrote no autosave of the probe's own");
        }
    }

    REBENCH_PROBE("R23", "calls-player", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "SetTintingData with a tint's own value, AddQuestStageItem with an entry twice and a new one, HideShield, ShowShield, FindLocForAlias, "
                           "CompressBuffer, AddRepeatableSpeechChallengeTopicInfo, SetFaceDetails",
        },
        playerStep);

    REBENCH_PROBE("R23", "calls-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 500,
            .description = "On a settler of the probe's own: ChangeGunState, DoReset3D, StartGreetingPlayer and QueueActorGreetPlayer, StartCombatFleePackage",
        },
        settler);

    REBENCH_PROBE("R23", "calls-groups", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 330,
            .description = "Two combat groups of the probe's own: AddMemberToGroup, MergeGroups against CanMergeGroups, RemoveMember, StartSearch, ClearSearch",
        },
        groups);

    REBENCH_PROBE("R23", "calls-wake-up", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 80,
            .byName = true,
            .description = "PlayerCharacter::WakeUp, with the autosaves of a rest off",
        },
        wakeUp);

    REBENCH_PROBE("R23", "calls-yield", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .byName = true,
            .description = "PlayerCharacter::AttemptYield in a fight with a settler of the probe's own that charged the player with an assault; the bounty stays",
        },
        yield);

    REBENCH_PROBE("R23", "calls-quest-completed", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "PlayerCharacter::OnQuestCompleted with a quest that gives experience",
        },
        questDone);

    REBENCH_PROBE("R23", "calls-autosave", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "BGSSaveLoadManager::Autosave under a player ID of the probe's own; its files are deleted again",
        },
        autosave);
}
