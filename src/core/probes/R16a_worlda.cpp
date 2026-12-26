// r16a worlda: the actor's pathing and combat answers, the unequip and inventory-removal steps, the tint fill, a quest
// start's alias search and reservation, alias links, a dialogue branch's removal, the scene restarts and inherited
// phases, the cell grid and the patrol points: each judged by the engine's own calls, its values or a tested binding.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_worlda
{
    namespace
    {
        using namespace d_common;

        template <class ID>
        std::uintptr_t addressOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        // a toolbox without items, scripts or respawn (every runtime has it)
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // the workshop settler (d_common::placeSettler's)
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 300;

        /**
         * A reference of a_base of the probe's own, a_ahead units in front of the player and a_side to its right; an empty
         * handle when none was placed.
         */
        RE::ObjectRefHandle placeAt(Context& ctx, const RE::TESFormID a_base, const float a_ahead, const float a_side)
        {
            auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!base || !player) {
                return {};
            }
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            const auto handle = f4cf::game::placeInWorld(*base, position, heading + 3.14159265f);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void removeRef(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        RE::TESObjectREFR* refOf(const RE::ObjectRefHandle& a_handle)
        {
            const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            return reference.get();
        }

        RE::Actor* actorOf(const RE::ObjectRefHandle& a_handle)
        {
            auto* reference = refOf(a_handle);
            return reference ? reference->As<RE::Actor>() : nullptr;
        }

        /**
         * Whether a placed actor has its AI and its 3D, which the actor functions here need.
         */
        bool ready(RE::Actor* a_actor)
        {
            return a_actor && a_actor->currentProcess && a_actor->currentProcess->middleHigh && a_actor->Get3D();
        }

        std::uint64_t asArg(const void* a_pointer)
        {
            return reinterpret_cast<std::uint64_t>(a_pointer);
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : std::string("none");
        }

        // ---------------------------------------------------------------- watches

        re::WatchSpec traversalSpec()
        {
            return { .binding = "Actor::GetTraversalFlags",
                .function = addressOf(REL::RelocationID(1033871, 2229613)),
                .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } };
        }

        re::WatchSpec strafeSpec()
        {
            return { .binding = "Actor::DoesStrafe",
                .function = addressOf(REL::RelocationID(1486751, 2229608)),
                .prologues = { "4883EC28488D442430", "4883EC28488D442430", "4883EC28488D442430", "4883EC28488D442430" } };
        }

        re::WatchSpec hasActionSpec()
        {
            return { .binding = "TESIdleManager::HasAction",
                .function = addressOf(REL::RelocationID(574403, 2207277)),
                .prologues = { "48895C2418", "48895C2410", "48895C2410", "48895C2418" } };
        }

        /**
         * Actor::RemoveActorWornItem: rcx the actor, rdx the item's handle by address, r8 an int, r9 the stack index.
         */
        re::WatchSpec wornSpec()
        {
            return { .binding = "Actor::RemoveActorWornItem",
                .function = addressOf(REL::VariantID(1275286, 2230483, 0xE11E00)),
                .prologues = { "4489442418", "4489442418", "4489442418", "4489442418" } };
        }

        /**
         * BGSInventoryInterface::HandleItemRemoval: rcx the interface, rdx the owner's handle by address, r8 the removed
         * index, r9 the list's size after the removal.
         */
        re::WatchSpec removalSpec()
        {
            return { .binding = "BGSInventoryInterface::HandleItemRemoval",
                .function = addressOf(REL::RelocationID(199722, 2194034)),
                .prologues = { "48895C2418", "48895C2408", "48895C2408", "48895C2418" } };
        }

        re::WatchSpec reserveSpec()
        {
            return { .binding = "TESQuest::ReserveAliasedForms",
                .function = addressOf(REL::RelocationID(974259, 2207805)),
                .prologues = { "8854241057", "8854241056", "8854241056", "8854241057" } };
        }

        // The next three are R14/save-quest-load's specs, word for word: the same binding name shares its hook.

        re::WatchSpec finishedLoadingSpec()
        {
            return { .binding = "TESQuest::FinishedLoadingQuestReferences",
                .function = addressOf(REL::VariantID(811172, 2207833, 0x5C9420)),
                .prologues = { "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08" } };
        }

        /**
         * TESQuest::FindRefsForAlias: rcx the quest, rdx the result's place (a member's class result), r8 the alias.
         */
        re::WatchSpec findRefsSpec()
        {
            return { .binding = "TESQuest::FindRefsForAlias",
                .function = addressOf(REL::RelocationID(771548, 2207851)),
                .prologues = { "488BC44C894820", "4C8BDC4D894B20", "4C8BDC4D894B20", "488BC44C894820" } };
        }

        /**
         * BGSBaseAlias::LinkToAlias opens with `test rdx, rdx; je`, so its calls are watched (R14's site list).
         */
        re::WatchSpec linkToAliasSpec()
        {
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ {
                { 0x5d9066, 0x5df676, 0x5e417c, 0x5e41c9, 0x5e47ac, 0x5e47f9, 0x5e7cf6, 0x5e7f06 },
                { 0x619886, 0x620d56 },
                { 0x66d556, 0x674a16 },
                { 0x5c3b26, 0x5ca146, 0x5cec4c, 0x5cec99, 0x5cf1dc, 0x5cf229, 0x5d27e6, 0x5d2946 },
            } };
            std::vector<std::uintptr_t> sites;
            for (const auto rva : SITES[re::runtimeIndex()]) {
                sites.push_back(REL::Module::get().base() + rva);
            }
            return { .binding = "BGSBaseAlias::LinkToAlias", .function = addressOf(REL::RelocationID(720914, 2207994)), .sites = sites };
        }

        re::WatchSpec updateLinkedSpec()
        {
            return { .binding = "BGSBaseAlias::UpdateLinkedAliases",
                .function = addressOf(REL::RelocationID(429977, 2208042)),
                .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        re::WatchSpec restartAliasSpec()
        {
            return { .binding = "BGSScene::RestartActiveActionForAlias",
                .function = addressOf(REL::RelocationID(537704, 2206848)),
                .prologues = { "4055574156", "4055574157", "4055574157", "4055574156" } };
        }

        // R15/fnb-scene-steps' spec, word for word (one shared hook)
        re::WatchSpec onActorsSpec()
        {
            return { .binding = "BGSScene::AddorRemoveSceneOnActors",
                .function = addressOf(REL::RelocationID(314420, 2206880)),
                .prologues = { "48895C2408", "48896C2418", "48896C2418", "48895C2408" } };
        }

        re::WatchSpec inheritSpec()
        {
            return { .binding = "BGSScene::CopyInheritedPhasesAndActions",
                .function = addressOf(REL::RelocationID(1106085, 2206829)),
                .prologues = { "40534883EC40", "4C8BDC4155", "4C8BDC4155", "40534883EC40" } };
        }

        re::WatchSpec patrolUseSpec()
        {
            return { .binding = "ExtraDataList::GetPatrolRefCanBeUsedBy",
                .function = addressOf(REL::RelocationID(17487, 2190441)),
                .prologues = { "48895C2410", "48895C2408", "48895C2408", "48895C2410" } };
        }

        re::WatchSpec patrolSetSpec()
        {
            return { .binding = "PatrolActorPackageData::SetCurrentReference",
                .function = addressOf(REL::RelocationID(1172305, 2235058)),
                .prologues = { "48895C2410", "4055564883EC38", "4055564883EC38", "48895C2410" } };
        }

        /**
         * Whether a watch kept a call with argument a_index equal to a_value.
         */
        bool sawArg(const re::Watch& a_watch, const std::size_t a_index, const std::uint64_t a_value)
        {
            const auto calls = a_watch.recent();
            return std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[a_index] == a_value;
            });
        }

        // ---------------------------------------------------------------- worlda-cell-grid

        /**
         * GetDataXandY on the player's exterior cell against the grid the player's position falls in (4096 units a cell)
         * and against the cell's exterior data.
         */
        Step cellGridStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            if (!cell) {
                return Step::fail("the player has no cell");
            }
            if (cell->IsInterior()) {
                return Step::fail("the player's cell is an interior though the need `exterior` held");
            }
            std::int32_t x = -0x7FFF;
            std::int32_t y = -0x7FFF;
            cell->GetDataXandY(x, y);
            const auto& at = player->data.location;
            const auto gridOf = [](const float a_coordinate, const float a_nudge) {
                return static_cast<std::int32_t>(std::floor((a_coordinate + a_nudge) / 4096.0f));
            };
            // a player on a cell's border may still be in the cell next to it
            const bool xFits = x == gridOf(at.x, 0.0f) || x == gridOf(at.x, -2.0f) || x == gridOf(at.x, 2.0f);
            const bool yFits = y == gridOf(at.y, 0.0f) || y == gridOf(at.y, -2.0f) || y == gridOf(at.y, 2.0f);
            const auto* coordinates = cell->GetCoordinates();
            ctx.note("cell",
                std::format("{:08X}: GetDataXandY {}, {}; the position {:.0f}, {:.0f} is in {}, {}; the exterior data {}",
                    cell->GetFormID(),
                    x,
                    y,
                    at.x,
                    at.y,
                    gridOf(at.x, 0.0f),
                    gridOf(at.y, 0.0f),
                    coordinates ? std::format("{}, {}", coordinates->cellX, coordinates->cellY) : std::string("none")));
            if (!xFits || !yFits) {
                return Step::fail(std::format("GetDataXandY gives {}, {} for a player at {:.0f}, {:.0f}", x, y, at.x, at.y));
            }
            if (coordinates && (coordinates->cellX != x || coordinates->cellY != y)) {
                return Step::fail("GetDataXandY disagrees with the cell's exterior data");
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------- worlda-actor-path

        /**
         * The traversal flags the actor's race and state give (BSPathingActorAttributes::TRAVERSAL_TYPE): walks (race
         * flag bit 8), swims (the tested IsAllowedToSwim), flies (race flag bit 7), floats (DoesFloat), large (race
         * flags2 bit 11).
         */
        std::uint8_t expectedTraversal(RE::Actor& a_actor)
        {
            const auto* race = a_actor.race;
            if (!race) {
                return 0xFF;
            }
            const auto flags = static_cast<std::uint32_t>(race->data.flags);
            std::uint32_t traversal = 0;
            traversal |= ((flags >> 8) & 1) ? 0x01u : 0u;
            traversal |= a_actor.IsAllowedToSwim() ? 0x02u : 0u;
            traversal |= ((flags >> 7) & 1) ? 0x04u : 0u;
            traversal |= a_actor.DoesFloat() ? 0x08u : 0u;
            traversal |= ((race->data.flags2 >> 11) & 1) ? 0x10u : 0u;
            return static_cast<std::uint8_t>(traversal);
        }

        /**
         * GetTraversalFlags against the race's bits, as they are and with each of the three race bits flipped for one call
         * (put back at once).
         */
        std::string traversalChecks(Context& ctx, RE::Actor& a_actor, const char* a_who)
        {
            auto* race = a_actor.race;
            if (!race) {
                return std::format(" the {} has no race", a_who);
            }
            std::string bad;
            const auto now = a_actor.GetTraversalFlags();
            const auto want = expectedTraversal(a_actor);
            ctx.note(std::format("{} traversal", a_who), std::format("{:#x}, the race and state give {:#x}", now, want));
            if (now != want) {
                bad += std::format(" the {}'s GetTraversalFlags {:#x} isn't {:#x}", a_who, now, want);
            }

            struct Flip
            {
                std::uint32_t* field;
                std::uint32_t bit;
                std::uint8_t traversal;
                const char* what;
            };

            auto* flags = reinterpret_cast<std::uint32_t*>(&race->data.flags);
            const Flip flips[] = { { flags, 1u << 8, 0x01, "walks" }, { flags, 1u << 7, 0x04, "flies" }, { &race->data.flags2, 1u << 11, 0x10, "large" } };
            for (const auto& flip : flips) {
                *flip.field ^= flip.bit;
                const auto flipped = a_actor.GetTraversalFlags();
                const auto flippedWant = expectedTraversal(a_actor);
                *flip.field ^= flip.bit;
                if (flipped != flippedWant || ((flipped ^ now) & flip.traversal) == 0) {
                    bad += std::format(" with the race's '{}' bit flipped the {} gives {:#x}, want {:#x}", flip.what, a_who, flipped, flippedWant);
                }
            }
            return bad;
        }

        /**
         * BuildRequestForAnalysisOnly fills a request of the probe's own: the engine's ActorMover::BuildRequest stores
         * the actor's GetTraversalFlags in it (watched), the goal and radius given and the actor's place as the start.
         */
        std::string buildRequestChecks(Context& ctx, RE::Actor& a_actor)
        {
            auto& watch = re::installWatch(traversalSpec());
            if (!watch.written()) {
                return " no hook on GetTraversalFlags: " + watch.failure();
            }
            watch.clear();
            auto request = RE::PathingRequest::Create();
            if (!request) {
                return " set up: PathingRequest::Create made nothing";
            }
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            const float heading = a_actor.data.angle.z;
            RE::NiPoint3 goal = a_actor.data.location;
            goal.x += std::sin(heading) * 300.0f;
            goal.y += std::cos(heading) * 300.0f;
            RE::BSPathingLocation location;
            location.SetLocation(goal);
            constexpr float RADIUS = 77.0f;
            a_actor.BuildRequestForAnalysisOnly(asBase, location, RADIUS, nullptr);
            std::optional<std::uint8_t> engine;
            for (const auto& call : watch.recent()) {
                if (call.args[0] == asArg(&a_actor)) {
                    engine = static_cast<std::uint8_t>(call.result & 0xFF);
                    break;
                }
            }
            const auto direct = a_actor.GetTraversalFlags();
            const auto stored = request->actorAttributes.traversalFlags.underlying();
            const auto& start = request->start.location.location;
            const auto& target = request->goal.location.location;
            const float startOff = std::hypot(start.x - a_actor.data.location.x, start.y - a_actor.data.location.y);
            ctx.note("BuildRequestForAnalysisOnly",
                std::format("traversal stored {:#x}, the engine's GetTraversalFlags call {}, direct {:#x}; goal {:.0f} {:.0f} (want {:.0f} {:.0f}), radius {}, start {:.1f} off",
                    stored,
                    engine ? std::format("{:#x}", *engine) : std::string("not seen"),
                    direct,
                    target.x,
                    target.y,
                    goal.x,
                    goal.y,
                    request->goal.goalRadius,
                    startOff));
            std::string bad;
            if (asBase.get() != request.get()) {
                bad += " the request was replaced";
            }
            if (!engine) {
                bad += " the build made no GetTraversalFlags call on the actor";
            } else if (*engine != stored) {
                bad += std::format(" the engine's GetTraversalFlags gave {:#x}, the request holds {:#x}", *engine, stored);
            }
            if (stored != direct) {
                bad += std::format(" the request's traversal {:#x} isn't the actor's {:#x}", stored, direct);
            }
            if (!f4cf::common::fEqual(target.x, goal.x) || !f4cf::common::fEqual(target.y, goal.y)) {
                bad += " the request's goal isn't the location given";
            }
            if (!f4cf::common::fEqual(request->goal.goalRadius, RADIUS)) {
                bad += " the request's goal radius isn't the one given";
            }
            if (startOff > 64.0f) {
                bad += " the request doesn't start at the actor";
            }
            return bad;
        }

        struct PathRun
        {
            RE::ObjectRefHandle settler;
            std::uint32_t waited = 0;
        };

        Step actorPathStep(Context& ctx)
        {
            auto& run = ctx.state<PathRun>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            auto* settler = actorOf(run.settler);
            if (!ready(settler)) {
                if (++run.waited < PLACING_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, run.settler);
                return Step::fail("the settler got no AI or 3D");
            }
            std::string bad = traversalChecks(ctx, *settler, "settler");
            bad += traversalChecks(ctx, *RE::PlayerCharacter::GetSingleton(), "player");
            bad += buildRequestChecks(ctx, *settler);
            removeSettler(ctx, run.settler);
            return bad.empty() ? Step::pass() : Step::fail(bad);
        }

        // ---------------------------------------------------------------- worlda-actor-combat

        struct ActionAnswer
        {
            std::uint64_t actor = 0;
            std::uint64_t action = 0;
            bool answer = false;
        };

        struct CombatSeen
        {
            std::mutex lock;
            std::vector<ActionAnswer> actions;
            std::vector<std::pair<std::uint64_t, std::uint8_t>> strafes;
            std::uint32_t badArgs = 0;
            std::string firstBad;
        };

        CombatSeen& combatSeen()
        {
            static CombatSeen seen;
            return seen;
        }

        void markBad(CombatSeen& a_seen, std::string a_why)
        {
            if (a_seen.badArgs++ == 0) {
                a_seen.firstBad = std::move(a_why);
            }
        }

        struct CombatRun
        {
            RE::ObjectRefHandle a;
            RE::ObjectRefHandle b;
            RE::ObjectRefHandle box;
            std::uint32_t waited = 0;
            std::uint32_t fought = 0;
            bool started = false;
            // asked before the fight, while both settlers stand unhurt
            bool strafeA = false;
            bool strafeB = false;
            std::uint32_t settlerActions = 0;
            std::uint32_t playerActions = 0;
            std::uint32_t boxActions = 0;
            bool nullAction = false;
        };

        constexpr std::uint32_t FIGHT_FRAMES = 240;

        /**
         * Hooks DoesStrafe and HasAction; their after-checks keep the calls on the two settlers, with the arguments
         * checked while the call runs.
         */
        void watchCombat(Context& ctx, const std::uint64_t a_first, const std::uint64_t a_second)
        {
            auto& seen = combatSeen();
            {
                const std::scoped_lock lock(seen.lock);
                seen.actions.clear();
                seen.strafes.clear();
                seen.badArgs = 0;
                seen.firstBad.clear();
            }
            const auto watches = installAll(ctx, { strafeSpec(), hasActionSpec() });
            for (auto* watch : watches) {
                watch->clear();
            }
            watches[0]->setAfter([a_first, a_second](const re::WatchCall& a_call) {
                if (a_call.args[0] != a_first && a_call.args[0] != a_second) {
                    return;
                }
                auto& s = combatSeen();
                const std::scoped_lock lock(s.lock);
                const auto answer = static_cast<std::uint8_t>(a_call.result & 0xFF);
                if (answer > 1) {
                    markBad(s, std::format("DoesStrafe answered {}", answer));
                }
                s.strafes.emplace_back(a_call.args[0], answer);
            });
            const auto manager = asArg(RE::TESIdleManager::GetSingleton());
            watches[1]->setAfter([a_first, a_second, manager](const re::WatchCall& a_call) {
                if (a_call.args[1] != a_first && a_call.args[1] != a_second) {
                    return;
                }
                auto& s = combatSeen();
                const auto* action = reinterpret_cast<const RE::TESForm*>(a_call.args[2]);
                const std::scoped_lock lock(s.lock);
                if (a_call.args[0] != manager) {
                    markBad(s, "HasAction's this isn't the idle manager");
                } else if (!action || !action->Is(RE::ENUM_FORM_ID::kAACT)) {
                    markBad(s, "HasAction's action isn't a BGSAction");
                } else if ((a_call.result & 0xFF) > 1) {
                    markBad(s, std::format("HasAction answered {}", a_call.result & 0xFF));
                } else if (s.actions.size() < 256) {
                    s.actions.push_back({ a_call.args[1], a_call.args[2], (a_call.result & 0xFF) != 0 });
                }
            });
        }

        /**
         * How many of the game's actions TESIdleManager::HasAction answers true for on a_ref.
         */
        std::uint32_t actionsOf(RE::TESObjectREFR* a_ref)
        {
            auto* manager = RE::TESIdleManager::GetSingleton();
            std::uint32_t count = 0;
            for (auto* action : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSAction>()) {
                count += action && manager->HasAction(a_ref, action) ? 1 : 0;
            }
            return count;
        }

        Step combatFinish(Context& ctx, CombatRun& a_run, Step a_step)
        {
            for (auto* actor : { actorOf(a_run.a), actorOf(a_run.b) }) {
                if (actor) {
                    RE::ProcessLists::GetSingleton()->StopCombatAndAlarmOnActor(actor, false);
                }
            }
            removeSettler(ctx, a_run.a);
            removeSettler(ctx, a_run.b);
            removeRef(ctx, a_run.box);
            return a_step;
        }

        /**
         * Two settlers of the probe's own fight each other: the engine's DoesStrafe (from the combat controller) and
         * HasAction (from the combat animation checks) on them, against the human's strafing movement and the same
         * question asked again; HasAction directly on a settler, the player and a toolbox (no idles).
         */
        Step actorCombatStep(Context& ctx)
        {
            auto& run = ctx.state<CombatRun>();
            if (ctx.step() == 0) {
                run.a = placeAt(ctx, SETTLER, 250.0f, -80.0f);
                run.b = placeAt(ctx, SETTLER, 400.0f, 80.0f);
                run.box = placeAt(ctx, TOOLBOX, 150.0f, 0.0f);
                return run.a && run.b && run.box ? Step::next() : combatFinish(ctx, run, Step::fail("the settlers or the toolbox weren't placed"));
            }
            auto* a = actorOf(run.a);
            auto* b = actorOf(run.b);
            if (run.started && (!a || !b)) {
                return combatFinish(ctx, run, Step::fail("a settler is gone"));
            }
            if (!run.started) {
                if (!ready(a) || !ready(b)) {
                    return ++run.waited < PLACING_FRAMES ? Step::next() : combatFinish(ctx, run, Step::fail("the settlers got no AI or 3D"));
                }
                run.strafeA = a->DoesStrafe();
                run.strafeB = b->DoesStrafe();
                run.settlerActions = actionsOf(a);
                run.playerActions = actionsOf(RE::PlayerCharacter::GetSingleton());
                run.boxActions = actionsOf(refOf(run.box));
                auto* manager = RE::TESIdleManager::GetSingleton();
                run.nullAction = manager->HasAction(a, nullptr) || manager->HasAction(nullptr, nullptr);
                watchCombat(ctx, asArg(a), asArg(b));
                a->StartCombat(b);
                b->StartCombat(a);
                run.started = true;
                return Step::next();
            }
            if (++run.fought < FIGHT_FRAMES) {
                return Step::next();
            }
            RE::ProcessLists::GetSingleton()->StopCombatAndAlarmOnActor(a, false);
            RE::ProcessLists::GetSingleton()->StopCombatAndAlarmOnActor(b, false);

            std::vector<std::pair<std::uint64_t, std::uint8_t>> strafes;
            std::vector<ActionAnswer> actions;
            std::uint32_t badArgs = 0;
            std::string firstBad;
            {
                auto& seen = combatSeen();
                const std::scoped_lock lock(seen.lock);
                strafes = seen.strafes;
                actions = seen.actions;
                badArgs = seen.badArgs;
                firstBad = seen.firstBad;
            }
            std::string bad;
            if (badArgs) {
                bad += " " + firstBad;
            }
            ctx.note("DoesStrafe", std::format("direct {} / {}; the engine asked {} times", run.strafeA, run.strafeB, strafes.size()));
            if (!run.strafeA || !run.strafeB) {
                bad += " DoesStrafe is false for a human settler (its movement types strafe)";
            }
            for (const auto& [actor, answer] : strafes) {
                if (answer != 1) {
                    bad += " the engine's DoesStrafe on a settler answered false";
                    break;
                }
            }
            auto* manager = RE::TESIdleManager::GetSingleton();
            std::uint32_t agreed = 0;
            for (const auto& seen : actions) {
                auto* actor = reinterpret_cast<RE::TESObjectREFR*>(seen.actor);
                auto* action = reinterpret_cast<RE::BGSAction*>(seen.action);
                if (manager->HasAction(actor, action) != seen.answer) {
                    bad += std::format(" HasAction({:08X}) answered {} in combat, {} asked again", action->GetFormID(), seen.answer, !seen.answer);
                    break;
                }
                ++agreed;
            }
            const auto settlerActions = run.settlerActions;
            const auto playerActions = run.playerActions;
            const auto boxActions = run.boxActions;
            ctx.note("HasAction",
                std::format("the engine asked {} times ({} agree when asked again); true for {} actions on a settler, {} on the player, {} on a toolbox",
                    actions.size(),
                    agreed,
                    settlerActions,
                    playerActions,
                    boxActions));
            if (settlerActions == 0) {
                bad += " HasAction is false for every action on a settler";
            }
            if (boxActions != 0) {
                bad += " HasAction is true for an action on a toolbox, which has no idles";
            }
            if (run.nullAction) {
                bad += " HasAction is true without an action";
            }
            return combatFinish(ctx, run, bad.empty() ? Step::pass() : Step::fail(bad));
        }

        // ---------------------------------------------------------------- worlda-worn-removal

        struct WornSeen
        {
            std::mutex lock;
            std::uint32_t wornCalls = 0;
            // the last call's item handle and the two unnamed arguments, with the object GetEquippedItemData gave for
            // each read as the stack index, resolved at the call (0: none)
            std::uint32_t wornHandle = 0;
            std::uint32_t wornStack = 0;
            std::uint32_t wornArg2 = 0;
            RE::TESFormID objectByStack = 0;
            RE::TESFormID objectByArg2 = 0;
            std::uint32_t removals = 0;
            std::uint64_t removalThis = 0;
            std::uint32_t removed = 0;
            std::uint32_t last = 0;
            std::int64_t sizeAfter = -1;
        };

        WornSeen& wornSeen()
        {
            static WornSeen seen;
            return seen;
        }

        /**
         * The settler's worn armor and its place in the inventory list; null when it wears none.
         */
        RE::TESBoundObject* wornArmor(RE::Actor& a_actor, std::uint32_t& a_index)
        {
            if (!a_actor.inventoryList) {
                return nullptr;
            }
            const RE::BSAutoReadLock lock(a_actor.inventoryList->rwLock);
            auto& items = a_actor.inventoryList->data;
            for (std::uint32_t i = 0; i < items.size(); ++i) {
                auto& item = items[i];
                if (!item.object || !item.object->Is(RE::ENUM_FORM_ID::kARMO)) {
                    continue;
                }
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    if (stack->IsEquipped()) {
                        a_index = i;
                        return item.object;
                    }
                }
            }
            return nullptr;
        }

        /**
         * The index of a_object in the actor's inventory list and the list's size; -1 when it isn't there.
         */
        std::int64_t indexOf(RE::Actor& a_actor, const RE::TESBoundObject* a_object, std::uint32_t& a_size)
        {
            const RE::BSAutoReadLock lock(a_actor.inventoryList->rwLock);
            auto& items = a_actor.inventoryList->data;
            a_size = items.size();
            for (std::uint32_t i = 0; i < items.size(); ++i) {
                if (items[i].object == a_object) {
                    return i;
                }
            }
            return -1;
        }

        /**
         * The form GetEquippedItemData (tested) gives for a_handle's stack a_stack, 0 for none.
         */
        RE::TESFormID objectOfStack(const std::uint32_t a_handle, const std::uint32_t a_stack)
        {
            RE::BGSInventoryInterface::EquippedItemData data;
            RE::BGSInventoryInterface::GetSingleton()->GetEquippedItemData(a_handle, a_stack, data);
            return data.item.object ? data.item.object->GetFormID() : 0;
        }

        /**
         * Hooks RemoveActorWornItem and HandleItemRemoval. The worn item's handle is resolved in the after-check, on the
         * calling thread: Actor::UnequipObject builds that InventoryInterface::Handle on its stack (og 0xDBF949) and its
         * destructor (og 0xDBFAAE) releases the ID before UnequipObject returns, so a later lookup finds nothing. The
         * removal's owner and the owner's list size are also read while the call runs.
         */
        void watchWorn(Context& ctx, RE::Actor& a_settler)
        {
            {
                auto& seen = wornSeen();
                const std::scoped_lock lock(seen.lock);
                seen.wornCalls = seen.wornHandle = seen.wornStack = seen.removals = seen.removed = seen.last = 0;
                seen.removalThis = 0;
                seen.sizeAfter = -1;
            }
            const auto watches = installAll(ctx, { wornSpec(), removalSpec() });
            for (auto* watch : watches) {
                watch->clear();
            }
            const auto settler = asArg(&a_settler);
            watches[0]->setAfter([settler](const re::WatchCall& a_call) {
                if (a_call.args[0] != settler || !a_call.args[1]) {
                    return;
                }
                const auto handle = *reinterpret_cast<const std::uint32_t*>(a_call.args[1]);
                const auto byStack = objectOfStack(handle, static_cast<std::uint32_t>(a_call.args[3]));
                const auto byArg2 = objectOfStack(handle, static_cast<std::uint32_t>(a_call.args[2]));
                auto& s = wornSeen();
                const std::scoped_lock lock(s.lock);
                ++s.wornCalls;
                s.wornHandle = handle;
                s.wornStack = static_cast<std::uint32_t>(a_call.args[3]);
                s.wornArg2 = static_cast<std::uint32_t>(a_call.args[2]);
                s.objectByStack = byStack;
                s.objectByArg2 = byArg2;
            });
            watches[1]->setAfter([settler](const re::WatchCall& a_call) {
                const auto* owner = reinterpret_cast<const RE::ObjectRefHandle*>(a_call.args[1]);
                const auto reference = owner && *owner ? owner->get() : RE::NiPointer<RE::TESObjectREFR>();
                if (asArg(reference.get()) != settler) {
                    return;
                }
                auto& s = wornSeen();
                const std::scoped_lock lock(s.lock);
                ++s.removals;
                s.removalThis = a_call.args[0];
                s.removed = static_cast<std::uint32_t>(a_call.args[2]);
                s.last = static_cast<std::uint32_t>(a_call.args[3]);
                // RemoveItem holds the list's write lock on this thread: the size is read without taking it
                s.sizeAfter = reference->inventoryList ? static_cast<std::int64_t>(reference->inventoryList->data.size()) : -1;
            });
        }

        struct WornRun
        {
            RE::ObjectRefHandle settler;
            RE::TESBoundObject* armor = nullptr;
            std::uint32_t waited = 0;
            std::uint32_t frames = 0;
            int phase = 0;
        };

        /**
         * A settler of the probe's own takes its worn armor off (ActorEquipManager::UnequipObject): the engine's
         * RemoveActorWornItem on it must name that armor. Then the armor leaves its inventory list (the tested
         * BGSInventoryList::RemoveItem): the engine's HandleItemRemoval must name the settler, the index and the size left.
         */
        Step wornRemovalStep(Context& ctx)
        {
            auto& run = ctx.state<WornRun>();
            if (run.phase == 0) {
                run.settler = placeSettler(ctx);
                run.phase = 1;
                return run.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            auto* settler = actorOf(run.settler);
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.settler);
                return a_step;
            };
            if (run.phase == 1) {
                std::uint32_t index = 0;
                run.armor = ready(settler) ? wornArmor(*settler, index) : nullptr;
                if (!run.armor) {
                    return ++run.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("set up: the settler got no AI or 3D, or wears no armor"));
                }
                watchWorn(ctx, *settler);
                const RE::BGSObjectInstance instance{ run.armor, nullptr };
                RE::ActorEquipManager::GetSingleton()->UnequipObject(settler, &instance, 1, nullptr, static_cast<std::uint32_t>(-1), false, true, false, true, nullptr);
                run.phase = 2;
                return Step::next();
            }
            if (run.phase == 2) {
                std::uint32_t calls = 0;
                std::uint32_t handle = 0;
                std::uint32_t stack = 0;
                std::uint32_t arg2 = 0;
                RE::TESFormID byStack = 0;
                RE::TESFormID byArg2 = 0;
                {
                    auto& seen = wornSeen();
                    const std::scoped_lock lock(seen.lock);
                    calls = seen.wornCalls;
                    handle = seen.wornHandle;
                    stack = seen.wornStack;
                    arg2 = seen.wornArg2;
                    byStack = seen.objectByStack;
                    byArg2 = seen.objectByArg2;
                }
                if (calls == 0) {
                    return ++run.frames < 30 ? Step::next() : finish(Step::fail("the unequip ran no RemoveActorWornItem on the settler"));
                }
                // which unnamed argument is the stack index isn't proven: argument 3 first, then argument 2 (r16a: r9)
                ctx.note("RemoveActorWornItem",
                    std::format("{} calls on the settler; handle {:#x}, at the call argument 3 {} gives {:08X}, argument 2 {} gives {:08X} (unequipped {})",
                        calls,
                        handle,
                        stack,
                        byStack,
                        arg2,
                        byArg2,
                        formText(run.armor)));
                const auto armorID = run.armor->GetFormID();
                if (byStack != armorID && byArg2 != armorID) {
                    return finish(Step::fail("RemoveActorWornItem's handle and stack aren't the armor taken off"));
                }
                ctx.note("the stack index", byStack == armorID ? "argument 3" : "argument 2");
                std::uint32_t size = 0;
                const auto index = indexOf(*settler, run.armor, size);
                if (index < 0) {
                    return finish(Step::fail("set up: the armor left the inventory when it was taken off"));
                }
                settler->inventoryList->RemoveItem(static_cast<std::uint32_t>(index));
                WornSeen copy;
                {
                    auto& seen = wornSeen();
                    const std::scoped_lock lock(seen.lock);
                    copy.removals = seen.removals;
                    copy.removalThis = seen.removalThis;
                    copy.removed = seen.removed;
                    copy.last = seen.last;
                    copy.sizeAfter = seen.sizeAfter;
                }
                std::uint32_t sizeNow = 0;
                const auto still = indexOf(*settler, run.armor, sizeNow);
                ctx.note("HandleItemRemoval",
                    std::format("{} calls for the settler: removed {}, last {}, the list's size then {} (index {} of {} removed; {} left)",
                        copy.removals,
                        copy.removed,
                        copy.last,
                        copy.sizeAfter,
                        index,
                        size,
                        sizeNow));
                if (still >= 0 || sizeNow + 1 != size) {
                    return finish(Step::fail("set up: RemoveItem left the armor"));
                }
                if (copy.removals == 0) {
                    return finish(Step::fail("RemoveItem ran no HandleItemRemoval for the settler"));
                }
                if (copy.removalThis != asArg(RE::BGSInventoryInterface::GetSingleton())) {
                    return finish(Step::fail("HandleItemRemoval's this isn't BGSInventoryInterface's singleton"));
                }
                if (copy.removed != static_cast<std::uint32_t>(index) || copy.last != sizeNow || copy.sizeAfter != static_cast<std::int64_t>(sizeNow)) {
                    return finish(Step::fail("HandleItemRemoval's indexes aren't the removed item's and the list's last"));
                }
                return finish(Step::pass());
            }
            return finish(Step::fail("unknown phase"));
        }

        // ---------------------------------------------------------------- worlda-tint-contiguous

        /**
         * MakeContiguous on an empty list fills one entry per template entry, each pointing at its template; on a copy
         * of the player's tints it keeps every entry, points each at its template again and adds the missing ones.
         */
        Step tintStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetNPC() : nullptr;
            auto* race = player ? player->race : nullptr;
            if (!npc || !race) {
                return Step::fail("the player has no TESNPC or race");
            }
            const auto sex = static_cast<std::uint32_t>(npc->GetSex()) & 1;
            RE::BGSCharacterTint::Template::Groups* groups = nullptr;
            for (const auto side : { sex, sex ^ 1 }) {
                if (const auto* face = race->faceRelatedData[side]; face && face->tintingTemplate) {
                    groups = face->tintingTemplate;
                    break;
                }
            }
            if (!groups) {
                return Step::fail("the player's race has no tint template");
            }
            std::map<std::uint16_t, RE::BGSCharacterTint::Template::Entry*> templates;
            std::uint32_t total = 0;
            for (auto* group : groups->groups) {
                if (!group) {
                    continue;
                }
                for (auto* entry : group->entries) {
                    if (entry) {
                        ++total;
                        templates.insert_or_assign(entry->uniqueID, entry);
                    }
                }
            }
            const auto checkList = [&](RE::BGSCharacterTint::Entries& a_list, const char* a_what) -> std::string {
                std::set<std::uint16_t> links;
                for (auto* entry : a_list.entriesA) {
                    if (!entry) {
                        return std::format(" {}: a null entry", a_what);
                    }
                    if (!links.insert(entry->idLink).second) {
                        return std::format(" {}: two entries for template {}", a_what, entry->idLink);
                    }
                    const auto found = templates.find(entry->idLink);
                    if (found != templates.end() && entry->templateEntry != found->second) {
                        return std::format(" {}: entry {} doesn't point at its template", a_what, entry->idLink);
                    }
                }
                return {};
            };

            std::string bad;
            RE::BGSCharacterTint::Entries none;
            none.MakeContiguous(nullptr);
            if (!none.entriesA.empty()) {
                bad += " MakeContiguous(null) filled the list";
            }
            RE::BGSCharacterTint::Entries made;
            made.MakeContiguous(groups);
            const auto madeCount = made.entriesA.size();
            bad += checkList(made, "from empty");
            if (madeCount != templates.size()) {
                bad += std::format(" from empty: {} entries for {} template entries", madeCount, templates.size());
            }
            made.Clear();

            std::string kept = "the player's NPC has no tints";
            if (npc->tintingData && !npc->tintingData->entriesA.empty()) {
                RE::BGSCharacterTint::Entries copy;
                copy.CopyFrom(*npc->tintingData);
                std::vector<std::pair<const RE::BGSCharacterTint::Entry*, std::uint16_t>> originals;
                for (auto* entry : copy.entriesA) {
                    if (entry) {
                        originals.emplace_back(entry, entry->idLink);
                        entry->templateEntry = nullptr;
                    }
                }
                copy.MakeContiguous(groups);
                bad += checkList(copy, "from the player's tints");
                for (const auto& [entry, link] : originals) {
                    if (std::find(copy.entriesA.begin(), copy.entriesA.end(), entry) == copy.entriesA.end() || entry->idLink != link) {
                        bad += std::format(" from the player's tints: entry {} was dropped", link);
                        break;
                    }
                }
                kept = std::format("{} of the player's entries -> {}", originals.size(), copy.entriesA.size());
                if (copy.entriesA.size() < originals.size() || copy.entriesA.size() > (std::max)(templates.size(), originals.size()) + originals.size()) {
                    bad += " from the player's tints: the count is off";
                }
                copy.Clear();
            }
            ctx.note("MakeContiguous", std::format("{} template entries ({} IDs): {} made from empty; {}", total, templates.size(), madeCount, kept));
            return bad.empty() ? Step::pass() : Step::fail(bad);
        }

        // ---------------------------------------------------------------- worlda-quest-start

        bool isRefAlias(const RE::BGSBaseAlias* a_alias)
        {
            return a_alias && className(a_alias) == "BGSRefAlias";
        }

        bool hasPromoteTask(const RE::TESQuest& a_quest)
        {
            return *reinterpret_cast<void* const*>(&a_quest.promoteTask) != nullptr;
        }

        bool runs(RE::TESQuest* a_quest)
        {
            return a_quest && a_quest->IsRunning() && !hasPromoteTask(*a_quest);
        }

        RE::TESObjectREFR* aliased(RE::TESQuest& a_quest, const std::uint32_t a_aliasID)
        {
            RE::ObjectRefHandle handle;
            a_quest.GetAliasedRef(&handle, a_aliasID);
            return refOf(handle);
        }

        // MS07cPostQuestTapes (Fallout4.esm 00246ECC, the same record in VR's and 1.11.240's Fallout4.esm): stopped in a new
        // game, no story event, no scenes, no scripts (no VMAD), a start-up stage 10 with no fragment, and two optional
        // reference aliases with neither fill data nor conditions, which BGSRefAlias::Load (slot 01, at ALED) makes forced
        // aliases with no reference. FillAliases runs FindRefsForAlias on every empty reference alias not forced from another
        // alias, whatever its fill type, so a forced alias pointed at a toolbox of the probe's own is filled with it.
        constexpr RE::TESFormID SPARE_QUEST = 0x246ECC;

        // the quest is run-once: a second start in the same session isn't promised
        std::atomic<bool> spareQuestStarted{ false };

        /**
         * The spare quest when it is as the probe needs it: stopped, no story event, no scenes, every alias optional (so the
         * start can't fail on a fill) and a forced reference alias first. Null with a_why otherwise.
         */
        RE::TESQuest* spareQuest(std::string& a_why)
        {
            auto* quest = RE::TESForm::GetFormByID<RE::TESQuest>(SPARE_QUEST);
            if (!quest) {
                a_why = "MS07cPostQuestTapes (00246ECC) isn't loaded";
                return nullptr;
            }
            if (quest->HasFlag(RE::QuestFlag::kEnabled) || quest->HasFlag(RE::QuestFlag::kStartsEnabled) || hasPromoteTask(*quest)) {
                a_why = "MS07cPostQuestTapes (00246ECC) runs already";
                return nullptr;
            }
            if (quest->eventID != static_cast<std::uint32_t>(-1) || quest->aliases.empty() || !quest->scenes.empty()) {
                a_why = "MS07cPostQuestTapes (00246ECC) has a story event, scenes or no aliases here: a plugin changed it";
                return nullptr;
            }
            bool optional = true;
            for (const auto* alias : quest->aliases) {
                optional = optional && alias && alias->flags.all(RE::BGSBaseAlias::FLAGS::kOptional);
            }
            const auto* first = quest->aliases[0];
            if (!optional || !isRefAlias(first) || first->fillType != static_cast<std::uint16_t>(RE::BGSRefAlias::FILL_TYPE::kForced)) {
                a_why = std::format("MS07cPostQuestTapes (00246ECC) has a required alias, or its first alias isn't a forced reference alias (fill type {})",
                    first ? static_cast<int>(first->fillType) : -1);
                return nullptr;
            }
            return quest;
        }

        struct QuestSeen
        {
            std::mutex lock;
            std::map<std::uint32_t, std::uint32_t> found; // alias ID -> the form ID found (0: none), the last call
            std::uint32_t finds = 0;
            std::vector<bool> reserves;
            std::uint32_t finished = 0;
            std::uint32_t finishedLeftTask = 0;
            std::uint32_t links = 0;
            std::uint32_t badLinks = 0;
        };

        QuestSeen& questSeen()
        {
            static QuestSeen seen;
            return seen;
        }

        /**
         * Hooks the quest start's steps; the after-checks keep what each call did for a_quest, read while it runs.
         */
        bool watchQuestStart(Context& ctx, RE::TESQuest* a_quest)
        {
            {
                auto& seen = questSeen();
                const std::scoped_lock lock(seen.lock);
                seen.found.clear();
                seen.finds = seen.finished = seen.finishedLeftTask = seen.links = seen.badLinks = 0;
                seen.reserves.clear();
            }
            const auto watches = installAll(ctx, { reserveSpec(), findRefsSpec(), finishedLoadingSpec(), linkToAliasSpec() });
            for (auto* watch : watches) {
                watch->clear();
            }
            if (!watches[0]->written() || !watches[1]->written() || !watches[2]->written()) {
                return false;
            }
            const auto quest = asArg(a_quest);
            watches[0]->setAfter([quest](const re::WatchCall& a_call) {
                if (a_call.args[0] == quest) {
                    auto& s = questSeen();
                    const std::scoped_lock lock(s.lock);
                    s.reserves.push_back((a_call.args[1] & 0xFF) != 0);
                }
            });
            watches[1]->setAfter([quest](const re::WatchCall& a_call) {
                const auto* alias = reinterpret_cast<const RE::BGSBaseAlias*>(a_call.args[2]);
                if (a_call.args[0] != quest || !isRefAlias(alias)) {
                    return;
                }
                const auto* result = reinterpret_cast<const RE::ObjectRefHandle*>(a_call.args[1]);
                const auto found = result && *result ? result->get() : RE::NiPointer<RE::TESObjectREFR>();
                auto& s = questSeen();
                const std::scoped_lock lock(s.lock);
                ++s.finds;
                s.found.insert_or_assign(alias->aliasID, found ? found->GetFormID() : 0);
            });
            watches[2]->setAfter([quest](const re::WatchCall& a_call) {
                if (a_call.args[0] != quest) {
                    return;
                }
                const auto left = hasPromoteTask(*reinterpret_cast<const RE::TESQuest*>(a_call.args[0]));
                auto& s = questSeen();
                const std::scoped_lock lock(s.lock);
                ++s.finished;
                s.finishedLeftTask += left ? 1 : 0;
            });
            watches[3]->setAfter([quest](const re::WatchCall& a_call) {
                const auto* alias = reinterpret_cast<const RE::BGSBaseAlias*>(a_call.args[0]);
                if (!alias || asArg(alias->owningQuest) != quest) {
                    return;
                }
                const bool fits = asArg(alias->GetLinkedAlias()) == a_call.args[1];
                auto& s = questSeen();
                const std::scoped_lock lock(s.lock);
                ++s.links;
                s.badLinks += fits ? 0 : 1;
            });
            return true;
        }

        struct QuestRun
        {
            RE::TESQuest* quest = nullptr;
            RE::BGSRefAlias* alias = nullptr;
            std::uint64_t fillBefore = 0;
            bool fillSet = false;
            RE::ObjectRefHandle box;
            std::uint32_t boxID = 0;
            std::uint32_t frames = 0;
            int phase = 0;
            std::string started;
        };

        /**
         * Puts the forced reference the probe gave the quest's first alias back.
         */
        void restoreFill(QuestRun& a_run)
        {
            if (a_run.fillSet) {
                a_run.alias->fillData.data[0] = a_run.fillBefore;
                a_run.fillSet = false;
            }
        }

        constexpr std::uint32_t QUEST_FRAMES = 600;

        /**
         * The start's judgement: FindRefsForAlias found the probe's toolbox for the forced alias, each result is what its
         * alias holds now (GetAliasedRef, tested), the fill reserved the quest's forms (ReserveAliasedForms with true),
         * FinishedLoadingQuestReferences ran for StartUp's promote task and left none, LinkToAlias linked each alias to its
         * GetLinkedAlias.
         */
        std::string judgeStart(Context& ctx, RE::TESQuest& a_quest, const bool a_running, const std::uint32_t a_aliasID, const std::uint32_t a_box)
        {
            std::map<std::uint32_t, std::uint32_t> found;
            std::uint32_t finds = 0, finished = 0, leftTask = 0, links = 0, badLinks = 0;
            std::vector<bool> reserves;
            {
                auto& seen = questSeen();
                const std::scoped_lock lock(seen.lock);
                found = seen.found;
                finds = seen.finds;
                reserves = seen.reserves;
                finished = seen.finished;
                leftTask = seen.finishedLeftTask;
                links = seen.links;
                badLinks = seen.badLinks;
            }
            std::string bad;
            std::string fills;
            for (const auto& [aliasID, formID] : found) {
                const auto* now = aliased(a_quest, aliasID);
                fills += std::format(" {}:{:08X}/{}", aliasID, formID, formText(now));
                if (a_running && (now ? now->GetFormID() : 0) != formID) {
                    bad += std::format(" alias {} holds {}, FindRefsForAlias found {:08X}", aliasID, formText(now), formID);
                }
            }
            ctx.note("FindRefsForAlias", std::format("{} calls; alias:found/held{}", finds, fills.empty() ? " -" : fills));
            ctx.note("start",
                std::format("running {}; ReserveAliasedForms {} calls; FinishedLoadingQuestReferences {} ({} left a task); LinkToAlias {} ({} not to the linked alias)",
                    a_running,
                    reserves.size(),
                    finished,
                    leftTask,
                    links,
                    badLinks));
            const auto own = found.find(a_aliasID);
            if (!a_running) {
                bad += std::format(" the quest isn't running with its promote task done after {} frames", QUEST_FRAMES);
            }
            if (finds == 0) {
                bad += " the start ran no FindRefsForAlias for the quest's aliases";
            } else if (own == found.end()) {
                bad += std::format(" no FindRefsForAlias for the forced alias {}", a_aliasID);
            } else if (own->second != a_box) {
                bad += std::format(" FindRefsForAlias found {:08X} for the forced alias, not the probe's toolbox {:08X}", own->second, a_box);
            }
            if (a_running && std::ranges::find(reserves, true) == reserves.end()) {
                bad += " the fill didn't reserve the quest's forms (ReserveAliasedForms(true))";
            }
            if (a_running && finished == 0) {
                bad += " the promote task is done, but no FinishedLoadingQuestReferences was seen";
            }
            if (leftTask) {
                bad += " FinishedLoadingQuestReferences left the promote task";
            }
            if (badLinks) {
                bad += " LinkToAlias linked an alias to another than its GetLinkedAlias";
            }
            return bad;
        }

        /**
         * Starts the spare quest (BGSStoryTeller, tested) with its hooks on and its first alias forced to a toolbox of the
         * probe's own, judges the start, shuts it down (ReserveAliasedForms(false) from ClearAliases), resets it, and puts
         * the alias's forced reference back and the toolbox away.
         */
        Step questStartStep(Context& ctx)
        {
            auto& run = ctx.state<QuestRun>();
            auto* teller = RE::BGSStoryTeller::GetSingleton();
            if (run.phase == 0) {
                if (spareQuestStarted.load()) {
                    return Step::skip("MS07cPostQuestTapes is run-once and this session started it already: run the probe in a new session");
                }
                std::string why;
                run.quest = spareQuest(why);
                if (!run.quest) {
                    // a plugin that overrides the record changes what the start does: nothing to judge this session
                    const auto* spare = RE::TESForm::GetFormByID<RE::TESQuest>(SPARE_QUEST);
                    const auto* last = spare ? spare->GetFile() : nullptr;
                    const auto owner = last ? std::string(last->GetFilename()) : std::string("no file");
                    ctx.note("MS07cPostQuestTapes' last file", owner);
                    if (last && owner != "Fallout4.esm") {
                        return Step::skip("set up: " + why + " (" + owner + " overrides the quest)");
                    }
                    return Step::fail("set up: " + why);
                }
                run.alias = static_cast<RE::BGSRefAlias*>(run.quest->aliases[0]);
                run.box = placeAt(ctx, TOOLBOX, 150.0f, 0.0f);
                const auto* box = refOf(run.box);
                if (!box) {
                    return Step::fail("the toolbox wasn't placed");
                }
                run.boxID = box->GetFormID();
                ctx.note("quest", std::format("{:08X} {}", run.quest->GetFormID(), run.quest->GetFormEditorID()));
                if (!watchQuestStart(ctx, run.quest)) {
                    removeRef(ctx, run.box);
                    return Step::fail("the quest start's hooks couldn't be written");
                }
                run.fillBefore = run.alias->fillData.data[0];
                run.alias->fillData.data[0] = (run.fillBefore & ~std::uint64_t{ 0xFFFFFFFF }) | run.box.native_handle();
                run.fillSet = true;
                ctx.note("forced alias", std::format("alias {}: forced reference {:#x} -> the probe's toolbox {:08X}", run.alias->aliasID, run.fillBefore & 0xFFFFFFFF, run.boxID));
                spareQuestStarted.store(true);
                bool started = false;
                const bool ensured = run.quest->EnsureQuestStarted(started, true);
                ctx.note("EnsureQuestStarted", std::format("{}, started {}", ensured, started));
                run.phase = 1;
                return Step::next();
            }
            auto& quest = *run.quest;
            ++run.frames;
            if (run.phase == 1) {
                const bool running = quest.IsRunning() && !hasPromoteTask(quest);
                if (!running && run.frames < QUEST_FRAMES) {
                    return Step::next();
                }
                run.started = judgeStart(ctx, quest, running, run.alias->aliasID, run.boxID);
                teller->BeginShutDownQuest(&quest);
                run.phase = 2;
                run.frames = 0;
                return Step::next();
            }
            if (quest.HasFlag(RE::QuestFlag::kEnabled) && run.frames < QUEST_FRAMES) {
                return Step::next();
            }
            std::vector<bool> reserves;
            {
                auto& seen = questSeen();
                const std::scoped_lock lock(seen.lock);
                reserves = seen.reserves;
            }
            const bool stopped = !quest.HasFlag(RE::QuestFlag::kEnabled);
            quest.SetEnabled(false);
            quest.ResetQuest();
            restoreFill(run);
            removeRef(ctx, run.box);
            std::string bad = run.started;
            if (!stopped) {
                bad += " set up: BeginShutDownQuest didn't stop the quest";
            } else if (std::ranges::find(reserves, false) == reserves.end()) {
                bad += " the shutdown didn't release the quest's forms (ReserveAliasedForms(false))";
            }
            return bad.empty() ? Step::pass() : Step::fail(bad);
        }

        // ---------------------------------------------------------------- worlda-alias-links

        struct LinkPair
        {
            RE::TESQuest* source = nullptr;
            RE::BGSRefAlias* sourceAlias = nullptr;
            RE::TESQuest* linked = nullptr;
            RE::BGSRefAlias* linkedAlias = nullptr;
        };

        /**
         * A running quest's reference alias filled from an external alias (FILL_TYPE::kFromExternal) of another running
         * quest: the external one is the source, GetLinkedAlias gives it.
         */
        std::optional<LinkPair> linkedPair()
        {
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (!runs(quest)) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    if (!isRefAlias(alias) || alias->fillType != static_cast<std::uint16_t>(RE::BGSRefAlias::FILL_TYPE::kFromExternal)) {
                        continue;
                    }
                    auto* source = alias->GetLinkedAlias();
                    if (!isRefAlias(source) || source->owningQuest == quest || !runs(source->owningQuest)) {
                        continue;
                    }
                    return LinkPair{ source->owningQuest, static_cast<RE::BGSRefAlias*>(source), quest, static_cast<RE::BGSRefAlias*>(alias) };
                }
            }
            return std::nullopt;
        }

        struct LinkRun
        {
            LinkPair pair;
            RE::ObjectRefHandle x;
            RE::ObjectRefHandle y;
        };

        /**
         * Two toolboxes of the probe's own go through a linked pair of aliases: forcing X into the source alias runs the
         * engine's UpdateLinkedAliases on it (watched); with Y forced into the linked alias, LinkToAlias(source) and the
         * source's UpdateLinkedAliases each bring X back into it (GetAliasedRef, tested). The source's reference is put
         * back after.
         */
        Step aliasLinksStep(Context& ctx)
        {
            auto& run = ctx.state<LinkRun>();
            if (ctx.step() == 0) {
                const auto pair = linkedPair();
                if (!pair) {
                    return Step::skip("no running quest has an alias filled from another running quest's alias");
                }
                run.pair = *pair;
                run.x = placeAt(ctx, TOOLBOX, 150.0f, -60.0f);
                run.y = placeAt(ctx, TOOLBOX, 150.0f, 60.0f);
                return run.x && run.y ? Step::next() : Step::fail("the toolboxes weren't placed");
            }
            auto* source = run.pair.source;
            auto* sourceAlias = run.pair.sourceAlias;
            auto* linked = run.pair.linked;
            auto* linkedAlias = run.pair.linkedAlias;
            auto* x = refOf(run.x);
            auto* y = refOf(run.y);
            const auto finish = [&](Step a_step) {
                removeRef(ctx, run.x);
                removeRef(ctx, run.y);
                return a_step;
            };
            if (!x || !y) {
                return finish(Step::fail("the toolboxes are gone"));
            }
            ctx.note("pair",
                std::format("{:08X} {} alias {} -> {:08X} {} alias {}",
                    source->GetFormID(),
                    source->GetFormEditorID(),
                    sourceAlias->aliasID,
                    linked->GetFormID(),
                    linked->GetFormEditorID(),
                    linkedAlias->aliasID));
            auto& watch = re::installWatch(updateLinkedSpec());
            if (!watch.written()) {
                return finish(Step::fail("no hook on UpdateLinkedAliases: " + watch.failure()));
            }
            const auto original = [&] {
                RE::ObjectRefHandle handle;
                source->GetAliasedRef(&handle, sourceAlias->aliasID);
                return handle;
            }();
            const auto originalLinked = [&] {
                RE::ObjectRefHandle handle;
                linked->GetAliasedRef(&handle, linkedAlias->aliasID);
                return handle;
            }();
            std::string bad;
            watch.clear();
            source->ForceRefIntoAlias(sourceAlias->aliasID, x);
            const bool engineUpdated = sawArg(watch, 0, asArg(sourceAlias));
            const bool carried = aliased(*linked, linkedAlias->aliasID) == x;
            if (aliased(*source, sourceAlias->aliasID) != x) {
                bad += " set up: ForceRefIntoAlias didn't put X in the source alias";
            }
            linked->ForceRefIntoAlias(linkedAlias->aliasID, y);
            const bool tookY = aliased(*linked, linkedAlias->aliasID) == y;
            linkedAlias->LinkToAlias(sourceAlias);
            const bool linkBrought = aliased(*linked, linkedAlias->aliasID) == x;
            linkedAlias->LinkToAlias(nullptr);
            const bool nullKept = aliased(*linked, linkedAlias->aliasID) == x;
            linked->ForceRefIntoAlias(linkedAlias->aliasID, y);
            watch.clear();
            sourceAlias->UpdateLinkedAliases();
            const bool updateBrought = aliased(*linked, linkedAlias->aliasID) == x;
            const bool updateSeen = sawArg(watch, 0, asArg(sourceAlias));

            if (auto* back = refOf(original)) {
                source->ForceRefIntoAlias(sourceAlias->aliasID, back);
            } else {
                source->ClearAliasFromRef(*sourceAlias, *x);
            }
            // the linked alias back as well: its link to the source restored, and its own ref, never a toolbox the probe deletes
            linkedAlias->LinkToAlias(sourceAlias);
            if (auto* back = refOf(originalLinked)) {
                if (aliased(*linked, linkedAlias->aliasID) != back) {
                    linked->ForceRefIntoAlias(linkedAlias->aliasID, back);
                }
            }
            for (auto* own : { x, y }) {
                if (aliased(*linked, linkedAlias->aliasID) == own) {
                    linked->ClearAliasFromRef(*linkedAlias, *own);
                }
            }
            ctx.note("steps",
                std::format("the engine's UpdateLinkedAliases on the source {}; the link carried X {}; Y forced {}; LinkToAlias brought X {} (null kept it {}); "
                            "UpdateLinkedAliases brought X {} (watched {}); the source holds {} again",
                    engineUpdated,
                    carried,
                    tookY,
                    linkBrought,
                    nullKept,
                    updateBrought,
                    updateSeen,
                    formText(aliased(*source, sourceAlias->aliasID))));
            if (!tookY) {
                bad += " set up: ForceRefIntoAlias didn't put Y in the linked alias";
            }
            if (!linkBrought) {
                bad += " LinkToAlias didn't update the alias from its source";
            }
            if (!nullKept) {
                bad += " LinkToAlias(null) changed the alias";
            }
            if (!updateBrought) {
                bad += " UpdateLinkedAliases didn't update the linked alias";
            }
            if (!updateSeen) {
                bad += " the hook on UpdateLinkedAliases didn't see the direct call";
            }
            if (!engineUpdated) {
                ctx.note("UpdateLinkedAliases", "ForceRefIntoAlias didn't call it here (inlined on this runtime?): the engine's call not judged");
            }
            return finish(bad.empty() ? Step::pass() : Step::fail(bad));
        }

        // ---------------------------------------------------------------- worlda-quest-branch

        /**
         * A quest's dialogue branch that holds topics (a stopped quest's first): RemoveBranch of the other type and of
         * null leave it, RemoveBranch takes it out (GetTopicArray, tested, gives null); AddBranch / AddTopic (tested) put
         * it back.
         */
        Step questBranchStep(Context& ctx)
        {
            RE::TESQuest* quest = nullptr;
            RE::BGSDialogueBranch* branch = nullptr;
            std::uint32_t type = 0;
            // a stopped quest first; the engine unloads a dormant quest's dialogue, so a running one may be all there is
            // (the branch is out and back within this step, on the game thread)
            for (const bool running : { false, true }) {
                for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                    if (!candidate || candidate->HasFlag(RE::QuestFlag::kEnabled) != running) {
                        continue;
                    }
                    for (std::uint32_t t = 0; t < 2 && !branch; ++t) {
                        for (auto& entry : candidate->branchedDialogues[t]) {
                            if (entry.first && entry.second && !entry.second->empty()) {
                                quest = candidate;
                                branch = entry.first;
                                type = t;
                                break;
                            }
                        }
                    }
                    if (branch) {
                        break;
                    }
                }
                if (branch) {
                    break;
                }
            }
            if (!quest) {
                return Step::skip("no quest has a dialogue branch with topics loaded");
            }
            const auto dialogueType = static_cast<RE::DIALOGUE_TYPE>(type);
            const auto otherType = static_cast<RE::DIALOGUE_TYPE>(type ^ 1);
            auto* before = quest->GetTopicArray(dialogueType, branch);
            if (!before) {
                return Step::fail("GetTopicArray gives null for a branch the quest's map holds");
            }
            const std::vector<RE::TESTopic*> topics(before->begin(), before->end());
            quest->RemoveBranch(otherType, branch);
            const bool otherKept = quest->GetTopicArray(dialogueType, branch) == before;
            quest->RemoveBranch(dialogueType, nullptr);
            const bool nullKept = quest->GetTopicArray(dialogueType, branch) == before;
            quest->RemoveBranch(dialogueType, branch);
            const bool gone = quest->GetTopicArray(dialogueType, branch) == nullptr && quest->branchedDialogues[type].find(branch) == quest->branchedDialogues[type].end();
            quest->AddBranch(dialogueType, branch);
            for (auto* topic : topics) {
                quest->AddTopic(topic);
            }
            const auto* back = quest->GetTopicArray(dialogueType, branch);
            ctx.note("branch",
                std::format("quest {:08X}, branch {:08X} of type {} with {} topics; other type kept {}, null kept {}, removed {}; put back with {}",
                    quest->GetFormID(),
                    branch->GetFormID(),
                    type,
                    topics.size(),
                    otherKept,
                    nullKept,
                    gone,
                    back ? back->size() : 0));
            std::string bad;
            if (!otherKept || !nullKept) {
                bad += " RemoveBranch took the branch for the other type or for null";
            }
            if (!gone) {
                bad += " RemoveBranch left the branch";
            }
            if (!back || back->size() != topics.size()) {
                bad += " set up: AddBranch and AddTopic didn't put the topics back";
            }
            return bad.empty() ? Step::pass() : Step::fail(bad);
        }

        // ---------------------------------------------------------------- worlda-scene-restart

        constexpr auto SCENE_ACTIVE = std::to_underlying(RE::BGSScene::BOOL_BITS::kActive);
        constexpr auto PHASE_ACTION_DONE = std::to_underlying(RE::BGSScene::BOOL_BITS::kPhaseActionDone);

        bool isTimer(const RE::BGSSceneAction* a_action)
        {
            return a_action && className(a_action) == "BGSSceneActionTimer";
        }

        bool actionRuns(const RE::BGSSceneAction* a_action)
        {
            return (a_action->status.underlying() & 3) == 1;
        }

        std::vector<RE::BGSSceneActionTimer*> runningTimers(RE::BGSScene& a_scene)
        {
            std::vector<RE::BGSSceneActionTimer*> timers;
            for (auto* action : a_scene.actions) {
                if (isTimer(action) && actionRuns(action)) {
                    timers.push_back(static_cast<RE::BGSSceneActionTimer*>(action));
                }
            }
            return timers;
        }

        /**
         * An empty reference alias of the quest that isn't a quest object: the probe forces its toolbox into it.
         */
        RE::BGSRefAlias* emptyRefAlias(RE::TESQuest& a_quest)
        {
            for (auto* alias : a_quest.aliases) {
                if (isRefAlias(alias) && !alias->IsQuestObject() && !aliased(a_quest, alias->aliasID)) {
                    return static_cast<RE::BGSRefAlias*>(alias);
                }
            }
            return nullptr;
        }

        struct SceneRun
        {
            RE::BGSScene* scene = nullptr;
            RE::BGSRefAlias* alias = nullptr;
            RE::ObjectRefHandle box;
            bool startedScene = false;
            std::uint32_t frames = 0;
            int phase = 0;
        };

        /**
         * A scene to restart: one the engine runs with a timer running, else an idle scene without actors and with a
         * timer, whose quest runs, started here (SetSceneActive, tested). Its quest must have an empty reference alias.
         */
        bool chooseScene(SceneRun& a_run)
        {
            RE::BGSScene* idle = nullptr;
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                auto* quest = scene ? scene->parentQuest : nullptr;
                if (!quest || !runs(quest) || !emptyRefAlias(*quest)) {
                    continue;
                }
                if ((scene->niFlags.flags & SCENE_ACTIVE) && !runningTimers(*scene).empty()) {
                    a_run.scene = scene;
                    return true;
                }
                if (!idle && !(scene->niFlags.flags & SCENE_ACTIVE) && scene->actors.empty() && std::any_of(scene->actions.begin(), scene->actions.end(), isTimer)) {
                    idle = scene;
                }
            }
            if (!idle) {
                return false;
            }
            a_run.scene = idle;
            a_run.startedScene = true;
            idle->SetSceneActive(true);
            return true;
        }

        /**
         * RestartAllCurrentPhaseActions: each running timer's StartAction sets its duration again (currentSeconds, from
         * a sentinel back to seconds or between minSeconds and seconds). RestartActiveActionForAlias: nothing for an
         * alias without a reference; with the probe's toolbox forced into the alias, the engine's AddAliasToRef runs it
         * on the active scene (watched) and the direct call gives the scene to its actors (AddorRemoveSceneOnActors(true),
         * watched) and clears kPhaseActionDone.
         */
        std::string restartChecks(Context& ctx, SceneRun& a_run)
        {
            auto& scene = *a_run.scene;
            auto& quest = *scene.parentQuest;
            std::string bad;
            const auto timers = runningTimers(scene);
            for (auto* timer : timers) {
                timer->currentSeconds = -1.0f;
            }
            scene.RestartAllCurrentPhaseActions();
            std::uint32_t restarted = 0;
            for (auto* timer : timers) {
                const float low = (std::min)(timer->minSeconds, timer->seconds) - 0.001f;
                const float high = (std::max)(timer->minSeconds, timer->seconds) + 0.001f;
                restarted += timer->currentSeconds >= low && timer->currentSeconds <= high ? 1 : 0;
            }
            ctx.note("RestartAllCurrentPhaseActions", std::format("{} of {} running timers started again", restarted, timers.size()));
            if (timers.empty()) {
                bad += " set up: no timer runs in the scene";
            } else if (restarted != timers.size()) {
                bad += " RestartAllCurrentPhaseActions didn't start a running timer again";
            }

            auto* alias = a_run.alias;
            auto* box = refOf(a_run.box);
            const auto watches = installAll(ctx, { restartAliasSpec(), onActorsSpec() });
            if (!watches[0]->written() || !watches[1]->written()) {
                return bad + " the scene hooks couldn't be written";
            }
            auto& onActors = *watches[1];
            const auto onScene = [&] {
                return std::ranges::any_of(onActors.recent(), [&](const re::WatchCall& a_call) {
                    return a_call.args[0] == asArg(&scene) && (a_call.args[1] & 0xFF) == 1;
                });
            };
            // no reference in the alias: nothing
            onActors.clear();
            scene.niFlags.flags |= PHASE_ACTION_DONE;
            scene.RestartActiveActionForAlias(alias->aliasID);
            const bool emptyIdle = !onScene() && (scene.niFlags.flags & PHASE_ACTION_DONE);
            // the engine's own call when a reference comes into the alias
            watches[0]->clear();
            quest.ForceRefIntoAlias(alias->aliasID, box);
            const bool engineCalled = std::ranges::any_of(watches[0]->recent(), [&](const re::WatchCall& a_call) {
                return a_call.args[0] == asArg(&scene) && static_cast<std::uint32_t>(a_call.args[1]) == alias->aliasID;
            });
            const bool forced = aliased(quest, alias->aliasID) == box;
            // the direct call with the reference there
            onActors.clear();
            scene.niFlags.flags |= PHASE_ACTION_DONE;
            scene.RestartActiveActionForAlias(alias->aliasID);
            const bool gaveScene = onScene();
            const bool cleared = !(scene.niFlags.flags & PHASE_ACTION_DONE);
            quest.ClearAliasFromRef(*alias, *box);
            ctx.note("RestartActiveActionForAlias",
                std::format("alias {}: empty, nothing done {}; the toolbox forced {}, the engine's call on the scene {}; then AddorRemoveSceneOnActors(true) {}, kPhaseActionDone "
                            "cleared {}",
                    alias->aliasID,
                    emptyIdle,
                    forced,
                    engineCalled,
                    gaveScene,
                    cleared));
            if (!emptyIdle) {
                bad += " RestartActiveActionForAlias acted for an alias without a reference";
            }
            if (!forced) {
                bad += " set up: ForceRefIntoAlias didn't put the toolbox in the alias";
            } else if (!gaveScene || !cleared) {
                bad += " RestartActiveActionForAlias didn't give the scene to its actors and clear kPhaseActionDone";
            }
            if (!engineCalled) {
                ctx.note("engine call", "AddAliasToRef didn't call RestartActiveActionForAlias here (inlined on this runtime?): not judged");
            }
            return bad;
        }

        Step sceneRestartStep(Context& ctx)
        {
            auto& run = ctx.state<SceneRun>();
            const auto finish = [&](Step a_step) {
                if (run.startedScene && run.scene) {
                    run.scene->SetSceneActive(false);
                }
                removeRef(ctx, run.box);
                return a_step;
            };
            if (run.phase == 0) {
                if (!chooseScene(run)) {
                    return Step::skip("no scene with a timer whose quest runs and has an empty reference alias");
                }
                run.alias = emptyRefAlias(*run.scene->parentQuest);
                run.box = placeAt(ctx, TOOLBOX, 150.0f, 0.0f);
                ctx.note("scene",
                    std::format("{:08X} of quest {:08X}, {}", run.scene->GetFormID(), run.scene->parentQuest->GetFormID(), run.startedScene ? "started here" : "the engine's"));
                run.phase = 1;
                return run.box && run.alias ? Step::next() : finish(Step::fail("set up: no toolbox or alias"));
            }
            if (run.phase == 1) {
                const bool active = (run.scene->niFlags.flags & SCENE_ACTIVE) && !runningTimers(*run.scene).empty();
                if (!active) {
                    return ++run.frames < 240 ? Step::next() : finish(Step::fail("set up: the scene started here runs no timer"));
                }
                const auto bad = restartChecks(ctx, run);
                return finish(bad.empty() ? Step::pass() : Step::fail(bad));
            }
            return finish(Step::fail("unknown phase"));
        }

        // ---------------------------------------------------------------- worlda-scene-inherit (load time)

        struct InheritCounts
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> templated{ 0 };
            std::atomic<std::uint32_t> copied{ 0 };
            std::atomic<std::uint32_t> wrong{ 0 };
            std::mutex lock;
            std::string firstWrong;
        };

        InheritCounts& inheritCounts()
        {
            static InheritCounts counts;
            return counts;
        }

        /**
         * Hooks CopyInheritedPhasesAndActions at plugin load. The after-check, while the scene is still being set up: the
         * object is a scene, it has kInheritedPhases now, and with a template it has at least as many phases as the
         * template has inheritable ones (phaseFlags bits 0 and 2).
         */
        void installInherit()
        {
            installAtLoad({ inheritSpec() });
            re::installWatch(inheritSpec(), true).setAfter([](const re::WatchCall& a_call) {
                auto& counts = inheritCounts();
                const auto wrong = [&](std::string a_why) {
                    if (counts.wrong.fetch_add(1) == 0) {
                        const std::scoped_lock lock(counts.lock);
                        counts.firstWrong = std::move(a_why);
                    }
                };
                const auto* scene = reinterpret_cast<const RE::BGSScene*>(a_call.args[0]);
                if (!scene) {
                    return;
                }
                ++counts.calls;
                if (!scene->Is(RE::ENUM_FORM_ID::kSCEN)) {
                    wrong(std::format("called on a {}", className(scene)));
                    return;
                }
                if (!(scene->niFlags.flags & std::to_underlying(RE::BGSScene::BOOL_BITS::kInheritedPhases))) {
                    wrong(std::format("scene {:08X} has no kInheritedPhases after it", scene->GetFormID()));
                }
                if (const auto* source = scene->templateScene) {
                    ++counts.templated;
                    std::uint32_t inheritable = 0;
                    for (const auto* phase : source->phases) {
                        inheritable += phase && (phase->phaseFlags & 5) == 5 ? 1 : 0;
                    }
                    if (scene->phases.size() < inheritable) {
                        wrong(std::format("scene {:08X} has {} phases, its template {} inheritable", scene->GetFormID(), scene->phases.size(), inheritable));
                    } else if (inheritable) {
                        ++counts.copied;
                    }
                }
            });
        }

        Step inheritStep(Context& ctx)
        {
            auto& watch = re::installWatch(inheritSpec(), true);
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            auto& counts = inheritCounts();
            ctx.note("CopyInheritedPhasesAndActions",
                std::format("{} calls, {} on scenes with a template, {} of them with inherited phases, {} wrong",
                    watch.calls(),
                    counts.templated.load(),
                    counts.copied.load(),
                    counts.wrong.load()));
            if (watch.calls() == 0) {
                return Step::fail("no call while the data loaded");
            }
            if (counts.wrong.load()) {
                const std::scoped_lock lock(counts.lock);
                return Step::fail(counts.firstWrong);
            }
            return Step::pass(counts.templated.load() ? "" : "no scene with a template was set up");
        }

        // ---------------------------------------------------------------- worlda-patrol-points

        // PatrolActorPackageData's fields (the constructor's and SetCurrentReference's): the actor's handle, the patrol
        // points, the loop's restart index, a flag (SetCurrentReference reserves and StartAtNearestPoint wraps only with
        // it set), forward, the current index
        constexpr std::size_t PATROL_ACTOR = offsetof(RE::PatrolActorPackageData, actor);
        constexpr std::size_t PATROL_POINTS = offsetof(RE::PatrolActorPackageData, points);
        constexpr std::size_t PATROL_LOOP_START = offsetof(RE::PatrolActorPackageData, loopStart);
        constexpr std::size_t PATROL_RESERVE = offsetof(RE::PatrolActorPackageData, loops);
        constexpr std::size_t PATROL_FORWARD = offsetof(RE::PatrolActorPackageData, forward);
        constexpr std::size_t PATROL_CURRENT = offsetof(RE::PatrolActorPackageData, currentIndex);

        struct PatrolRun
        {
            RE::ObjectRefHandle settler;
            std::array<RE::ObjectRefHandle, 3> points;
            std::uint32_t waited = 0;
        };

        /**
         * The patrol-in-use extra on a point, by its type and RTTI; null without one.
         */
        RE::BSExtraData* inUseExtra(RE::TESObjectREFR& a_point)
        {
            auto* extra = a_point.extraList ? a_point.extraList->GetByType(RE::EXTRA_DATA_TYPE::kPatrolRefInUseData) : nullptr;
            return extra && className(extra) == "ExtraPatrolRefInUseData" ? extra : nullptr;
        }

        std::uint32_t& inUseUser(RE::BSExtraData& a_extra)
        {
            return static_cast<RE::ExtraPatrolRefInUseData&>(a_extra).userID;
        }

        /**
         * A PatrolActorPackageData of the probe's own, made by the engine's constructor and given the settler and the
         * three points; the engine's destructor (ClearReservedPatrolRef, the array freed) undoes it.
         */
        struct PatrolData
        {
            std::byte* memory = nullptr;

            PatrolData(RE::Actor& a_actor, const std::array<RE::ObjectRefHandle, 3>& a_points)
            {
                static REL::Relocation<void* (*)(void*)> construct{ REL::VariantID(100634, 2235045, 0xFD9F40) };
                memory = static_cast<std::byte*>(RE::malloc(0x40));
                if (!memory) {
                    return;
                }
                std::memset(memory, 0, 0x40);
                construct(memory);
                *reinterpret_cast<RE::ObjectRefHandle*>(memory + PATROL_ACTOR) = a_actor.GetHandle();
                auto& points = *reinterpret_cast<RE::BSTArray<RE::ObjectRefHandle>*>(memory + PATROL_POINTS);
                for (const auto& point : a_points) {
                    points.push_back(point);
                }
                *reinterpret_cast<std::uint32_t*>(memory + PATROL_LOOP_START) = 0;
                memory[PATROL_RESERVE] = std::byte{ 1 };
                memory[PATROL_FORWARD] = std::byte{ 1 };
                *reinterpret_cast<std::uint32_t*>(memory + PATROL_CURRENT) = 0;
            }

            PatrolData(const PatrolData&) = delete;
            PatrolData& operator=(const PatrolData&) = delete;

            ~PatrolData()
            {
                if (memory) {
                    static REL::Relocation<void (*)(void*)> destroy{ REL::VariantID(1150749, 2235046, 0xFD9FA0) };
                    destroy(memory);
                    RE::free(memory);
                }
            }

            RE::PatrolActorPackageData& data() const
            {
                return *reinterpret_cast<RE::PatrolActorPackageData*>(memory);
            }
        };

        /**
         * The probe's patrol: GetPatrolRefCanBeUsedBy on a free point, then SetCurrentReference(1) / (2) reserve and
         * release points (the engine's ExtraPatrolRefInUseData, by RTTI, naming the settler), a non-actor user frees a
         * point, and StartAtNearestPoint walks the points through the engine's GetPatrolRefCanBeUsedBy and
         * SetCurrentReference (watched) and leaves one point reserved.
         */
        std::string patrolChecks(Context& ctx, RE::Actor& a_settler, std::array<RE::TESObjectREFR*, 3>& a_points)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto canUse = [](RE::TESObjectREFR* a_point, RE::TESObjectREFR* a_by) {
                return a_point->extraList && a_point->extraList->GetPatrolRefCanBeUsedBy(a_by);
            };
            const auto reservedBySettler = [&](RE::TESObjectREFR* a_point) {
                auto* extra = inUseExtra(*a_point);
                return extra && inUseUser(*extra) == a_settler.GetFormID() && !canUse(a_point, player) && canUse(a_point, &a_settler);
            };
            std::string bad;
            if (!canUse(a_points[0], &a_settler) || !canUse(a_points[0], player)) {
                bad += " GetPatrolRefCanBeUsedBy is false for a point no one uses";
            }
            PatrolData patrol(a_settler, { a_points[0]->GetHandle(), a_points[1]->GetHandle(), a_points[2]->GetHandle() });
            if (!patrol.memory) {
                return bad + " set up: no memory for the patrol";
            }
            auto& data = patrol.data();
            const bool firstReserved = data.SetCurrentReference(1, true) && reservedBySettler(a_points[1]) && canUse(a_points[0], player) && canUse(a_points[2], player);
            const bool moved = data.SetCurrentReference(2, true) && reservedBySettler(a_points[2]) && canUse(a_points[1], player);
            // from point 2, wrapping: the walk takes the first usable point, 0, and SetCurrentReference moves the
            // reservation there (the reserve flag set)
            const auto watches = installAll(ctx, { patrolUseSpec(), patrolSetSpec() });
            for (auto* watch : watches) {
                watch->clear();
            }
            data.StartAtNearestPoint(a_points[0]->data.location, true, true);
            const bool setSeen = sawArg(*watches[1], 0, asArg(patrol.memory));
            bool useSeen = false;
            for (const auto& call : watches[0]->recent()) {
                for (auto* point : a_points) {
                    useSeen = useSeen || (call.args[0] == asArg(point->extraList.get()) && call.args[1] == asArg(&a_settler));
                }
            }
            std::uint32_t reserved = 0;
            RE::TESObjectREFR* held = nullptr;
            std::string which;
            for (std::size_t i = 0; i < a_points.size(); ++i) {
                if (reservedBySettler(a_points[i])) {
                    ++reserved;
                    held = a_points[i];
                    which += std::format(" {}", i);
                }
            }
            // a user that isn't an actor frees the point: the engine clears the user
            bool nonActorFrees = false;
            if (auto* extra = held ? inUseExtra(*held) : nullptr) {
                inUseUser(*extra) = a_points[held == a_points[1] ? 0 : 1]->GetFormID();
                nonActorFrees = canUse(held, player) && inUseUser(*extra) == 0;
            }
            ctx.note("patrol",
                std::format("SetCurrentReference(1) reserved point 1 {}, (2) moved it to point 2 {}; StartAtNearestPoint: the engine's SetCurrentReference {}, "
                            "GetPatrolRefCanBeUsedBy on a point for the settler {}, reserved after:{} (0 expected); a non-actor user freed the point {}",
                    firstReserved,
                    moved,
                    setSeen,
                    useSeen,
                    which.empty() ? std::string(" none") : which,
                    nonActorFrees));
            if (!firstReserved) {
                bad += " SetCurrentReference(1, true) didn't reserve point 1 alone for the settler";
            }
            if (!moved) {
                bad += " SetCurrentReference(2, true) didn't move the reservation to point 2";
            }
            if (!setSeen || !useSeen) {
                bad += " StartAtNearestPoint didn't run the patrol's SetCurrentReference and GetPatrolRefCanBeUsedBy";
            }
            if (reserved != 1) {
                bad += std::format(" StartAtNearestPoint left {} points reserved", reserved);
            }
            if (held && !nonActorFrees) {
                bad += " GetPatrolRefCanBeUsedBy didn't free a point whose user isn't an actor";
            }
            return bad;
        }

        Step patrolStep(Context& ctx)
        {
            auto& run = ctx.state<PatrolRun>();
            const auto finish = [&](Step a_step) {
                for (auto& point : run.points) {
                    removeRef(ctx, point);
                }
                removeSettler(ctx, run.settler);
                return a_step;
            };
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                for (std::size_t i = 0; i < run.points.size(); ++i) {
                    run.points[i] = placeAt(ctx, TOOLBOX, 200.0f + 200.0f * static_cast<float>(i), 120.0f);
                }
                const bool placed = run.settler && std::ranges::all_of(run.points, [](const RE::ObjectRefHandle& a_point) {
                    return static_cast<bool>(a_point);
                });
                return placed ? Step::next() : finish(Step::fail("the settler or the points weren't placed"));
            }
            auto* settler = actorOf(run.settler);
            std::array<RE::TESObjectREFR*, 3> points{ refOf(run.points[0]), refOf(run.points[1]), refOf(run.points[2]) };
            const bool pointsReady = std::ranges::all_of(points, [](RE::TESObjectREFR* a_point) {
                return a_point && a_point->extraList;
            });
            if (!ready(settler) || !pointsReady) {
                return ++run.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("set up: the settler got no AI or 3D, or a point no extra list"));
            }
            const auto bad = patrolChecks(ctx, *settler, points);
            return finish(bad.empty() ? Step::pass() : Step::fail(bad));
        }
    }

    REBENCH_PROBE("R16a", "worlda-cell-grid", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 5,
            .description = "TESObjectCELL::GetDataXandY on the player's exterior cell against the grid of the player's position and the cell's exterior data" },
        cellGridStep);

    REBENCH_PROBE("R16a", "worlda-actor-path", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "Actor::GetTraversalFlags on a settler and the player against the race bits (each flipped for one call), IsAllowedToSwim and "
                           "DoesFloat; Actor::BuildRequestForAnalysisOnly fills a request of the probe's own: the traversal the engine's GetTraversalFlags "
                           "call gave (watched), the goal, radius and start" },
        actorPathStep);

    REBENCH_PROBE("R16a", "worlda-actor-combat", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + FIGHT_FRAMES + 20,
            .description = "Two settlers of the probe's own fight: Actor::DoesStrafe and TESIdleManager::HasAction as the engine asks them (watched), "
                           "against a human's strafing movement and the same question asked again; HasAction on a settler, the player and a toolbox" },
        actorCombatStep);

    REBENCH_PROBE("R16a", "worlda-worn-removal", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 40,
            .description = "A settler's worn armor taken off (ActorEquipManager::UnequipObject): Actor::RemoveActorWornItem's handle and stack give that "
                           "armor (GetEquippedItemData, tested); the armor removed (BGSInventoryList::RemoveItem, tested): "
                           "BGSInventoryInterface::HandleItemRemoval names the settler, the index and the list's size left" },
        wornRemovalStep);

    REBENCH_PROBE("R16a", "worlda-tint-contiguous", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BGSCharacterTint::Entries::MakeContiguous with the player's race template: one entry per template entry from empty, "
                           "each pointing at its template; a copy of the player's tints (CopyFrom, tested) kept and completed; null groups do nothing" },
        tintStep);

    REBENCH_PROBE("R16a", "worlda-quest-start", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2 * QUEST_FRAMES + 20,
            .description = "MS07cPostQuestTapes started and shut down (BGSStoryTeller) with its forced alias 0 pointed at a toolbox of the probe's own: "
                           "TESQuest::FindRefsForAlias finds the toolbox, which the alias then holds (GetAliasedRef, tested); ReserveAliasedForms(true) from "
                           "the fill and (false) from the shutdown; FinishedLoadingQuestReferences from StartUp's promote task; BGSBaseAlias::LinkToAlias where "
                           "the start reaches it (watched). The alias's forced reference and the toolbox are put back" },
        questStartStep);

    REBENCH_PROBE("R16a", "worlda-alias-links", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "A running alias filled from another quest's alias: BGSBaseAlias::UpdateLinkedAliases as ForceRefIntoAlias runs it (watched), "
                           "LinkToAlias and UpdateLinkedAliases called directly bring the source's toolbox into the linked alias (GetAliasedRef, tested)" },
        aliasLinksStep);

    REBENCH_PROBE("R16a", "worlda-quest-branch", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESQuest::RemoveBranch on a quest's dialogue branch: the other type and null leave it, the call takes it out "
                           "(GetTopicArray, tested); AddBranch and AddTopic (tested) put it back" },
        questBranchStep);

    REBENCH_PROBE("R16a", "worlda-scene-restart", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 260,
            .description = "BGSScene::RestartAllCurrentPhaseActions starts each running timer again (its duration reset); RestartActiveActionForAlias does "
                           "nothing for an empty alias, runs from ForceRefIntoAlias (watched) and with a reference gives the scene to its actors "
                           "(AddorRemoveSceneOnActors, watched) and clears kPhaseActionDone" },
        sceneRestartStep);

    REBENCH_PROBE("R16a", "worlda-scene-inherit", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "BGSScene::CopyInheritedPhasesAndActions as the data load runs it (watched from plugin load): on scenes, kInheritedPhases "
                           "set after, a templated scene with at least its template's inheritable phases",
            .atLoad = installInherit },
        inheritStep);

    REBENCH_PROBE("R16a", "worlda-patrol-points", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "A patrol of the probe's own (the engine's PatrolActorPackageData constructor, a settler, three toolboxes): "
                           "ExtraDataList::GetPatrolRefCanBeUsedBy, PatrolActorPackageData::SetCurrentReference reserving points (the engine's "
                           "ExtraPatrolRefInUseData by RTTI) and StartAtNearestPoint through the engine's calls of both (watched)" },
        patrolStep);
}
