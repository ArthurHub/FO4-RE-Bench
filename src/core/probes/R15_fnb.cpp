// R15 fnb: the record loaders as the engine runs them at data load, the quest's dialogue unload and reload, the alias
// test character's destroy, and the scene's action factory and steps.
#include <atomic>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15_fnb
{
    namespace
    {
        using namespace d_common;

        std::uintptr_t at(const REL::RelocationID a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        /**
         * Every E8 call of a_target in the exe's code. For a function whose first instructions can't take a hook (a test
         * and a short jump), the watch goes on all its calls instead.
         */
        std::vector<std::uintptr_t> callsOf(const std::uintptr_t a_target)
        {
            std::vector<std::uintptr_t> found;
            const auto text = REL::Module::get().segment(REL::Segment::text);
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(text.address());
            for (std::size_t i = 0; i + 5 <= text.size(); ++i) {
                if (bytes[i] != 0xE8) {
                    continue;
                }
                std::int32_t rel;
                std::memcpy(&rel, bytes + i + 1, 4);
                if (text.address() + i + 5 + static_cast<std::intptr_t>(rel) == a_target) {
                    found.push_back(text.address() + i);
                }
            }
            return found;
        }

        // ---------------------------------------------------------------- fnb-record-loaders

        struct LoaderCounts
        {
            std::atomic<std::uint32_t> checked{ 0 };
            std::atomic<std::uint32_t> wrong{ 0 };
            std::atomic<std::uint32_t> fullChunks{ 0 };
            std::atomic<std::uint32_t> named{ 0 };
            std::string firstWrong;
        };

        LoaderCounts g_loadForm, g_keywords, g_description, g_fullName, g_model;

        void markWrong(LoaderCounts& a_counts, std::string a_why)
        {
            if (a_counts.wrong.fetch_add(1) == 0) {
                a_counts.firstWrong = std::move(a_why);
            }
        }

        re::WatchSpec loadFormSpec()
        {
            return { .binding = "TESForm::LoadForm",
                .function = at(REL::RelocationID(759477, 2193140)),
                .prologues = { "488BC2488BD1", "488BC2488BD1", "488BC2488BD1", "488BC2488BD1" } };
        }

        re::WatchSpec soundTagSpec()
        {
            return { .binding = "TESForm::LoadSoundTagComponent",
                .function = at(REL::RelocationID(147778, 2193138)),
                .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        re::WatchSpec vmDataSpec()
        {
            return { .binding = "TESForm::LoadVMData",
                .function = at(REL::RelocationID(707714, 2193137)),
                .prologues = { "4C8BDC5657", "4C8BDC574154", "4C8BDC574154", "4C8BDC5657" } };
        }

        re::WatchSpec keywordsSpec()
        {
            return { .binding = "BGSKeywordForm::Load",
                .function = at(REL::RelocationID(924700, 2192758)),
                .prologues = { "4C8BDC5355", "4C8BDC5355", "4C8BDC5355", "4C8BDC5355" } };
        }

        re::WatchSpec descriptionSpec()
        {
            return { .binding = "TESDescription::LoadDescriptionData",
                .function = at(REL::RelocationID(948516, 2193021)),
                .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec fullNameSpec()
        {
            // scanned once, at plugin load: after that the hooks own the calls and a scan finds none
            static const auto function = at(REL::RelocationID(180349, 2193215));
            static const auto sites = callsOf(function);
            return { .binding = "TESFullName::LoadFullNameChunk", .function = function, .sites = sites };
        }

        re::WatchSpec modelSpec()
        {
            static const auto function = at(REL::RelocationID(1187988, 2193299));
            static const auto sites = callsOf(function);
            return { .binding = "TESModel::LoadModelChunk", .function = function, .sites = sites };
        }

        constexpr std::uint32_t FULL = 0x4C4C5546; // 'FULL'
        constexpr std::uint32_t MODL = 0x4C444F4D; // 'MODL'

        /**
         * Writes the loader watches at plugin load. Each after-check runs while the file still sits on the record:
         * LoadForm gave the form the record's ID, a keyword list holds keywords only, a description noted where its
         * chunk is, a FULL chunk gave a name, a MODL chunk a model path.
         */
        void installLoaderWatches()
        {
            installAtLoad({ loadFormSpec(), soundTagSpec(), vmDataSpec(), keywordsSpec(), descriptionSpec(), fullNameSpec(), modelSpec() });
            re::installWatch(loadFormSpec(), true).setAfter([](const re::WatchCall& a_call) {
                const auto* form = reinterpret_cast<const RE::TESForm*>(a_call.args[0]);
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[1]);
                if (!form || !file) {
                    return;
                }
                ++g_loadForm.checked;
                if (form->GetFormID() != file->currentform.formID) {
                    markWrong(g_loadForm, std::format("form {:08X} for record {:08X}", form->GetFormID(), file->currentform.formID));
                }
            });
            re::installWatch(keywordsSpec(), true).setAfter([](const re::WatchCall& a_call) {
                const auto* keywords = reinterpret_cast<const RE::BGSKeywordForm*>(a_call.args[0]);
                if (!keywords || !keywords->keywords) {
                    return;
                }
                ++g_keywords.checked;
                for (std::uint32_t i = 0; i < keywords->numKeywords; ++i) {
                    const auto* keyword = keywords->keywords[i];
                    if (!keyword || keyword->GetFormType() != RE::ENUM_FORM_ID::kKYWD) {
                        markWrong(g_keywords, std::format("entry {} of {} is {}", i, keywords->numKeywords, className(keyword)));
                        return;
                    }
                }
            });
            re::installWatch(descriptionSpec(), true).setAfter([](const re::WatchCall& a_call) {
                const auto* description = reinterpret_cast<const RE::TESDescription*>(a_call.args[0]);
                if (!description || !a_call.args[1]) {
                    return;
                }
                ++g_description.checked;
                if (description->fileOffset == 0 && description->chunkOffset == 0) {
                    markWrong(g_description, "no chunk position noted");
                }
            });
            re::installWatch(fullNameSpec(), true).setAfter([](const re::WatchCall& a_call) {
                const auto* name = reinterpret_cast<const RE::TESFullName*>(a_call.args[0]);
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[1]);
                if (!name || !file) {
                    return;
                }
                ++g_fullName.checked;
                if (file->currentchunkID.underlying() == static_cast<std::int32_t>(FULL)) {
                    ++g_fullName.fullChunks;
                    if (name->GetFullNameLength() > 0) {
                        ++g_fullName.named;
                    }
                }
            });
            re::installWatch(modelSpec(), true).setAfter([](const re::WatchCall& a_call) {
                const auto* model = reinterpret_cast<const RE::TESModel*>(a_call.args[0]);
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[1]);
                if (!model || !file) {
                    return;
                }
                ++g_model.checked;
                if (file->currentchunkID.underlying() == static_cast<std::int32_t>(MODL)) {
                    ++g_model.fullChunks;
                    if (!model->model.empty()) {
                        ++g_model.named;
                    }
                }
            });
        }

        std::optional<std::string> judgeCounts(Context& ctx, const re::WatchSpec& a_spec, LoaderCounts& a_counts)
        {
            auto& watch = re::installWatch(a_spec, true);
            const auto binding = std::string(a_spec.binding);
            if (!watch.written()) {
                return binding + ": no hook (" + watch.failure() + ")";
            }
            ctx.note(binding,
                std::format("{} calls, {} checked, {} wrong, {} of {} name chunks gave a name",
                    watch.calls(),
                    a_counts.checked.load(),
                    a_counts.wrong.load(),
                    a_counts.named.load(),
                    a_counts.fullChunks.load()));
            if (watch.calls() == 0) {
                return binding + ": no call while the data loaded";
            }
            if (a_counts.wrong.load()) {
                return binding + ": " + a_counts.firstWrong;
            }
            if (a_counts.fullChunks.load() && !a_counts.named.load()) {
                return binding + ": no name chunk gave a name";
            }
            return std::nullopt;
        }

        /**
         * The record loaders as the engine ran them from plugin load (see installLoaderWatches). The sound tag and VM data
         * loaders are only counted: they must have run.
         */
        Step loadersStep(Context& ctx)
        {
            if (const auto failure = firstOf({ judgeCounts(ctx, loadFormSpec(), g_loadForm),
                    judgeCounts(ctx, keywordsSpec(), g_keywords),
                    judgeCounts(ctx, descriptionSpec(), g_description),
                    judgeCounts(ctx, fullNameSpec(), g_fullName),
                    judgeCounts(ctx, modelSpec(), g_model) })) {
                return Step::fail(*failure);
            }
            for (const auto& spec : { soundTagSpec(), vmDataSpec() }) {
                const auto& watch = re::installWatch(spec, true);
                ctx.note(std::string(spec.binding), std::format("{} calls", watch.calls()));
                if (!watch.written() || watch.calls() == 0) {
                    return Step::fail(std::string(spec.binding) + (watch.written() ? ": no call while the data loaded" : ": no hook (" + watch.failure() + ")"));
                }
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- fnb-quest-dialogue

        constexpr RE::DIALOGUE_TYPE TOPIC_TYPES[] = { RE::DIALOGUE_TYPE::kSceneDialogue,
            RE::DIALOGUE_TYPE::kCombat,
            RE::DIALOGUE_TYPE::kFavors,
            RE::DIALOGUE_TYPE::kDetection,
            RE::DIALOGUE_TYPE::kService,
            RE::DIALOGUE_TYPE::kMiscellaneous };

        /**
         * The topics of the quest's unbranched types (GetTopicArray, tested), counted.
         */
        std::uint32_t countTopics(RE::TESQuest& a_quest)
        {
            std::uint32_t count = 0;
            for (const auto type : TOPIC_TYPES) {
                if (const auto* topics = a_quest.GetTopicArray(type, nullptr)) {
                    count += topics->size();
                }
            }
            return count;
        }

        /**
         * A quest that isn't running, has topics, and that IsSafeToFreeInfos lets go: its dialogue unloaded with
         * FreeAllChildData and read back with LoadAllChildData leaves it with the topics it had.
         */
        Step questDialogueStep(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return Step::fail("no TESDataHandler");
            }
            RE::TESQuest* chosen = nullptr;
            std::uint32_t before = 0, unsafe = 0;
            for (auto* quest : handler->GetFormArray<RE::TESQuest>()) {
                if (!quest || (quest->data.flags & 0x1) != 0) {
                    continue;
                }
                const auto topics = countTopics(*quest);
                if (topics == 0) {
                    continue;
                }
                if (!quest->IsSafeToFreeInfos()) {
                    ++unsafe;
                    continue;
                }
                chosen = quest;
                before = topics;
                break;
            }
            ctx.note("IsSafeToFreeInfos", std::format("{} stopped quests with topics answered false before one answered true", unsafe));
            if (!chosen) {
                return Step::skip("no stopped quest with topics that may free its infos");
            }
            chosen->FreeAllChildData(false);
            const auto freed = countTopics(*chosen);
            chosen->LoadAllChildData();
            const auto after = countTopics(*chosen);
            ctx.note("quest",
                std::format("{:08X} {}: {} topics, {} after FreeAllChildData, {} after LoadAllChildData", chosen->GetFormID(), chosen->GetFormEditorID(), before, freed, after));
            if (after != before) {
                return Step::fail(std::format("LoadAllChildData left {} topics of {}", after, before));
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- fnb-alias-test-character

        /**
         * DestroyAliasTestCharacter frees the engine's scratch actor: GetAliasTestCharacter then makes a new Actor with
         * another form ID, and the handle GetAliasTestCharacterHandle gives points at the new one.
         */
        Step aliasTestCharacterStep(Context& ctx)
        {
            auto* first = RE::TESQuest::GetAliasTestCharacter();
            if (!first) {
                return Step::fail("GetAliasTestCharacter gave no actor");
            }
            const auto firstID = first->GetFormID();
            RE::TESQuest::DestroyAliasTestCharacter();
            auto* second = RE::TESQuest::GetAliasTestCharacter();
            const auto handle = RE::TESQuest::GetAliasTestCharacterHandle();
            const auto fromHandle = handle.get();
            ctx.note("actors",
                std::format("{:08X} before, {:08X} ({}) after; the handle's {}",
                    firstID,
                    second ? second->GetFormID() : 0,
                    className(second),
                    fromHandle ? std::format("{:08X}", fromHandle->GetFormID()) : std::string("null")));
            if (!second || className(second) != "Actor") {
                return Step::fail("no new Actor after DestroyAliasTestCharacter");
            }
            if (second->GetFormID() == firstID) {
                return Step::fail("the same actor after DestroyAliasTestCharacter");
            }
            if (fromHandle.get() != second) {
                return Step::fail("GetAliasTestCharacterHandle doesn't point at the new actor");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- fnb-scene-steps

        re::WatchSpec runSceneSpec()
        {
            return { .binding = "BGSScene::RunScene",
                .function = at(REL::RelocationID(1103094, 2206837)),
                .prologues = { "4C8BDC574881ECD0000000", "40574881ECE0000000", "40574881ECE0000000", "4C8BDC574881ECD0000000" } };
        }

        re::WatchSpec startOrEndSpec()
        {
            return { .binding = "BGSScene::StartOrEndScene",
                .function = at(REL::RelocationID(264, 2206836)),
                .prologues = { "40534883EC20", "40574881EC80000000", "40574881EC80000000", "40534883EC20" } };
        }

        re::WatchSpec onActorsSpec()
        {
            return { .binding = "BGSScene::AddorRemoveSceneOnActors",
                .function = at(REL::RelocationID(314420, 2206880)),
                .prologues = { "48895C2408", "48896C2418", "48896C2418", "48895C2408" } };
        }

        constexpr std::uint32_t SCENE_WAIT = 240;

        /**
         * CreateAction makes an action of each type whose GetActionType answers that type (the actions are left to
         * leak); then the scene steps the engine runs on its own in the next frames are judged: each gets a BGSScene.
         */
        Step sceneStep(Context& ctx)
        {
            if (ctx.step() == 0) {
                std::vector<std::string> made;
                for (std::uint32_t type = RE::BGSSceneAction::kDialogue; type <= RE::BGSSceneAction::kRadio; ++type) {
                    const auto actionType = static_cast<RE::BGSSceneAction::SCENE_ACTION_TYPE>(type);
                    auto* action = RE::BGSSceneAction::CreateAction(actionType);
                    if (!action) {
                        return Step::fail(std::format("CreateAction({}) made nothing", type));
                    }
                    made.push_back(className(action));
                    if (action->GetActionType() != actionType) {
                        return Step::fail(std::format("CreateAction({}) made a {} of type {}", type, made.back(), static_cast<std::uint32_t>(action->GetActionType())));
                    }
                }
                std::string list;
                for (const auto& name : made) {
                    list += (list.empty() ? "" : ", ") + name;
                }
                ctx.note("BGSSceneAction::CreateAction", list);
                installAll(ctx, { runSceneSpec(), startOrEndSpec(), onActorsSpec() });
                return Step::next();
            }
            if (ctx.step() < SCENE_WAIT) {
                return Step::next();
            }
            const auto isScene = [](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                return name == "BGSScene" ? std::nullopt : std::optional<std::string>("called on a " + name);
            };
            std::uint32_t seen = 0;
            for (const auto& spec : { runSceneSpec(), startOrEndSpec(), onActorsSpec() }) {
                const auto& watch = re::installWatch(spec);
                seen += watch.calls();
                if (const auto failure = judgeSeen(ctx, spec, watch, isScene)) {
                    return Step::fail(*failure);
                }
            }
            return Step::pass(seen ? "" : "CreateAction checked; no scene ran in the wait");
        }
    }

    REBENCH_PROBE("R15", "fnb-record-loaders", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "TESForm::LoadForm / LoadSoundTagComponent / LoadVMData, BGSKeywordForm::Load, TESDescription::LoadDescriptionData, "
                           "TESFullName::LoadFullNameChunk and TESModel::LoadModelChunk as the engine runs them at data load (watches from plugin load)",
            .atLoad = installLoaderWatches },
        loadersStep);

    REBENCH_PROBE("R15", "fnb-quest-dialogue", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESQuest::IsSafeToFreeInfos, FreeAllChildData and LoadAllChildData on a stopped quest: its topics (GetTopicArray) come back" },
        questDialogueStep);

    REBENCH_PROBE("R15", "fnb-alias-test-character", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESQuest::DestroyAliasTestCharacter: GetAliasTestCharacter makes a new Actor after it, and its handle points there" },
        aliasTestCharacterStep);

    REBENCH_PROBE("R15", "fnb-scene-steps", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = SCENE_WAIT + 20,
            .description = "BGSSceneAction::CreateAction for each type (GetActionType), then BGSScene::RunScene / StartOrEndScene / AddorRemoveSceneOnActors "
                           "as the engine calls them (a BGSScene each; not judged when no scene runs)" },
        sceneStep);
}
