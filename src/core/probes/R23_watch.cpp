// Round 23 (r23), the rest seen: bindings of the actors, their combat, the player, movies and saves that the other R23 probes
// don't call. Their watches are written at plugin load, so they see the engine's own calls while the session loads and the
// other probes play their scenes.

#include <algorithm>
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

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r23_watch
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

        /**
         * Whether an argument is a form the game has loaded.
         */
        std::string isObject(const Call& a_call, const std::size_t a_index)
        {
            const auto* form = arg<RE::TESForm>(a_call, a_index);
            const auto name = className(form);
            return form && name != "?" && RE::TESForm::GetFormByID(form->GetFormID()) == form ? "" : std::format("argument {} is a {}, not a loaded form", a_index, name);
        }

        std::string is(const Call& a_call, const std::size_t a_index, const void* a_want, const std::string_view a_what)
        {
            return arg<void>(a_call, a_index) == a_want ? "" : std::format("argument {} isn't {}", a_index, a_what);
        }

        std::string isPlayer(const Call& a_call)
        {
            return is(a_call, 0, RE::PlayerCharacter::GetSingleton(), "the player");
        }

        std::string isQueue(const Call& a_call)
        {
            return is(a_call, 0, RE::TaskQueueInterface::GetSingleton(), "the task queue");
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string isNumber(const Call& a_call, const std::size_t a_index)
        {
            return std::isfinite(a_call.floats[a_index]) ? "" : std::format("float {} isn't a number", a_index);
        }

        std::string isPoint(const Call& a_call, const std::size_t a_index)
        {
            const auto* point = arg<RE::NiPoint3>(a_call, a_index);
            return point && std::isfinite(point->x) && std::abs(point->x) < 1.0e7F && std::abs(point->z) < 1.0e7F ? "" : std::format("argument {} is no place", a_index);
        }

        /**
         * Whether the process of the call is that of the actor it is given.
         */
        std::string ownsProcess(const Call& a_call)
        {
            const auto wrong = isReference(a_call, 1);
            return !wrong.empty() ? wrong : arg<RE::Actor>(a_call, 1)->currentProcess == arg<RE::AIProcess>(a_call, 0) ? "" : "it isn't the actor's own process";
        }

        /**
         * Whether the controller of the call is the one its actor has.
         */
        std::string ownsController(const Call& a_call)
        {
            const auto* controller = arg<RE::CombatController>(a_call, 0);
            const auto actor = controller->actor.get();
            return actor && actor->combatController == controller ? "" : "it isn't its actor's controller";
        }

        /**
         * Whether an argument is a group the combat manager has at the group's own place.
         */
        std::string isGroup(const Call& a_call, const std::size_t a_index)
        {
            const auto* group = arg<RE::CombatGroup>(a_call, a_index);
            const auto& groups = RE::CombatManager::GetSingleton()->groups;
            // size() is how many places are filled, and there are empty ones between them
            return group && group->index < groups.capacity() && groups[static_cast<std::uint16_t>(group->index)] == group
                       ? ""
                       : std::format("argument {} is no group of the manager's", a_index);
        }

        /**
         * Whether an argument is one of the manager's groups, told by its address alone.
         */
        bool isHeld(const Call& a_call, const std::size_t a_index)
        {
            const auto& groups = RE::CombatManager::GetSingleton()->groups;
            const auto* group = arg<RE::CombatGroup>(a_call, a_index);
            return group && std::ranges::any_of(groups, [&](const auto& a_held) {
                return a_held == group;
            });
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

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "ValueModifierEffect::ModifyActorValue",
                      .function = address(REL::RelocationID(703726, 2226901)),
                      .shape = re::WatchShape::ThisIntFloat,
                      .sites = callsOf(address(REL::RelocationID(703726, 2226901))) },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Effect"), isReference(c, 1), isNumber(c, 0), c.args[3] ? isClass(c, 3, "ActorValueInfo") : "" });
                    } },
                { { .binding = "JetpackEffect::JetpackStop",
                      .function = address(REL::RelocationID(446875, 2226250)),
                      .prologues = { "48895C2420", "48895C2418", "48895C2418", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return isClass(c, 0, "JetpackEffect");
                    } },
                { { .binding = "AIProcess::FadeUpdate",
                      .function = address(REL::RelocationID(175926, 2231941)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" },
                      .shape = re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        return first({ ownsProcess(c), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::StartCombatFleePackage",
                      .function = address(REL::RelocationID(1566641, 2231841)),
                      .prologues = { "405556574881EC50010000", "405556574881EC50010000", "405556574881EC50010000", "405556574881EC50010000" } },
                    [](const Call& c) -> std::string {
                        return first({ ownsProcess(c), c.args[2] ? isReference(c, 2) : "" });
                    } },
                { { .binding = "AIProcess::ProcessFlee",
                      .function = address(REL::RelocationID(1250668, 2231594)),
                      .prologues = { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" } },
                    [](const Call& c) -> std::string {
                        return ownsProcess(c);
                    } },
                { { .binding = "AIProcess::UpdateMissedPackages",
                      .function = address(REL::RelocationID(415459, 2231535)),
                      .prologues = { "4488442418", "4488442418", "4488442418", "4488442418" } },
                    [](const Call& c) -> std::string {
                        return first({ ownsProcess(c), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "Actor::ChangeGunState",
                      .function = address(REL::RelocationID(777817, 2231179)),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), (c.args[1] & 0xFFFFFFFF) <= 8 ? "" : "its state is none", isBool(c.result, "its answer") });
                    } },
                { { .binding = "Actor::UpdateLowMovement",
                      .function = address(REL::RelocationID(404578, 2229754)),
                      .prologues = { "48895C2420", "4889742420", "4889742420", "48895C2420" },
                      .shape = re::WatchShape::ThisFloatInts },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.floats[0] >= 0.0F && c.floats[0] < 1.0e7F ? "" : "its time is none" });
                    } },
                { { .binding = "Actor::CleanUpOtherMobileObjects",
                      .function = address(REL::RelocationID(1367388, 2229994)),
                      .prologues = { "405356574883EC20", "405356574883EC20", "405356574883EC20", "405356574883EC20" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Actor::DoReset3D",
                      .function = address(REL::RelocationID(1063535, 2230341)),
                      .prologues = { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0),
                            isBool(c.args[1], "its second argument"),
                            (c.args[2] & 0xFFFFFFFF) < 0x10000 && (c.args[3] & 0xFFFFFFFF) < 0x10000 ? "" : "its flags are none of RESET_3D_FLAGS" });
                    } },
                { { .binding = "Actor::InitializeChairBedQuickPosition",
                      .function = address(REL::RelocationID(916591, 2229727)),
                      .prologues = { "40555657488DAC2450FFFFFF", "40555657488D6C24C0", "40555657488D6C24C0", "40555657488DAC2450FFFFFF" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "Actor::AddCrimeTrackingFactionCrimeGold",
                      .function = address(REL::RelocationID(893081, 2230103)),
                      .sites = callsOf(address(REL::RelocationID(893081, 2230103))) },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[1] ? "" : "it has no crime" });
                    } },
                { { .binding = "Actor::StartGreetingPlayer",
                      .function = address(REL::RelocationID(993108, 2229774)),
                      .prologues = { "4055574154", "405556574155", "405556574155", "4055574154" } },
                    [](const Call& c) -> std::string {
                        return first(
                            { isReference(c, 0), c.args[1] ? isClass(c, 1, "TESTopicInfo") : "", isBool(c.args[2], "its third argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "Actor::CheckLimbExplodeOrDismember",
                      .function = address(REL::RelocationID(568068, 2230574)),
                      .prologues = { "4C8BDC49895B18", "488BC44C894820", "488BC44C894820", "4C8BDC49895B18" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0),
                            c.args[1] ? "" : "it has no body part",
                            isBool(*arg<std::uint8_t>(c, 5), "whether it blows off"),
                            isBool(*arg<std::uint8_t>(c, 6), "whether it is cut off") });
                    } },
                { { .binding = "Items::CreateInstanceDataForReference",
                      .function = address(REL::RelocationID(67834, 2189243)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.args[2], "its third argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSSaveLoadManager::Autosave",
                      .function = address(REL::VariantID(1280471, 2228043, 0xD379A0)),
                      .prologues = { "40534881EC40010000", "40534881EC40010000", "40534881EC40010000", "40534881EC60010000" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::BGSSaveLoadManager::GetSingleton(), "the save manager");
                    } },
                { { .binding = "BGSSaveLoadUtilities::CompressBuffer",
                      .function = address(REL::RelocationID(104318, 2228204)),
                      .prologues = { "488BC448896810", "488BC448896810", "488BC448896810", "488BC448896810" } },
                    [](const Call& c) -> std::string {
                        // a source under 32 bytes is never compressed, and may be nothing
                        constexpr std::uint32_t SMALLEST = 32;
                        const auto size = static_cast<std::uint32_t>(c.args[1]);
                        return first({ (c.args[0] && c.args[2]) || (size < SMALLEST && static_cast<std::uint32_t>(c.result) == 0) ? "" : "it has no buffer",
                            static_cast<std::uint32_t>(c.result) <= static_cast<std::uint32_t>(c.args[1]) ? "" : "its answer is above the source's size" });
                    } },
                { { .binding = "TESQuest::FindLocForAlias",
                      .function = address(REL::RelocationID(853625, 2207806)),
                      .prologues = { "488BC448894808", "488BC448895010", "488BC448895010", "488BC448894808" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESQuest"), isClass(c, 1, "BGSLocAlias"), c.result ? answersClass(c, "BGSLocation") : "" });
                    } },
                { { .binding = "CombatController::RemoveTarget",
                      .function = address(REL::RelocationID(1222982, 2216393)),
                      .prologues = { "488B49404885C9", "488B49404885C9", "488B49404885C9", "488B49404885C9" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 1);
                    } },
                { { .binding = "CombatController::ChangeStance",
                      .function = address(REL::RelocationID(259641, 2216409)),
                      .sites = callsOf(address(REL::RelocationID(259641, 2216409))) },
                    [](const Call& c) -> std::string {
                        return (c.args[1] & 0xFFFFFFFF) <= 8 ? "" : "its stance is none";
                    } },
                { { .binding = "CombatController::ShutdownCombat",
                      .function = address(REL::RelocationID(823889, 2216421)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return ownsController(c);
                    } },
                { { .binding = "CombatController::AddAimController",
                      .function = address(REL::RelocationID(1076066, 2216423)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return endsIn(c, 1, "Controller");
                    } },
                { { .binding = "CombatController::AddTargetSelector",
                      .function = address(REL::RelocationID(1537826, 2216404)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? "" : "it has no selector";
                    } },
                { { .binding = "CombatController::AddViewController",
                      .function = address(REL::RelocationID(1138755, 2216433)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? "" : "it has no controller";
                    } },
                { { .binding = "CombatController::AddCombatObject",
                      .function = address(REL::RelocationID(1415304, 2216442)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? "" : "it has no object";
                    } },
                { { .binding = "CombatController::CheckLOS (209471)",
                      .function = address(REL::RelocationID(209471, 2216431)),
                      .prologues = { "4C8BDC49895B10", "48895C2410", "48895C2410", "4C8BDC49895B10" } },
                    [](const Call& c) -> std::string {
                        return first({ ownsController(c), isPoint(c, 2), isBool(c.result, "its answer") });
                    } },
                { { .binding = "CombatController::CheckLOS (1166354)",
                      .function = address(REL::RelocationID(1166354, 2216432)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ ownsController(c), isPoint(c, 2), isPoint(c, 3), isBool(c.result, "its answer") });
                    } },
                { { .binding = "CombatController::ForceUpdateCombatArea",
                      .function = address(REL::RelocationID(1031640, 2216437)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return ownsController(c);
                    } },
                { { .binding = "CombatGroup::RemoveTarget",
                      .function = address(REL::RelocationID(109011, 2238106)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? isReference(c, 1) : "";
                    } },
                { { .binding = "CombatGroup::RemoveMember",
                      .function = address(REL::RelocationID(357973, 2238115)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return c.args[1] ? isReference(c, 1) : "";
                    } },
                { { .binding = "CombatGroup::NotifyMemberKilled",
                      .function = address(REL::RelocationID(792685, 2238155)),
                      .prologues = { "4C89442418", "48895C2410", "48895C2410", "4C89442418" } },
                    [](const Call& c) -> std::string {
                        return first({ isGroup(c, 0), isReference(c, 1), c.args[2] ? isReference(c, 2) : "" });
                    } },
                { { .binding = "CombatGroup::StartSearch",
                      .function = address(REL::RelocationID(760732, 2238189)),
                      .prologues = { "488BC45553", "488BC45356", "488BC45356", "488BC45553" } },
                    [](const Call& c) -> std::string {
                        return isGroup(c, 0);
                    } },
                { { .binding = "CombatGroup::ClearSearch",
                      .function = address(REL::RelocationID(1259041, 2238193)),
                      .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return c.args[0] ? "" : "it has no group";
                    } },
                { { .binding = "CombatGroup::MergeGroups",
                      .function = address(REL::RelocationID(368801, 2238126)),
                      .prologues = { "405553574154", "4055535657", "4055535657", "405553574154" } },
                    [](const Call& c) -> std::string {
                        // the group that was emptied is gone by now, and its memory perhaps too
                        const bool isMerged = static_cast<std::uint8_t>(c.result) != 0;
                        const auto held = (isHeld(c, 0) ? 1 : 0) + (isHeld(c, 1) ? 1 : 0);
                        return first({ held >= (isMerged ? 1 : 2) ? "" : "the manager doesn't have its groups", isBool(c.result, "its answer") });
                    } },
                { { .binding = "CombatManager::AddMemberToGroup",
                      .function = address(REL::RelocationID(1138371, 2240003)),
                      .prologues = { "48896C2410", "48896C2410", "48896C2410", "48896C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::CombatManager::GetSingleton(), "the combat manager"), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "CombatManager::StopCombatWithActor",
                      .function = address(REL::RelocationID(88230, 2240002)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::CombatManager::GetSingleton(), "the combat manager"), isReference(c, 1) });
                    } },
                { { .binding = "CombatManager::SplitPlayerCombatGroup",
                      .function = address(REL::RelocationID(1164599, 2240030)),
                      .prologues = { "4053564156", "4053564156", "4053564156", "4053564156" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::CombatManager::GetSingleton(), "the combat manager"), isReference(c, 1) });
                    } },
                { { .binding = "ExtraAnimGraphPreload::ReloadWeaponGraph",
                      .function = address(REL::RelocationID(393711, 2191467)),
                      .prologues = { "40555357488BEC", "4C8BDC49895B10", "4C8BDC49895B10", "40555357488BEC" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "ExtraAnimGraphPreload"), isReference(c, 1) });
                    } },
                { { .binding = "TESActorBaseData::CalcTemplateForRef",
                      .function = address(REL::RelocationID(382446, 2192884)),
                      .prologues = { "4488442418", "4488442418", "4488442418", "4488442418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "TESLeveledList::FreeLeveledList",
                      .function = address(REL::RelocationID(645214, 2193257)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return arg<RE::TESLeveledList>(c, 0)->baseListCount == 0 ? "" : "the list still has entries";
                    } },
                { { .binding = "MoviePlayer::Play",
                      .function = address(REL::RelocationID(1044086, 2300558)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::MoviePlayer::GetSingleton(), "the movie player"), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "MoviePlayer::PlayBackground",
                      .function = address(REL::RelocationID(59594, 2300559)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ is(c, 0, RE::MoviePlayer::GetSingleton(), "the movie player"), c.args[1] ? "" : "it has no settings" });
                    } },
                { { .binding = "MoviePlayer::Update",
                      .function = address(REL::VariantID(830178, 2300560, 0x250E1F0)),
                      .prologues = { "48895C2418", "405355564883EC20", "405355564883EC20", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::MoviePlayer::GetSingleton(), "the movie player");
                    } },
                { { .binding = "MoviePlayer::Stop",
                      .function = address(REL::RelocationID(1082359, 2300561)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return is(c, 0, RE::MoviePlayer::GetSingleton(), "the movie player");
                    } },
                { { .binding = "PlayerCharacter::FastTravel",
                      .function = address(REL::VariantID(746423, 2232917, 0xF05A20)),
                      .prologues = { "405556574156", "4C89442418", "4C89442418", "405556574156" } },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), isReference(c, 1), c.args[2] ? "" : "it has no target" });
                    } },
                { { .binding = "PlayerCharacter::AttemptYield",
                      .function = address(REL::RelocationID(1311362, 2233093)),
                      .prologues = { "8854241048894C2408", "8854241048894C2408", "8854241048894C2408", "8854241048894C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "PlayerCharacter::WakeUp",
                      .function = address(REL::RelocationID(1551767, 2232890)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return isPlayer(c);
                    } },
                { { .binding = "PlayerCharacter::ShowShield",
                      .function = address(REL::VariantID(1416942, 2232893, 0xF02B00)),
                      .prologues = { "48896C2418", "48896C2418", "48896C2418", "48896C2418" } },
                    [](const Call& c) -> std::string {
                        return isPlayer(c);
                    } },
                { { .binding = "PlayerCharacter::HideShield",
                      .function = address(REL::VariantID(380570, 2232892, 0xF02980)),
                      .prologues = { "40574883EC20", "40574883EC20", "40574883EC20", "40574883EC20" } },
                    [](const Call& c) -> std::string {
                        return isPlayer(c);
                    } },
                { { .binding = "PlayerCharacter::SetTintingData",
                      .function = address(REL::RelocationID(802946, 2233185)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                      .shape = re::WatchShape::ThisIntFloat },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), c.floats[0] >= 0.0F && c.floats[0] <= 1.0F ? "" : "its value isn't 0 to 1" });
                    } },
                { { .binding = "PlayerCharacter::AddQuestStageItem",
                      .function = address(REL::RelocationID(272757, 2232994)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), c.args[1] ? "" : "it has no entry" });
                    } },
                { { .binding = "PlayerCharacter::OnQuestCompleted",
                      .function = address(REL::RelocationID(431359, 2232995)),
                      .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), isClass(c, 1, "TESQuest") });
                    } },
                { { .binding = "PlayerCharacter::AddRepeatableSpeechChallengeTopicInfo",
                      .function = address(REL::RelocationID(685352, 2233178)),
                      .sites = callsOf(address(REL::RelocationID(685352, 2233178))) },
                    [](const Call& c) -> std::string {
                        return first({ isPlayer(c), isClass(c, 1, "TESTopicInfo") });
                    } },
                { { .binding = "PowerArmor::SwitchFromPowerArmorStart",
                      .function = address(REL::RelocationID(550299, 2219450)),
                      .prologues = { "488BC45553", "488BC45553", "488BC45553", "405556488D6C24B8" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "PowerArmor::HandleItemTransfer",
                      .function = address(REL::RelocationID(1525458, 2219433)),
                      .prologues = { "4488442418", "488BC444884018", "488BC444884018", "4488442418" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isObject(c, 1), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "TaskQueueInterface::QueueActorGreetPlayer",
                      .function = address(REL::RelocationID(1509889, 2229206)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isQueue(c), isReference(c, 1), c.args[2] ? isClass(c, 2, "TESTopicInfo") : "" });
                    } },
                { { .binding = "TaskQueueInterface::QueueSyncPowerArmorFurnitureVisuals",
                      .function = address(REL::RelocationID(1437924, 2229293)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isQueue(c), isReference(c, 1), isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "TaskQueueInterface::QueueReplaceHeadPart",
                      .function = address(REL::RelocationID(384624, 2229301)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isQueue(c), c.args[2] ? isClass(c, 2, "BGSHeadPart") : "", c.args[3] ? isClass(c, 3, "BGSHeadPart") : "" });
                    } },
                { { .binding = "TaskQueueInterface::QueueNodeAttach",
                      .function = address(REL::RelocationID(492756, 2229188)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isQueue(c), endsIn(c, 2, "Node"), isBool(c.args[3], "its fourth argument") });
                    } },
                { { .binding = "TESNPC::FreeTintingData",
                      .function = address(REL::RelocationID(1264833, 2207492)),
                      .prologues = { "48895C2410", "48895C2418", "48895C2418", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESNPC"), isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "TESNPC::SetFaceDetails",
                      .function = address(REL::RelocationID(1533486, 2207429)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESNPC"), c.args[1] ? isClass(c, 1, "BGSTextureSet") : "" });
                    } },
                { { .binding = "TESTopicInfo::RunResult",
                      .function = address(REL::RelocationID(935523, 2208465)),
                      .prologues = { "44884C2420", "44884C2420", "44884C2420", "44884C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESTopicInfo"),
                            (c.args[1] & 0xFFFFFFFF) <= 1 ? "" : "its moment is neither begin nor end",
                            c.result ? answersClass(c, "BGSScene") : "" });
                    } },
                { { .binding = "TESObjectLIGH::Update",
                      .function = address(REL::RelocationID(1022957, 2198261)),
                      .prologues = { "4C8BDC49895B08", "488BC448895808", "488BC448895808", "4C8BDC49895B08" },
                      .shape = re::WatchShape::ThreeIntsFloat },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESObjectLIGH"),
                            c.args[1] ? "" : "it has no light",
                            isReference(c, 2),
                            c.floats[0] >= 0.0F && c.floats[0] < 10.0F ? "" : "its time isn't a frame's" });
                    } },
                { { .binding = "TESObjectREFR::Set3DVerySimple",
                      .function = address(REL::RelocationID(678342, 2201057)),
                      .prologues = { "48895C2418", "48895C2420", "48895C2420", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return isReference(c, 0);
                    } },
                { { .binding = "TESObjectREFR::SetSequencePosition",
                      .function = address(REL::RelocationID(854236, 2200766)),
                      .prologues = { "405541544155", "405541544155", "405541544155", "405541544155" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[1] ? endsIn(c, 1, "ControllerManager") : "", isBool(c.result, "its answer") });
                    } },
                { { .binding = "BGSAnimationSystemUtils::RunActionOnActorGetFile",
                      .function = address(REL::RelocationID(1073018, 2236389)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[1] ? "" : "it has no action", isBool(c.result, "its answer") });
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
                    if (wrong.empty()) {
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
                ctx.note(name, std::format("{} calls", installed.calls()));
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

    REBENCH_PROBE("R23", "watch-calls", Safety::Mutating,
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
