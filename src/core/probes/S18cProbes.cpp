// Slice S18c: S18's rows outside dialogue, chargen, magic and save/load: the gameplay formulas, the console's
// commands and log, conditions, the radio, subtitles, logs, resource IDs and a few form enums. Each probe checks what
// it calls through something else: the game settings the formula reads, a tested binding, RTTI, an engine invariant.

#include <cmath>
#include <cstring>

#include "core/common/CommonUtils.h"
#include "core/game/GameSettings.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * The game setting's value, or NaN when the game has no such setting, so that a comparison with it fails.
         */
        float setting(const std::string& name)
        {
            return game::getFloatSetting(name).value_or(std::numeric_limits<float>::quiet_NaN());
        }

        bool isClose(const float a, const float b)
        {
            return std::isfinite(a) && std::isfinite(b) && std::fabs(a - b) <= 1e-3f * (std::max)(1.0f, std::fabs(b));
        }

        /**
         * The formulas against the settings they read (each read in the exe), BSRandom's ranges, and the calendar's
         * day count against its GameDaysPassed global.
         */
        Step checkFormulas(Context& ctx)
        {
            using namespace RE::GamePlayFormulas;
            using RE::LOCK_LEVEL;
            constexpr float skill = 40.0f;

            const float sweet = GetSweetSpotAngle(skill, LOCK_LEVEL::kEasy, 0, 1.0f);
            const float sweetExpected = setting("fSweetSpotEasy") * (skill * setting("fLockpickSkillSweetSpotMult") + setting("fLockpickSkillSweetSpotBase"));
            ctx.note("sweet spot", std::format("{} (settings give {})", sweet, sweetExpected));
            if (!isClose(sweet, sweetExpected)) {
                return Step::fail("GetSweetSpotAngle isn't fSweetSpotEasy times the skill term");
            }
            if (!isClose(GetSweetSpotAngle(skill, LOCK_LEVEL::kEasy, 1, 1.0f) - sweet, setting("fLockpickBrokenPicksMult"))) {
                return Step::fail("a broken pick doesn't add fLockpickBrokenPicksMult to the sweet spot");
            }
            const float pickBreak = GetPickBreakSeconds(skill, LOCK_LEVEL::kEasy, 1.0f);
            const float breakExpected = setting("fLockpickBreakApprentice") * (skill * setting("fLockpickBreakSkillMult") + setting("fLockpickBreakSkillBase"));
            ctx.note("pick break", std::format("{} (settings give {})", pickBreak, breakExpected));
            if (!isClose(pickBreak, breakExpected) || !isClose(GetPickBreakSeconds(skill, LOCK_LEVEL::kEasy, 2.0f), 2.0f * pickBreak)) {
                return Step::fail("GetPickBreakSeconds isn't fLockpickBreakApprentice times the skill term times a_mult");
            }
            const float partialLow = GetPartialPickAngle(10.0f, LOCK_LEVEL::kHard);
            const float partialHigh = GetPartialPickAngle(90.0f, LOCK_LEVEL::kHard);
            const float termLow = 10.0f * setting("fLockpickSkillPartialPickMult") + setting("fLockpickSkillPartialPickBase");
            const float termHigh = 90.0f * setting("fLockpickSkillPartialPickMult") + setting("fLockpickSkillPartialPickBase");
            if (!isClose(partialLow * termHigh, partialHigh * termLow)) {
                return Step::fail("GetPartialPickAngle isn't in proportion to fLockpickSkillPartialPick's term");
            }
            const float forceLow = GetForceLockChance(0.0f, 1);
            const float forceHigh = GetForceLockChance(100.0f, 1);
            ctx.note("force lock chance", std::format("{} to {}, max {}", forceLow, forceHigh, setting("fLockMaxChance")));
            if (!(forceLow <= forceHigh) || forceHigh > setting("fLockMaxChance") + 1e-3f) {
                return Step::fail("GetForceLockChance doesn't grow with the skill up to fLockMaxChance");
            }
            const auto words = GetHackingWordCount(50.0f);
            const auto minWords = game::getIntSetting("iHackingMinWords").value_or(-1);
            const auto maxWords = game::getIntSetting("iHackingMaxWords").value_or(-1);
            ctx.note("hacking words", std::format("{} in {} to {}", words, minWords, maxWords));
            if (static_cast<int>(words) < (std::min)(minWords, 20) || static_cast<int>(words) > (std::min)(maxWords, 20)) {
                return Step::fail("GetHackingWordCount isn't between iHackingMinWords and iHackingMaxWords");
            }
            const float sprint = CalcSprintingActionPoints(30.0f, 0.5f, 5.0f);
            if (!isClose(CalcSprintingActionPoints(30.0f, 1.0f, 5.0f), 2.0f * sprint) || !(sprint > 0.0f)) {
                return Step::fail("CalcSprintingActionPoints isn't in proportion to the time");
            }
            const float value = CalculateItemValue(100.0f, 1.0f);
            const float bonus = CalculateItemHealthDamageBonus(0.5f);
            ctx.note("item", std::format("value {}, damage bonus {}", value, bonus));
            if (!std::isfinite(value) || !(value > 0.0f) || !std::isfinite(bonus) || bonus < 0.0f) {
                return Step::fail("CalculateItemValue or CalculateItemHealthDamageBonus gives no value an item can have");
            }

            int distinct = 0;
            const auto first = RE::BSRandom::Int(3, 7);
            for (int i = 0; i < 200; ++i) {
                const auto n = RE::BSRandom::Int(3, 7);
                const float f = RE::BSRandom::Float(2.0f, 3.0f);
                const float u = RE::BSRandom::Float0To1();
                if (n < 3 || n > 7 || !(f >= 2.0f && f <= 3.0f) || !(u >= 0.0f && u <= 1.0f)) {
                    return Step::fail(std::format("BSRandom out of range: {} {} {}", n, f, u));
                }
                distinct += n != first;
            }
            if (distinct == 0) {
                return Step::fail("BSRandom::Int gave the same number 200 times");
            }

            const auto* calendar = RE::Calendar::GetSingleton();
            if (calendar && calendar->gameDaysPassed) {
                const auto days = calendar->GetDaysPassed();
                ctx.note("days passed", std::format("{} (global {})", days, calendar->gameDaysPassed->GetValue()));
                if (days != static_cast<std::uint32_t>(calendar->gameDaysPassed->GetValue())) {
                    return Step::fail("Calendar::GetDaysPassed isn't the GameDaysPassed global's value");
                }
            }
            return Step::pass("the formulas follow their settings, BSRandom stays in range, the calendar counts its global's days");
        }

        /**
         * The console's command tables by name, against what the exe's tables hold; the console log takes a formatted line.
         */
        Step checkConsole(Context& ctx)
        {
            const auto* tcs = RE::SCRIPT_FUNCTION::LocateConsoleCommand("togglecombatstats");
            if (!tcs || tcs->output.get() != RE::SCRIPT_OUTPUT::FUNCTION_TOGGLE_COMBAT_STATS || !tcs->shortName || _stricmp(tcs->shortName, "tcs") != 0) {
                return Step::fail("LocateConsoleCommand doesn't find ToggleCombatStats (tcs, output 0x10A)");
            }
            const auto* style = RE::SCRIPT_FUNCTION::LocateScriptCommand("SETCOMBATSTYLE");
            if (!style || style->paramCount != 1 || style->parameters[0].paramType.get() != RE::SCRIPT_PARAM_TYPE::kCombatStyle) {
                return Step::fail("LocateScriptCommand doesn't find SetCombatStyle with its combat style parameter");
            }
            if (RE::SCRIPT_FUNCTION::LocateConsoleCommand("NoSuchCommandAtAll") || RE::SCRIPT_FUNCTION::LocateConsoleCommand("togglecombatstat")) {
                return Step::fail("LocateConsoleCommand finds a command that isn't there");
            }
            RE::SCRIPT_PARAMETER params[2];
            RE::SCRIPT_FUNCTION copy = *tcs;
            copy.SetParameters(params);
            const bool set = copy.paramCount == 2 && copy.parameters == params;
            copy.SetParameters();
            if (!set || copy.paramCount != 0 || copy.parameters) {
                return Step::fail("SetParameters doesn't set the parameter count and array");
            }

            auto* log = RE::ConsoleLog::GetSingleton();
            const bool overlay = log->useConsoleOverlay;
            log->SetUseConsoleOverlay(!overlay);
            const bool flipped = log->useConsoleOverlay == !overlay;
            log->SetUseConsoleOverlay(overlay);
            if (!flipped) {
                return Step::fail("SetUseConsoleOverlay doesn't set the flag");
            }
            log->Log("RE Bench S18c {} {}", "probe", 18);
            const std::string_view buffer = log->buffer.c_str() ? log->buffer.c_str() : "";
            ctx.note("console buffer", std::format("{} bytes", buffer.size()));
            if (!buffer.contains("RE Bench S18c probe 18\n")) {
                return Step::fail("ConsoleLog::Log's line isn't in the log's buffer");
            }
            RE::Console::RunQueuedCommands();
            return Step::pass("the tables give tcs and SetCombatStyle's parameter; the log takes a formatted line");
        }

        /**
         * TESConditionItem::IsTrue with params against IsTrue with the references, item by item over the color forms'
         * and recipes' conditions; ClearAllConditionItems empties a condition of the probe's own.
         */
        Step checkConditions(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            int items = 0;
            int agree = 0;
            const auto compare = [&](const RE::TESCondition& condition) {
                for (auto* item = condition.head; item && items < 400; item = item->next) {
                    RE::ConditionCheckParams params;
                    params.actionRef = player;
                    params.targetRef = player;
                    ++items;
                    agree += item->IsTrue(params) == item->IsTrue(player, player);
                }
            };
            for (const auto* color : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSColorForm>()) {
                compare(color->conditions);
            }
            for (const auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                compare(recipe->conditions);
            }
            ctx.note("condition items", std::format("{} of {} agree", agree, items));
            if (items == 0 || agree != items) {
                return Step::fail("IsTrue(params) and IsTrue(action, target) differ, or no condition was found");
            }

            RE::TESCondition own;
            auto* first = static_cast<RE::TESConditionItem*>(RE::malloc(sizeof(RE::TESConditionItem)));
            auto* second = static_cast<RE::TESConditionItem*>(RE::malloc(sizeof(RE::TESConditionItem)));
            std::memset(first, 0, sizeof(RE::TESConditionItem));
            std::memset(second, 0, sizeof(RE::TESConditionItem));
            first->next = second;
            own.head = first;
            own.ClearAllConditionItems();
            if (own.head) {
                return Step::fail("ClearAllConditionItems leaves a head");
            }
            return Step::pass("IsTrue(params) agrees with IsTrue(refs); ClearAllConditionItems empties the probe's condition");
        }

        /**
         * EnablePlayerRadio against QPlayerRadioEnabled (tested), then the radio as it was.
         */
        Step checkRadio(Context& ctx)
        {
            struct State
            {
                bool was = false;
            };

            auto& state = ctx.state<State>();
            switch (ctx.step()) {
            case 0:
                state.was = RE::RadioManager::QPlayerRadioEnabled();
                RE::RadioManager::EnablePlayerRadio(!state.was, false);
                return Step::next();
            case 1:
            case 2:
            case 3:
                return Step::next();
            case 4:
                if (RE::RadioManager::QPlayerRadioEnabled() == state.was) {
                    RE::RadioManager::EnablePlayerRadio(state.was, false);
                    return Step::fail("EnablePlayerRadio didn't switch the radio");
                }
                RE::RadioManager::EnablePlayerRadio(state.was, false);
                return Step::next();
            case 5:
            case 6:
            case 7:
                return Step::next();
            default:
                ctx.note("radio", std::format("was {}", state.was));
                if (RE::RadioManager::QPlayerRadioEnabled() != state.was) {
                    return Step::fail("EnablePlayerRadio didn't switch the radio back");
                }
                return Step::pass("EnablePlayerRadio switches the radio both ways");
            }
        }

        /**
         * SubtitleManager's event source by RTTI and its queue's entries; Papyrus's BSLog through GameVM's logger; the
         * player's biped model handle lists end in null.
         */
        Step checkManagers(Context& ctx)
        {
            auto* subtitles = RE::SubtitleManager::GetSingleton();
            if (!subtitles) {
                return Step::fail("no SubtitleManager");
            }
            const auto source = re::rttiName(&subtitles->subtitleDisplayData);
            ctx.note("subtitle event source", source ? source->name : "none");
            if (!source || !source->name.contains("BSTValueEventSource") || !source->name.contains("HUDSubtitleDisplayEvent")) {
                return Step::fail("SubtitleManager's subtitleDisplayData isn't a BSTValueEventSource<HUDSubtitleDisplayEvent>");
            }
            {
                auto& lock = RE::SubtitleManager::GetRWLock();
                lock.lock_read();
                const auto& queue = subtitles->subtitlePriorityArray;
                std::string bad;
                for (const auto& info : queue) {
                    if (std::to_underlying(info.priority.get()) >= std::to_underlying(RE::SUBTITLE_PRIORITY::kTotal) || !std::isfinite(info.distFromPlayer)) {
                        bad = "an entry has no priority or distance";
                    } else if (info.topicInfo && !re::rttiName(info.topicInfo)
                                                     .transform([](const auto& n) {
                                                         return n.name == "TESTopicInfo";
                                                     })
                                                     .value_or(false)) {
                        bad = "an entry's topic info isn't a TESTopicInfo";
                    }
                }
                ctx.note("subtitles queued", std::to_string(queue.size()));
                lock.unlock_read();
                if (!bad.empty()) {
                    return Step::fail(bad);
                }
            }

            const auto* vm = RE::GameVM::GetSingleton();
            const auto* log = vm ? vm->logger.log : nullptr;
            if (log) {
                const std::string_view name = log->logName.c_str();
                ctx.note("papyrus log", std::format("{} in {}, buffer {}", name, log->logPath.c_str(), log->bufferSize));
                const auto inBuffer = [&](const char* p) {
                    return !p || (p >= log->buffer && p <= log->buffer + log->bufferSize);
                };
                if (name.empty() || log->logsToKeep < 1 || !inBuffer(log->writePos) || !inBuffer(log->readPos)) {
                    return Step::fail("GameVM's BSLog has no name, or its positions are outside its buffer");
                }
            } else {
                ctx.note("papyrus log", "none (Papyrus logging off)");
            }

            int lists = 0;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (const auto* biped = player->biped.get()) {
                for (const auto& part : biped->object) {
                    const auto* node = part.handleList.head;
                    if (!node) {
                        continue;
                    }
                    int steps = 0;
                    while (node && steps < 256) {
                        if (!node->handle.entry) {
                            return Step::fail("a biped part's handle list has a node without a handle");
                        }
                        node = node->next;
                        ++steps;
                    }
                    if (node) {
                        return Step::fail("a biped part's handle list doesn't end in null");
                    }
                    ++lists;
                }
            }
            ctx.note("biped handle lists", std::to_string(lists));
            return Step::pass("the subtitle source is its class, Papyrus's log reads right, the handle lists end in null");
        }

        /**
         * BSResource::ID::GenerateFromPath: the same path in another case and slash gives the same ID, another file in
         * the folder the same folder and extension. BGSLocalizedStringIL finds strings in Fallout4.esm.
         */
        Step checkResources(Context& ctx)
        {
            RE::BSResource::ID a, b, c;
            a.GenerateFromPath("Meshes\\REBench\\Probe.nif");
            b.GenerateFromPath("meshes/rebench/probe.NIF");
            c.GenerateFromPath("meshes\\rebench\\other.nif");
            ctx.note("ids", std::format("{:08X} {:08X} {:08X} / {:08X}", a.file, a.ext, a.dir, c.file));
            if (!(a == b) || a.file == c.file || a.ext != c.ext || a.dir != c.dir || a.file == 0) {
                return Step::fail("GenerateFromPath doesn't hash a path by file, extension and folder");
            }

            const auto* file = RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm");
            if (!file) {
                return Step::fail("no Fallout4.esm");
            }
            ctx.note("Fallout4.esm lastError", std::to_string(std::to_underlying(file->lastError.get())));
            if (std::to_underlying(file->lastError.get()) > std::to_underlying(RE::TES_RETURN_CODE::kCreateFailure)) {
                return Step::fail("Fallout4.esm's lastError isn't a TES_RETURN_CODE");
            }
            RE::BSFixedStringCS text;
            RE::BGSLocalizedStringIL::LookupByID(text, file, 0);
            const bool zeroEmpty = text.empty();
            int found = 0;
            for (std::uint32_t id = 1; id < 3000; id += 7) {
                RE::BGSLocalizedStringIL::LookupByID(text, file, id);
                found += !text.empty();
            }
            ctx.note("localized strings", std::format("{} of 429 IDs have a text; ID 0 {}", found, zeroEmpty ? "empty" : "has one"));
            if (!zeroEmpty || found == 0) {
                return Step::fail("LookupByID finds no strings, or one for ID 0");
            }
            return Step::pass("GenerateFromPath hashes by file, extension and folder; LookupByID finds Fallout4.esm's strings");
        }

        /**
         * The art objects' types and the color forms' flags stay within their enums; VATS allows criticals with no
         * command queued.
         */
        Step checkFormEnums(Context& ctx)
        {
            std::array<int, 4> types{};
            for (const auto* art : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSArtObject>()) {
                const auto type = std::to_underlying(art->data.artType.get());
                if (type < 0 || type >= std::to_underlying(RE::BGSArtObject::ArtType::kTotal)) {
                    return Step::fail(std::format("art object {:08X} has type {}", art->GetFormID(), type));
                }
                ++types[type];
            }
            ctx.note("art types", std::format("casting {}, hit {}, enchant {}", types[0], types[1], types[2]));
            int remapping = 0;
            for (const auto* color : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSColorForm>()) {
                constexpr auto known = std::to_underlying(RE::BGSColorForm::Flags::kPlayable) | std::to_underlying(RE::BGSColorForm::Flags::kRemappingIndex) |
                                       std::to_underlying(RE::BGSColorForm::Flags::kExtendedLUT);
                if (color->flags & ~static_cast<std::uint32_t>(known)) {
                    return Step::fail(std::format("color form {:08X} has flags {:X}", color->GetFormID(), color->flags));
                }
                if (color->flags & std::to_underlying(RE::BGSColorForm::Flags::kRemappingIndex)) {
                    ++remapping;
                    if (!std::isfinite(color->remappingIndex)) {
                        return Step::fail("a remapping color form has no remapping index");
                    }
                }
            }
            ctx.note("remapping color forms", std::to_string(remapping));
            if (types[1] == 0) {
                return Step::fail("no art object is a magic hit effect");
            }

            auto* vats = RE::VATS::GetSingleton();
            if (vats && vats->commands.empty()) {
                if (!vats->CanActivateCriticals()) {
                    return Step::fail("CanActivateCriticals says no with no command queued");
                }
                ctx.note("VATS", "criticals allowed with no command");
            }
            return Step::pass("art types and color flags stay in their enums; VATS allows criticals when idle");
        }
    }

    REBENCH_PROBE("S18c", "formulas", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GamePlayFormulas against the settings they read, BSRandom's ranges, Calendar::GetDaysPassed against its global",
        },
        checkFormulas);

    REBENCH_PROBE("S18c", "console", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "SCRIPT_FUNCTION::Locate*Command and SetParameters against the exe's tables; ConsoleLog::Log and SetUseConsoleOverlay; RunQueuedCommands",
        },
        checkConsole);

    REBENCH_PROBE("S18c", "conditions", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESConditionItem::IsTrue(params) against IsTrue(refs); TESCondition::ClearAllConditionItems on the probe's own items",
        },
        checkConditions);

    REBENCH_PROBE("S18c", "radio", Safety::Mutating,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "RadioManager::EnablePlayerRadio both ways against QPlayerRadioEnabled, the radio left as it was",
        },
        checkRadio);

    REBENCH_PROBE("S18c", "managers", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "SubtitleManager and SubtitleInfo, GameVM's BSLog, the biped's BSModelDB::HandleListHead lists",
        },
        checkManagers);

    REBENCH_PROBE("S18c", "resources", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSResource::ID::GenerateFromPath's hashing; BGSLocalizedStringIL::LookupByID on Fallout4.esm; TESFile::lastError",
        },
        checkResources);

    REBENCH_PROBE("S18c", "form-enums", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSArtObject::ArtType and BGSColorForm::Flags over every form; VATS::CanActivateCriticals with no command",
        },
        checkFormEnums);
}
