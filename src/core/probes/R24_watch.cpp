// Round 24 (R24), the rest seen: bindings of sound, menus, scripts and the world that the engine calls by itself. Their watches
// are written at plugin load, so they see its calls while the session loads and the other probes play their scenes.

#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/SubtitleManager.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r24_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;

        /**
         * One watched binding: why a call isn't what the binding says, or nothing. Asked right after the call, while its
         * arguments still live, for the first calls only.
         */
        struct Watched
        {
            re::WatchSpec spec;
            std::function<std::string(const Call&)> why;
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::uint32_t blank = 0;
            std::mutex lock;
            std::string wrong;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class T>
        const T* arg(const Call& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<const T*>(a_call.args[a_index]);
        }

        std::string isClass(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == a_class ? "" : std::format("argument {} is a {}, not a {}", a_index, name, a_class);
        }

        std::string answersClass(const Call& a_call, const std::string_view a_class)
        {
            const auto name = className(reinterpret_cast<const void*>(a_call.result));
            return name == a_class ? "" : std::format("its answer is a {}, not a {}", name, a_class);
        }

        std::string endsIn(const Call& a_call, const std::size_t a_index, const std::string_view a_end)
        {
            const auto name = className(arg<void>(a_call, a_index));
            if (isBlank(arg<void>(a_call, a_index))) {
                return std::string(BLANK);
            }
            return name.ends_with(a_end) ? "" : std::format("argument {} is a {}, no {}", a_index, name, a_end);
        }

        std::string isReference(const Call& a_call, const std::size_t a_index)
        {
            const auto name = className(arg<void>(a_call, a_index));
            static constexpr std::array REFERENCES{ "TESObjectREFR", "Actor", "PlayerCharacter", "Hazard", "Explosion" };
            const bool is = name.ends_with("Projectile") || std::ranges::any_of(REFERENCES, [&](const char* a_class) {
                return name == a_class;
            });
            return is ? "" : std::format("argument {} is a {}, not a reference", a_index, name);
        }

        std::string is(const Call& a_call, const std::size_t a_index, const void* a_want, const std::string_view a_what)
        {
            return arg<void>(a_call, a_index) == a_want ? "" : std::format("argument {} isn't {}", a_index, a_what);
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string isPoint(const Call& a_call, const std::size_t a_index)
        {
            const auto* point = arg<RE::NiPoint3>(a_call, a_index);
            return point && std::isfinite(point->x) && std::abs(point->x) < 1.0e7F && std::abs(point->z) < 1.0e7F
                       ? ""
                       : std::format("argument {} is no place: {}", a_index, point ? std::format("{}, {}, {}", point->x, point->y, point->z) : "null");
        }

        /**
         * The first of some answers that names something wrong.
         */
        std::string first(const std::initializer_list<std::string> a_answers)
        {
            for (const auto& answer : a_answers) {
                if (!answer.empty()) {
                    return answer;
                }
            }
            return {};
        }

        std::string isManager(const Call& a_call)
        {
            const auto* manager = arg<RE::Inventory3DManager>(a_call, 0);
            return manager && manager->loadedModels.size() < 1000 && std::isfinite(manager->modelScale) ? "" : "it has no model manager";
        }

        std::string isMachine(const Call& a_call)
        {
            return isClass(a_call, 0, "BSScript::Internal::VirtualMachine");
        }

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "Inventory3DManager::Display",
                      .function = address(REL::VariantID(475804, 2249085, 0x1306E70)),
                      .prologues = { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } },
                    [](const Call& c) -> std::string {
                        return isManager(c);
                    } },
                { { .binding = "ContainerMenuBase::UpdateList_Helper",
                      .function = address(REL::RelocationID(980079, 2222869)),
                      .prologues = { "48895C2408", "4053564157", "4053564157", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Menu"), c.args[1] && c.args[2] ? "" : "it has no inventory or partial list", isBool(c.args[5], "its side") });
                    } },
                { { .binding = "PipboyInventoryMenu::PopulateItemcard",
                      .function = address(REL::RelocationID(284223, 2224165)),
                      .prologues = { "488BC4554154", "488BC4554154", "488BC4554154", "488BC4554154" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PipboyInventoryMenu"), c.args[1] ? isClass(c, 1, "PipboyObject") : "" });
                    } },
                { { .binding = "PipboyInventoryData::AddItemToData",
                      .function = address(REL::RelocationID(751629, 2225260)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, &RE::PipboyDataManager::GetSingleton()->inventoryData, "the Pip-Boy's item list"),
                            c.args[2] ? isClass(c, 2, "BGSInventoryItem::Stack") : "it has no stack" });
                    } },
                { { .binding = "WorkshopMenu::ShouldShowTagForSearch",
                      .function = address(REL::VariantID(215177, 2225009, 0xC08190)),
                      .prologues = { "488BC4574156", "488BC4574156", "488BC4574156", "488BC4574156" } },
                    [](const Call& c) -> std::string {
                        return (c.result & 0xFFFFFFFF) <= 2 ? "" : std::format("its answer is {}", c.result & 0xFFFFFFFF);
                    } },
                { { .binding = "Workshop::HandleReferenceEvent",
                      .function = address(REL::RelocationID(939220, 2194951)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1) });
                    } },
                { { .binding = "MuzzleFlash::SpawnMuzzleFlash",
                      .function = address(REL::RelocationID(962811, 2236923)),
                      .prologues = { "4883EC284885C9", "4883EC284885C9", "4883EC284885C9", "4883EC284885C9" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1) });
                    } },
                { { .binding = "TESProduceForm::HandleActivate",
                      .function = address(REL::RelocationID(1148213, 2193330)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), isReference(c, 2), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESAudio::CategorizeVoice",
                      .function = address(REL::RelocationID(1122067, 2226929)),
                      .prologues = { "40534883EC40", "40574883EC40", "40574883EC40", "40534883EC40" } },
                    [](const Call& c) -> std::string {
                        return first(
                            { isReference(c, 0), c.args[1] ? "" : "it has no sound", c.args[2] ? isClass(c, 2, "BGSScene") : "", c.args[3] ? isClass(c, 3, "TESTopic") : "" });
                    } },
                { { .binding = "TESAudio::PlayWeaponFireSounds",
                      .function = address(REL::RelocationID(1085537, 2226949)),
                      .prologues = { "48895C2408", "48895C2418", "48895C2418", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BGSSoundKeywordMapping"), c.args[1] && c.args[2] && c.args[3] ? "" : "it lacks an object or a handle" });
                    } },
                { { .binding = "BGSAudio::PlayOneShot",
                      .function = address(REL::RelocationID(376497, 2228531)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no handle", c.args[1] ? isClass(c, 1, "BGSSoundDescriptorForm") : "", isPoint(c, 2) });
                    } },
                { { .binding = "BSGameSound::CalcInitialFrequency",
                      .function = address(REL::RelocationID(1456559, 2267475)),
                      .prologues = { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } },
                    [](const Call& c) -> std::string {
                        return endsIn(c, 0, "GameSound");
                    } },
                { { .binding = "BSGameSound::UpdateFrequencyModifier",
                      .function = address(REL::RelocationID(157156, 2267454)),
                      .prologues = { "4889742418", "4889742418", "4889742418", "4889742418" },
                      .shape = re::WatchShape::FloatResult },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "GameSound"), c.floats[0] >= 0.0F && c.floats[0] < 100.0F ? "" : std::format("its answer is {}", c.floats[0]) });
                    } },
                { { .binding = "SubtitleManager::UpdateSubtitles",
                      .function = address(REL::VariantID(381778, 2249545, 0x1330870)),
                      .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::SubtitleManager::GetSingleton(), "the subtitle manager");
                    } },
                { { .binding = "SubtitleManager::DisplayNextSubtitle",
                      .function = address(REL::RelocationID(102120, 2249551)),
                      .prologues = { "405641544883EC48", "41554883EC60", "41554883EC60", "405641544883EC58" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::SubtitleManager::GetSingleton(), "the subtitle manager"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "EyeTrackingService::ChangeEyeTarget",
                      .function = address(REL::RelocationID(740637, 2219238)),
                      .prologues = { "40554883EC40", "41544883EC40", "41544883EC40", "40554883EC40" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? "" : "it has no target pointer";
                    } },
                { { .binding = "EyeTrackingService::UpdateEyeTracking",
                      .function = address(REL::RelocationID(1217611, 2219241)),
                      .prologues = { "488BC455488DA8E8F8FFFF", "488BC455488DA8F8F8FFFF", "488BC455488DA8F8F8FFFF", "488BC455488DA8E8F8FFFF" },
                      .shape = re::WatchShape::FloatInts },
                    [](const Call& c) -> std::string {
                        return c.floats[0] >= 0.0F && c.floats[0] < 10.0F ? "" : std::format("its time is {}", c.floats[0]);
                    } },
                { { .binding = "TESAudio::LockAcousticSpace",
                      .function = address(REL::RelocationID(1008936, 2226937)),
                      .prologues = { "40534883EC20", "41564883EC20", "41564883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.args[0], "its argument");
                    } },
                { { .binding = "EyeTrackingService::TrackTargetFor",
                      .function = address(REL::RelocationID(1137752, 2219240)),
                      .prologues = { "40534883EC30", "41564883EC30", "41564883EC30", "40534883EC30" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return c.floats[0] >= 0.0F && c.floats[0] < 3600.0F ? "" : std::format("its time is {}", c.floats[0]);
                    } },
                { { .binding = "ActorState::DoSetMoveMode",
                      .function = address(REL::RelocationID(196994, 2231463)),
                      .prologues = { "81610800C0FFFF", "81610800C0FFFF", "81610800C0FFFF", "8161080080FFFF" } },
                    [](const Call& c) -> std::string {
                        return isBool(c.result, "its answer");
                    } },
                { { .binding = "Actor::CheckShouldHelp",
                      .function = address(REL::RelocationID(435500, 2232218)),
                      .prologues = { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "FirstPersonState::GetGeometryOffset",
                      .function = address(REL::RelocationID(1344794, 2248270)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "FirstPersonState"), isPoint(c, 1) });
                    } },
                { { .binding = "NavMeshObstacleCoverManager::GetObstacleCoverData",
                      .function = address(REL::RelocationID(834246, 2196123)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "NavMeshObstacleCoverManager"), c.result ? answersClass(c, "BSNavmeshObstacleCoverData") : "" });
                    } },
                { { .binding = "BSCubeMapCamera::AddCubeMapScene",
                      .function = address(REL::VariantID(1420188, 2213983, 0x7D4C40)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BSCubeMapCamera"), c.args[1] ? "" : "it has no object" });
                    } },
                { { .binding = "VirtualMachine::AttemptFunctionCall",
                      .function = address(REL::RelocationID(1500402, 2315231)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), c.args[1] ? "" : "it has no stack", isBool(c.args[3], "its last argument") });
                    } },
                { { .binding = "VirtualMachine::ProcessMessageQueue",
                      .function = address(REL::RelocationID(412932, 2315237)),
                      .prologues = { "48895C2420", "48895C2408", "48895C2408", "48895C2420" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c),
                            c.floats[0] >= 0.0F && c.floats[0] < 1000.0F ? "" : std::format("its budget is {}", c.floats[0]),
                            *arg<std::uint32_t>(c, 2) < 1000000 ? "" : "its count isn't one" });
                    } },
                { { .binding = "VirtualMachine::ProcessResetQueue",
                      .function = address(REL::RelocationID(188657, 2315236)),
                      .prologues = { "4053574154", "488BC45556", "488BC45556", "4053574154" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isMachine(c), c.floats[0] >= 0.0F && c.floats[0] < 1000.0F ? "" : std::format("its budget is {}", c.floats[0]) });
                    } },
            };
        }

        std::vector<std::unique_ptr<Judged>>& judgedCalls()
        {
            static std::vector<std::unique_ptr<Judged>> judged;
            return judged;
        }

        /**
         * Writes the watches, once a session, and has each judge its first calls while they run.
         */
        std::vector<Watched>& watchAll(const bool a_atLoad)
        {
            static auto bindings = watchedBindings();
            auto& judged = judgedCalls();
            if (!judged.empty()) {
                return bindings;
            }
            for (const auto& binding : bindings) {
                auto& own = *judged.emplace_back(std::make_unique<Judged>());
                auto& watch = re::installWatch(binding.spec, a_atLoad);
                if (!watch.written()) {
                    continue;
                }
                watch.setAfter([&own, why = binding.why](const Call& a_call) {
                    if (own.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                        return;
                    }
                    const auto wrong = why(a_call);
                    const std::scoped_lock lock(own.lock);
                    if (wrong == BLANK) {
                        ++own.blank;
                    } else if (wrong.empty()) {
                        ++own.held;
                    } else if (own.wrong.empty()) {
                        own.wrong = wrong;
                    }
                });
            }
            return bindings;
        }

        Step watch(Context& ctx)
        {
            const auto& bindings = watchAll(false);
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::uint32_t seen = 0;
            std::string wrong;
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                const auto& installed = re::installWatch(bindings[i].spec);
                const std::string name(bindings[i].spec.binding);
                if (!installed.written()) {
                    ctx.note(name, "no hook: " + installed.failure());
                    continue;
                }
                auto& judged = *judgedCalls()[i];
                const std::scoped_lock lock(judged.lock);
                ctx.note(name, callsNote(installed.calls(), judged.held, judged.blank));
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} bindings seen, each called as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R24", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's bindings that no other probe calls, since the game started, each judged by its arguments while it ran: run it "
                           "after the scenes that make them",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
