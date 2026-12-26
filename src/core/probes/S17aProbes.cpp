// Slice S17a: what the VR mods hard-code of S17. Animation sub-graphs and the clip generator; actor, world-space, event,
// response, mod and player functions; Havok constraint data, collision filters, character proxies and contact manifolds.
// The probes that need something in the world place it themselves and delete it again; VR-only ones are under #ifdef.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <numbers>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID ANIM_PISTOL = 0x4822; // the 10mm pistol
        const RE::BGSEquipIndex ANIM_MAIN_HAND{ 0 };

        RE::IO_TASK_PRIORITY animPriority()
        {
            // the priority VR mods pass for a load they wait on
            return static_cast<RE::IO_TASK_PRIORITY>(3);
        }

        std::string animRtti(const void* a_object)
        {
            const auto name = re::rttiName(a_object);
            return name ? name->name : std::string("<none>");
        }

        RE::MiddleHighProcessData* animMiddleHigh(RE::Actor& a_actor)
        {
            return a_actor.currentProcess ? a_actor.currentProcess->middleHigh : nullptr;
        }

        bool animHasSubManager(const RE::BSAnimationGraphManager& a_manager, const RE::BSAnimationGraphManager* a_dependent, bool& a_flag)
        {
            for (const auto& entry : a_manager.subManagers) {
                if ((entry.ptrAndFlagsStorage & ~std::uint64_t{ 1 }) == reinterpret_cast<std::uint64_t>(a_dependent)) {
                    a_flag = (entry.ptrAndFlagsStorage & 1) != 0;
                    return true;
                }
            }
            return false;
        }

        // The player's weapon, the pistol when the main hand has none (added and equipped: lasting, which is fine). Not a
        // forced equip: that locks the pistol in the hand, and no later probe can equip another.
        bool animEnsureWeapon(RE::PlayerCharacter& a_player)
        {
            if (a_player.GetCurrentWeapon(ANIM_MAIN_HAND).object) {
                return true;
            }
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(ANIM_PISTOL);
            a_player.AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const RE::BGSObjectInstance instance(pistol, nullptr);
            RE::ActorEquipManager::GetSingleton()->EquipObject(&a_player, instance, 0, 1, nullptr, false, false, false, true, false);
            return false;
        }

        /**
         * The player's weapon sub-graphs through the keyword functions, IsWeaponAnimationChangeNecessary and both
         * loaded-queries. Empty when they agree; the answer of each is a note.
         */
        std::string checkWeaponSubgraphs(Context& ctx, RE::PlayerCharacter& a_player)
        {
            auto* middleHigh = animMiddleHigh(a_player);
            if (!middleHigh || !middleHigh->animationGraphManager) {
                return "the player has no middle-high process or graph manager";
            }
            // the keyword holder of a base form is the form's own BGSKeywordForm: a C++ cast finds the same object
            auto* weapon = static_cast<RE::TESObjectWEAP*>(a_player.GetCurrentWeapon(ANIM_MAIN_HAND).object);
            if (!weapon) {
                return "the player holds no weapon";
            }
            RE::BSScrapArray<RE::IKeywordFormBase*> itemKeywords;
            RE::BGSObjectInstance baseItem(weapon, nullptr);
            RE::MiddleHighUtil::AddItemToTargetKeywords(baseItem, itemKeywords);
            auto* expected = static_cast<RE::IKeywordFormBase*>(static_cast<RE::BGSKeywordForm*>(weapon));
            ctx.note("item keywords", std::format("{} ({})", itemKeywords.size(), itemKeywords.empty() ? "" : animRtti(itemKeywords[0])));
            if (itemKeywords.size() != 1 || itemKeywords[0] != expected) {
                return "AddItemToTargetKeywords didn't add the weapon's own keyword form";
            }
            RE::BSScrapArray<RE::IKeywordFormBase*> actorKeywords;
            RE::MiddleHighUtil::AddActorWeaponsToTargetKeywords(a_player, actorKeywords);
            ctx.note("actor weapon keywords", std::to_string(actorKeywords.size()));
            if (actorKeywords.empty()) {
                return "AddActorWeaponsToTargetKeywords added nothing for an armed player";
            }
            for (auto* keywords : actorKeywords) {
                if (!keywords || !re::rttiName(keywords)) {
                    return "AddActorWeaponsToTargetKeywords added something without RTTI";
                }
            }
            // the current weapon sub-graphs are what the weapons pick; a made-up one isn't
            const auto& current = middleHigh->currentWeaponSubGraphID;
            ctx.note("current weapon sub-graphs", std::format("{} ({:X})", current.size(), current.empty() ? 0 : current[0].identifier));
            if (RE::IsWeaponAnimationChangeNecessary(a_player, current)) {
                return "IsWeaponAnimationChangeNecessary asks for a change against the current sub-graphs";
            }
            RE::BSTSmallArray<RE::SubgraphIdentifier, 2> madeUp;
            madeUp.push_back(RE::SubgraphIdentifier{ 0x5EB0C4A7 });
            if (!RE::IsWeaponAnimationChangeNecessary(a_player, madeUp)) {
                return "IsWeaponAnimationChangeNecessary is content with a made-up sub-graph";
            }
            // each graph's view of each handle set, against the manager-wide answer
            auto& manager = middleHigh->animationGraphManager;
            auto* swap = RE::BSBehaviorGraphSwapSingleton::GetSingleton();
            auto priority = animPriority();
            std::string matrix;
            for (auto& handles : middleHigh->subGraphHandles) {
                const bool all = RE::AnimationSystemUtils::IsAnimationSubGraphLoaded(manager, handles, priority);
                bool each = true;
                for (std::uint32_t j = 0; j < handles.size() && j < manager->graph.size(); ++j) {
                    auto* graph = manager->graph[j].get();
                    const auto state = graph ? swap->IsSubGraphLoaded(*graph, handles[j], priority) : 0;
                    matrix += std::format("{}{}", j ? "," : (matrix.empty() ? "" : " "), state);
                    each &= state == 2;
                }
                matrix += all ? "=loaded" : "=not";
                if (all && !each) {
                    return "IsAnimationSubGraphLoaded says loaded where a graph's own IsSubGraphLoaded doesn't";
                }
            }
            ctx.note("sub-graph states", matrix);
            auto* firstGraph = manager->graph.empty() ? nullptr : manager->graph[0].get();
            if (!firstGraph) {
                return "the player's manager has no graph";
            }
            RE::SubgraphHandle madeUpHandle{ 0x5EB0C4A75EB0C4A7 };
            if (swap->IsSubGraphLoaded(*firstGraph, madeUpHandle, priority) != 0) {
                return "IsSubGraphLoaded knows a made-up handle";
            }
            const auto identifier = current.empty() ? 0 : current[0].identifier;
            if (swap->GetClipGeneratorBinding(*firstGraph, identifier, "REBenchNoSuchClip") != nullptr) {
                return "GetClipGeneratorBinding found a clip that doesn't exist";
            }
            RE::BSTSmallArray<RE::SubgraphHandle, 2> none;
            RE::AnimationSystemUtils::ReleaseSubGraph(manager, none);
            return {};
        }
    }

    // The player's weapon sub-graphs: the keyword functions give the weapon's own keyword form (by a C++ cast), the
    // current sub-graphs need no change while a made-up one does, and the manager-wide loaded-query agrees with each
    // graph's own. Equips the 10mm pistol when the player holds no weapon.
    REBENCH_PROBE("S17a", "weapon-subgraphs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "MiddleHighUtil's target keywords, IsWeaponAnimationChangeNecessary, IsAnimationSubGraphLoaded against BSBehaviorGraphSwapSingleton::IsSubGraphLoaded",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                animEnsureWeapon(player);
                return Step::next();
            }
            // the weapon's graph swaps in over some frames after an equip: the sub-graphs of the weapon before stay current
            // until it has
            auto* middleHigh = animMiddleHigh(player);
            if (ctx.step() < 300 && (!middleHigh || middleHigh->currentWeaponSubGraphID.empty() || !player.GetCurrentWeapon(ANIM_MAIN_HAND).object ||
                                        RE::IsWeaponAnimationChangeNecessary(player, middleHigh->currentWeaponSubGraphID))) {
                return Step::next();
            }
            const auto error = checkWeaponSubgraphs(ctx, player);
            return error.empty() ? Step::pass("the keywords, the change check and both loaded-queries agree") : Step::fail(error);
        });

    namespace
    {
        struct HolderState
        {
            alignas(8) std::byte storage[2][0x18]{};
            RE::SimpleAnimationGraphManagerHolder* holder[2]{};
            std::uint32_t projects = 0;
            std::uint32_t phaseStep = 0;
            int phase = 0;
            RE::BSTSmallArray<RE::SubgraphHandle, 2> handles;
            RE::BSTSmallArray<RE::SubgraphIdentifier, 2> identifiers;
        };

        // A loading task points back at its holder: the holders live in a static, never in ctx.state, and are destroyed
        // only once their task is done (a holder left loading is leaked, not freed under the task).
        HolderState g_holders;

        void animDestroyHolders()
        {
            for (auto*& holder : g_holders.holder) {
                if (holder && holder->IsAnimationLoadingComplete()) {
                    holder->Destruct();
                    holder = nullptr;
                }
            }
        }

        /**
         * Two holders made in the static storage: what the constructor leaves, then a background manager per holder
         * for the player's own graph projects.
         */
        std::string startHolders(Context& ctx, RE::PlayerCharacter& a_player)
        {
            RE::BSScrapArray<RE::BSStaticStringT<260>> projects;
            if (!a_player.PopulateGraphProjectsToLoad(a_player.Get3D(), projects) || projects.empty()) {
                return "the player gives no graph projects";
            }
            g_holders.projects = projects.size();
            ctx.note("graph projects", std::format("{}: {}", projects.size(), projects[0].c_str()));
            for (std::uint32_t i = 0; i < 2; ++i) {
                auto* holder = RE::SimpleAnimationGraphManagerHolder::Construct(g_holders.storage[i]);
                if (static_cast<void*>(holder) != static_cast<void*>(g_holders.storage[i])) {
                    return "Construct returned another address";
                }
                g_holders.holder[i] = holder;
                if (animRtti(holder) != "SimpleAnimationGraphManagerHolder") {
                    return std::format("the constructed holder's RTTI says {}", animRtti(holder));
                }
                if (holder->animationGraphManager || holder->loadingTask || !holder->IsAnimationLoadingComplete()) {
                    return "a new holder has a manager or an unfinished task";
                }
                if (!holder->CreateBackgroundSimpleManager(projects, animPriority())) {
                    return "CreateBackgroundSimpleManager made no task";
                }
                if (holder->IsAnimationLoadingComplete() && !holder->animationGraphManager) {
                    return "the task is done at once without a manager";
                }
            }
            return {};
        }

        /**
         * The loaded managers: one graph per project, an update, the false paths of SetTargets, and one manager made
         * the other's dependent and taken off again (read back in subManagers).
         */
        std::string checkManagers(Context& ctx)
        {
            auto& a = g_holders.holder[0]->animationGraphManager;
            auto& b = g_holders.holder[1]->animationGraphManager;
            if (!a || !b) {
                return "a finished task left no manager";
            }
            ctx.note("graphs", std::format("{} for {} projects", a->graph.size(), g_holders.projects));
            if (a->graph.size() != g_holders.projects) {
                return "the manager hasn't a graph per project";
            }
            if (!g_holders.holder[0]->UpdateAnimationGraphManager(1.0f / 60.0f)) {
                return "UpdateAnimationGraphManager refused a holder with a manager";
            }
            RE::BSScrapArray<RE::NiAVObject*> targets;
            if (a->SetTargets(targets, true)) {
                return "SetTargets took fewer targets than graphs";
            }
            for (std::uint32_t i = 0; i < a->graph.size(); ++i) {
                targets.push_back(nullptr);
            }
            if (a->SetTargets(targets, true)) {
                return "SetTargets took null targets";
            }
            // the true path on the other manager: a node of the probe's per graph. The nodes stay alive (never freed):
            // a graph keeps its target.
            static std::vector<RE::NiPointer<RE::NiNode>> nodes;
            RE::BSScrapArray<RE::NiAVObject*> own;
            for (std::uint32_t i = 0; i < b->graph.size(); ++i) {
                own.push_back(nodes.emplace_back(new RE::NiNode(0)).get());
            }
            const bool set = b->SetTargets(own, false);
            const bool again = b->SetTargets(own, false);
            ctx.note("SetTargets with nodes", std::format("{} graphs: {}, the same again {}", b->graph.size(), set, again));
            if (!set) {
                return "SetTargets refused a node per graph";
            }
            bool flag = false;
            const auto before = a->subManagers.size();
            if (!a->AddDependentManager(b, false) || !animHasSubManager(*a, b.get(), flag) || flag) {
                return "AddDependentManager didn't list the dependent (without the channel flag)";
            }
            if (!a->AddDependentManager(b, false) || a->subManagers.size() != before + 1) {
                return "a second AddDependentManager listed it twice";
            }
            if (!a->RemoveDependentManager(b) || animHasSubManager(*a, b.get(), flag) || a->subManagers.size() != before) {
                return "RemoveDependentManager left it listed";
            }
            if (a->RemoveDependentManager(b)) {
                return "RemoveDependentManager took off one that wasn't there";
            }
            return {};
        }

        /**
         * The weapon's sub-graphs asked for on the probe's own manager, as a VR mod does: the handles it gives become
         * loaded in each graph's own view, and ReleaseSubGraph lets them go.
         */
        std::string requestSubgraphs(Context& ctx, RE::PlayerCharacter& a_player)
        {
            const auto weapon = a_player.GetCurrentWeapon(ANIM_MAIN_HAND);
            RE::BGSObjectInstance item(weapon.object, weapon.instanceData.get());
            RE::BSScrapArray<RE::IKeywordFormBase*> keywords;
            RE::MiddleHighUtil::AddItemToTargetKeywords(item, keywords);
            std::int32_t role = 1; // the weapon role
            auto priority = animPriority();
            auto& manager = *g_holders.holder[0]->animationGraphManager;
            if (!RE::BGSAnimationSystemUtils::RequestAnimationSubGraph(a_player, manager, role, keywords, priority, g_holders.handles, g_holders.identifiers)) {
                return "RequestAnimationSubGraph refused the player's weapon";
            }
            ctx.note("requested", std::format("{} handles, {} identifiers", g_holders.handles.size(), g_holders.identifiers.size()));
            if (g_holders.handles.empty() || g_holders.identifiers.empty()) {
                return "RequestAnimationSubGraph gave no handle";
            }
            return {};
        }

        std::string animGraphStates(RE::BSAnimationGraphManager& a_manager)
        {
            auto* swap = RE::BSBehaviorGraphSwapSingleton::GetSingleton();
            auto priority = animPriority();
            std::string states;
            for (std::uint32_t j = 0; j < g_holders.handles.size() && j < a_manager.graph.size(); ++j) {
                auto* graph = a_manager.graph[j].get();
                states += std::format("{}{}", j ? "," : "", graph ? swap->IsSubGraphLoaded(*graph, g_holders.handles[j], priority) : 9u);
            }
            return states;
        }
    }

    // A SimpleAnimationGraphManagerHolder made in the probe's storage, as ROCK makes one: a background manager for the
    // player's graph projects, its graphs per project, its update, dependents, a weapon sub-graph asked for and
    // released, and the destructor letting the manager go (its count drops by one).
    REBENCH_PROBE("S17a", "graph-holder", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1800,
            .description = "SimpleAnimationGraphManagerHolder Construct/Destruct/CreateBackgroundSimpleManager/IsAnimationLoadingComplete, UpdateAnimationGraphManager, "
                           "BSAnimationGraphManager dependents and SetTargets, RequestAnimationSubGraph, IsAnimationSubGraphLoaded, ReleaseSubGraph",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& s = g_holders;
            const auto fail = [&](std::string a_error) {
                animDestroyHolders();
                return Step::fail(std::move(a_error));
            };
            if (ctx.step() == 0) {
                if (s.holder[0] || s.holder[1]) {
                    return Step::fail("an earlier run's holder is still loading");
                }
                s.projects = 0;
                s.phase = 0;
                s.phaseStep = 0;
                s.handles.clear();
                s.identifiers.clear();
                animEnsureWeapon(player);
                return Step::next();
            }
            switch (s.phase) {
            case 0: // the weapon in hand
                if (!player.GetCurrentWeapon(ANIM_MAIN_HAND).object && ctx.step() < 300) {
                    return Step::next();
                }
                if (auto error = startHolders(ctx, player); !error.empty()) {
                    return fail(error);
                }
                s.phase = 1;
                s.phaseStep = ctx.step();
                return Step::next();
            case 1: // the background managers
                if (!s.holder[0]->IsAnimationLoadingComplete() || !s.holder[1]->IsAnimationLoadingComplete()) {
                    return ctx.step() - s.phaseStep < 600 ? Step::next() : fail("the background managers didn't load in 600 frames");
                }
                ctx.note("managers loaded after", std::format("{} frames", ctx.step() - s.phaseStep));
                if (auto error = checkManagers(ctx); !error.empty()) {
                    return fail(error);
                }
                if (auto error = requestSubgraphs(ctx, player); !error.empty()) {
                    return fail(error);
                }
                s.phase = 2;
                s.phaseStep = ctx.step();
                return Step::next();
            case 2: { // the weapon sub-graph
                auto& manager = s.holder[0]->animationGraphManager;
                auto priority = animPriority();
                if (!RE::AnimationSystemUtils::IsAnimationSubGraphLoaded(manager, s.handles, priority)) {
                    return ctx.step() - s.phaseStep < 600 ? Step::next() : fail(std::format("the sub-graph didn't load in 600 frames ({})", animGraphStates(*manager)));
                }
                const auto loaded = animGraphStates(*manager);
                ctx.note("graph states when loaded", loaded);
                if (loaded.find_first_not_of("2,") != std::string::npos) {
                    return fail("IsAnimationSubGraphLoaded says loaded where a graph's own IsSubGraphLoaded doesn't");
                }
                auto* middleHigh = animMiddleHigh(player);
                if (middleHigh && !middleHigh->currentWeaponSubGraphID.empty()) {
                    ctx.note("identifier vs the player's", std::format("{:X} / {:X}", s.identifiers[0].identifier, middleHigh->currentWeaponSubGraphID[0].identifier));
                }
                RE::AnimationSystemUtils::ReleaseSubGraph(manager, s.handles);
                ctx.note("graph states after release", animGraphStates(*manager));
                // the destructor lets the manager go: a kept reference sees the count drop by one
                RE::BSTSmartPointer<RE::BSAnimationGraphManager> kept = manager;
                const auto count = kept->QRefCount();
                s.holder[0]->Destruct();
                s.holder[0] = nullptr;
                ctx.note("after Destruct", std::format("count {} to {}, RTTI {}", count, kept->QRefCount(), animRtti(s.storage[0])));
                if (kept->QRefCount() != count - 1) {
                    return fail("Destruct didn't release the manager");
                }
                animDestroyHolders();
                return Step::pass("a background holder loads, its manager takes and drops a dependent, a weapon sub-graph loads in it, and it is destroyed");
            }
            default:
                return fail("no such phase");
            }
        });

    // TESIdleManager: each root idle's behavior graph name has a root, the same one in upper case (the map ignores
    // case), and a made-up name has none. The player's overrides are only noted (an unmodded player may have none).
    REBENCH_PROBE("S17a", "idle-roots", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESIdleManager::GetSingleton, GetIdleAnimRoot by the root idles' behavior graph names, GetIdleAnimRootOverrides",
        },
        [](Context& ctx) -> Step {
            auto* manager = RE::TESIdleManager::GetSingleton();
            if (!manager) {
                return Step::fail("no TESIdleManager");
            }
            std::vector<std::string> names;
            {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock locker(lock.get());
                if (!forms) {
                    return Step::fail("no form map");
                }
                for (const auto& [id, form] : *forms) {
                    if (form && form->GetFormType() == RE::ENUM_FORM_ID::kIDLE) {
                        auto* idle = static_cast<RE::TESIdleForm*>(form);
                        const char* name = idle->behaviorGraphName.c_str();
                        if (!idle->parentIdle && name && *name) {
                            names.emplace_back(name);
                        }
                    }
                }
            }
            std::uint32_t found = 0;
            std::string missing;
            for (const auto& name : names) {
                auto* root = manager->GetIdleAnimRoot(name.c_str());
                if (!root) {
                    missing = name;
                    continue;
                }
                ++found;
                std::string upper = name;
                std::ranges::transform(upper, upper.begin(), [](char c) {
                    return static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                });
                if (manager->GetIdleAnimRoot(upper.c_str()) != root) {
                    return Step::fail(std::format("'{}' in upper case finds another root", name));
                }
            }
            ctx.note("root idles", std::format("{} with a root of {}{}", found, names.size(), missing.empty() ? "" : ", none for " + missing));
            if (found == 0) {
                return Step::fail("no root idle's graph name has a root");
            }
            if (manager->GetIdleAnimRoot("REBenchNoSuchBehavior") || manager->GetIdleAnimRoot("") || manager->GetIdleAnimRoot(nullptr)) {
                return Step::fail("a made-up, empty or null name has a root");
            }
            RE::BSScrapArray<RE::IDLE_ANIM_ROOT*> roots;
            const bool any = manager->GetIdleAnimRootOverrides(*RE::PlayerCharacter::GetSingleton(), roots);
            ctx.note("player's overrides", std::format("{} ({} roots)", any, roots.size()));
            if (any == roots.empty()) {
                return Step::fail("GetIdleAnimRootOverrides' answer and its roots disagree");
            }
            return Step::pass("the root idles' names find their roots, without case; a made-up one finds none");
        });

    namespace
    {
        // The addresses hkbClipGenerator.h binds, from the same IDs.
        std::pair<std::uintptr_t, std::uintptr_t> clipGeneratorAddresses()
        {
#ifdef ENABLE_FALLOUT_VR
            return { REL::Offset(0x192D0D0).address(), REL::Offset(0x192D9A0).address() };
#else
            return { REL::RelocationID(935260, 2261061).address(), REL::RelocationID(1091200, 2261065).address() };
#endif
        }
    }

    // hkbClipGenerator's Update and Generate are its vtable's slots 8 and 23 (the IDs of hkbClipGenerator.h, read
    // here again): the bound addresses are the functions the engine's own vtable calls.
    REBENCH_PROBE("S17a", "clip-generator-slots", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 1,
            .description = "hkbClipGenerator::Update and Generate are the vtable's slots 8 and 23",
        },
        [](Context& ctx) -> Step {
            const auto* table = reinterpret_cast<const std::uintptr_t*>(RE::VTABLE::hkbClipGenerator[0].address());
            const auto [update, generate] = clipGeneratorAddresses();
            ctx.note("slots", std::format("8 {:X} 23 {:X}", table[8] - REL::Module::get().base(), table[23] - REL::Module::get().base()));
            if (table[8] != update || table[23] != generate) {
                return Step::fail("the bound addresses aren't the vtable's slots");
            }
            return Step::pass("Update and Generate are the vtable's slots 8 and 23");
        });
}

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t PISTOL = 0x4822; // 10mm pistol
        constexpr std::uint32_t COMMONWEALTH = 0x3C;
        constexpr std::uint32_t PLACING_FRAMES = 900;

        std::string misc_className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no RTTI" : "null";
        }

        /**
         * What the game's own condition function answers for a_subject with one integer parameter; NaN without it.
         */
        float misc_askCondition(const std::string_view a_name, RE::TESObjectREFR* a_subject, std::uintptr_t a_param)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && a_name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = a_subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, reinterpret_cast<void*>(a_param), reinterpret_cast<void*>(a_param), answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        // A settler placed in front of the player, ready once its AI and 3D are there.
        struct MiscActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler on the first call, then waits for its 3D and process. Null while it waits; "" once ready; else an error.
         */
        std::optional<std::string> misc_findActor(Context& ctx, MiscActor& placed)
        {
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                placed.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && placed.actor->Get3D() && placed.actor->biped) {
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return "the settler's AI never ran";
            }
            return std::nullopt;
        }

        Step misc_finish(Context& ctx, MiscActor& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
        }

        template <class Check>
        Step misc_withActor(Context& ctx, MiscActor& placed, Check check)
        {
            const auto found = misc_findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return misc_finish(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : misc_finish(ctx, placed, std::move(answer));
        }

        template <class Event>
        class MiscListener : public RE::BSTEventSink<Event>
        {
        public:
            MiscListener(RE::BSTEventSource<Event>& a_source, std::function<void(const Event&)> a_handler)
                : _source(a_source),
                  _handler(std::move(a_handler))
            {
                _source.RegisterSink(this);
            }

            ~MiscListener() override
            {
                _source.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                _handler(a_event);
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            RE::BSTEventSource<Event>& _source;
            std::function<void(const Event&)> _handler;
        };

        float misc_distance(const RE::NiPoint3& a_from, const RE::NiPoint3& a_to)
        {
            return std::hypot(a_to.x - a_from.x, a_to.y - a_from.y, a_to.z - a_from.z);
        }

        // Counts the NiAVObjects under a_root, a_root included.
        std::uint32_t misc_countNodes(RE::NiAVObject* a_root)
        {
            if (!a_root) {
                return 0;
            }
            std::uint32_t count = 1;
            if (auto* node = a_root->IsNode()) {
                for (auto& child : node->GetRuntimeData().children) {
                    count += misc_countNodes(child.get());
                }
            }
            return count;
        }
    }

    // Actor::BuildRequest fills a PathingRequest the probe made: the request holds the goal and the settler's place (read at
    // the offsets ActorMover::BuildRequest writes); SetPathfindingGoal(request) then sends it, and the walk is noted.
    REBENCH_PROBE("S17a", "path-request", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1800,
            .description = "Actor::BuildRequest fills a PathingRequest of the probe's with the goal and the settler's place; SetPathfindingGoal sends it",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                MiscActor placed;
                RE::NiPoint3 goal;
                float start = 0.0f;
                std::uint32_t since = 0;
                int goalAt = -1;
                int startAt = -1;
                bool sent = false;
            };
            auto& state = ctx.state<State>();
            return misc_withActor(ctx, state.placed, [&]() -> Step {
                auto& actor = *state.placed.actor;
                if (!state.sent) {
                    state.goal = actor.data.location;
                    state.goal.x += std::sin(actor.data.angle.z) * 400.0f;
                    state.goal.y += std::cos(actor.data.angle.z) * 400.0f;
                    // BuildRequest fills a request the caller made, as ActorMover's SetPathfindingGoal makes a
                    // PathingRequest first. The probe's reference to it is leaked: BSPathingRequest is incomplete here.
                    using ctor_t = void* (*)(void*);
                    static REL::Relocation<ctor_t> makeRequest{ REL::RelocationID(233037, 2212803) };
                    void* made = makeRequest(RE::malloc(0x140));
                    _InterlockedIncrement(reinterpret_cast<volatile long*>(static_cast<std::byte*>(made) + 8));
                    RE::BSTSmartPointer<RE::BSPathingRequest> request;
                    std::memcpy(&request, &made, sizeof(made));
                    actor.BuildRequest(request, state.goal, actor.GetParentCell(), nullptr, 50.0f, nullptr, false);
                    // ActorMover::BuildRequest copies the actor's location to +10 and the goal's to +58 (BSPathingLocations):
                    // each holds its point somewhere in its first 0x28 bytes
                    const auto holds = [&](std::size_t a_from, const RE::NiPoint3& a_point) {
                        for (std::size_t at = a_from; at + 12 <= a_from + 0x28; at += 4) {
                            RE::NiPoint3 point;
                            std::memcpy(&point, static_cast<std::byte*>(made) + at, sizeof(point));
                            if (misc_distance(point, a_point) < 1.0f) {
                                return static_cast<int>(at);
                            }
                        }
                        return -1;
                    };
                    state.goalAt = holds(0x58, state.goal);
                    state.startAt = holds(0x10, actor.data.location);
                    ctx.note("request", std::format("{}: the goal at +{:X}, the start at +{:X}", misc_className(made), state.goalAt, state.startAt));
                    ctx.note("SetPathfindingGoal took the request", actor.SetPathfindingGoal(request) ? "true" : "false");
                    made = nullptr;
                    std::memcpy(&request, &made, sizeof(made));
                    state.start = misc_distance(actor.data.location, state.goal);
                    state.sent = true;
                    return Step::next();
                }
                // the walk is noted only: a settler's own package can take it elsewhere
                const float left = misc_distance(actor.data.location, state.goal);
                if (state.start - left < 150.0f && ++state.since < 300) {
                    return Step::next();
                }
                ctx.note("distance to the goal", std::format("{:.0f} to {:.0f}", state.start, left));
                return state.goalAt >= 0 && state.startAt >= 0 ? Step::pass("the request holds the goal and the actor's place")
                                                               : Step::fail("the request holds neither the goal nor the actor's place where ActorMover::BuildRequest puts them");
            });
        });

    namespace
    {
        // The angle (radians) of the rotation from a_from to a_to.
        float misc_turn(const RE::NiMatrix3& a_from, const RE::NiMatrix3& a_to)
        {
            const auto relative = a_from.Transpose() * a_to;
            const float trace = relative.entry[0].x + relative.entry[1].y + relative.entry[2].z;
            return std::acos(std::clamp((trace - 1.0f) * 0.5f, -1.0f, 1.0f));
        }
    }

    // Actor::SetLookAtTarget on a standing settler: its head turns against its body over the next frames;
    // ClearLookAtTarget lets it go. Both are noted: how far the head turned, and how far the body did.
    REBENCH_PROBE("S17a", "look-at", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "Actor::SetLookAtTarget(heading + 1 rad) turns a standing settler's head against its body; ClearLookAtTarget lets it go",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                MiscActor placed;
                RE::NiMatrix3 head;
                float body = 0.0f;
                std::uint32_t since = 0;
                float most = 0.0f;
                bool sent = false;
            };
            auto& state = ctx.state<State>();
            return misc_withActor(ctx, state.placed, [&]() -> Step {
                auto& actor = *state.placed.actor;
                auto* root = actor.Get3D();
                auto* head = root ? root->GetObjectByName("Head") : nullptr;
                if (!head) {
                    return Step::fail("the settler has no Head node");
                }
                // the head against the body: the root's rotation taken out
                const auto relative = root->world.rotate.Transpose() * head->world.rotate;
                if (!state.sent) {
                    // let the settler settle first
                    if (++state.since < 60) {
                        return Step::next();
                    }
                    state.head = relative;
                    state.body = actor.data.angle.z;
                    actor.SetLookAtTarget(actor.data.angle.z + 1.0f, std::numeric_limits<float>::min(), 1.0f, 1.0f);
                    state.sent = true;
                    state.since = 0;
                    return Step::next();
                }
                state.most = std::max(state.most, misc_turn(state.head, relative));
                if (++state.since < 120) {
                    return Step::next();
                }
                actor.ClearLookAtTarget();
                const float body = std::remainder(actor.data.angle.z - state.body, 2.0f * std::numbers::pi_v<float>);
                ctx.note("turned", std::format("head {:.2f} rad against the body, body {:.2f} rad (asked 1.00)", state.most, body));
                return state.most > 0.3f || std::abs(body) > 0.3f ? Step::pass() : Step::fail("neither the head nor the body turned");
            });
        });

    // Actor::DismemberLimbs on a settler killed by a fatal hit, forced to take the head: the game's IsLimbGone condition says it is gone.
    REBENCH_PROBE("S17a", "dismember", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1800,
            .description = "Actor::DismemberLimbs with a_dismember takes a dead settler's head off: IsLimbGone(head) answers 1",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                MiscActor placed;
                std::uint32_t since = 0;
                bool done = false;
            };
            auto& state = ctx.state<State>();
            return misc_withActor(ctx, state.placed, [&]() -> Step {
                auto& actor = *state.placed.actor;
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                constexpr auto HEAD = RE::BGSBodyPartDefs::LIMB_ENUM::kHead1;
                if (!state.done) {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    RE::ScopedHitData fatal;
                    fatal->InitializeHitData(player, &actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                    fatal->healthDamage = 1.0e6f;
                    actor.DoHitMe(*fatal);
                    RE::ScopedHitData hit;
                    hit->InitializeHitData(player, &actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                    hit->damageLimb = HEAD;
                    hit->flags.set(RE::HitData::Flag::kFatal);
                    const float before = misc_askCondition("IsLimbGone", &actor, std::to_underlying(HEAD));
                    ctx.note("head gone before", std::format("{}", before));
                    actor.DismemberLimbs(*hit, RE::BGSObjectInstance(gun, nullptr), RE::BGSBodyPartDefs::CAUSE_OF_DEATH::kCauseOfDeathGun, false, true, false);
                    state.done = true;
                    return Step::next();
                }
                const float gone = misc_askCondition("IsLimbGone", &actor, std::to_underlying(HEAD));
                if (gone > 0.5f) {
                    ctx.note("dead", std::format("{}", actor.IsDead(false)));
                    return Step::pass("the head is gone");
                }
                return ++state.since < 300 ? Step::next() : Step::fail(std::format("IsLimbGone(head) stays {}, dead {}", gone, actor.IsDead(false)));
            });
        });

    // TESObjectREFR::CanUnequipObject: true for a pistol the settler doesn't wear, the opposite of the equipped stack's
    // kEquipStateLocked once it does (read from the inventory list), false for a null object.
    REBENCH_PROBE("S17a", "can-unequip", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "TESObjectREFR::CanUnequipObject: an unworn pistol can be taken off, an equipped one as its stack's lock says, a null object can't",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                MiscActor placed;
                std::uint32_t since = 0;
                bool equipped = false;
            };
            auto& state = ctx.state<State>();
            return misc_withActor(ctx, state.placed, [&]() -> Step {
                auto& actor = *state.placed.actor;
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                const RE::BGSObjectInstance pistol(gun, nullptr);
                if (!state.equipped) {
                    const bool unworn = actor.CanUnequipObject(pistol, nullptr);
                    ctx.note("unworn pistol", std::format("{}", unworn));
                    if (!unworn) {
                        return Step::fail("an unworn pistol can't be taken off");
                    }
                    actor.AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, pistol, 0, 1, nullptr, false, true, false, true, true);
                    state.equipped = true;
                    return Step::next();
                }
                if (actor.GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).object != gun) {
                    return ++state.since < 600 ? Step::next() : Step::fail("the settler doesn't take the pistol");
                }
                // the pistol's stacks, by the inventory list: which one is equipped, and whether it is locked
                std::string stacks;
                bool lockedStack = false;
                RE::TBO_InstanceData* instance = nullptr;
                if (auto* list = actor.inventoryList) {
                    const RE::BSAutoReadLock lock{ list->rwLock };
                    for (auto& item : list->data) {
                        if (item.object != gun) {
                            continue;
                        }
                        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                            stacks += std::format("{}{:04X}", stacks.empty() ? "" : " ", std::to_underlying(stack->flags.get()));
                            if (stack->IsEquipped()) {
                                lockedStack = stack->flags.all(RE::BGSInventoryItem::Stack::Flag::kEquipStateLocked);
                                instance = stack->extra ? stack->extra->GetInstanceData() : nullptr;
                            }
                        }
                    }
                }
                // the engine matches the stack by its instance data: ask about the equipped stack's own
                // and by the item's own slot: GetEquipSlotIndex gives 0 for it, another index for a null slot
                const RE::BGSObjectInstance equipped(gun, instance);
                auto* slot = RE::BGSEquipType::GetEquipSlotForForm(gun, instance);
                ctx.note("slot index",
                    std::format("own slot {}, null {}", RE::BGSEquipType::GetEquipSlotIndex(equipped, slot), RE::BGSEquipType::GetEquipSlotIndex(equipped, nullptr)));
                const bool canTake = actor.CanUnequipObject(equipped, slot);
                ctx.note("by the base form alone", std::format("{}", actor.CanUnequipObject(pistol, nullptr)));
                const bool none = actor.CanUnequipObject(RE::BGSObjectInstance(nullptr, nullptr), nullptr);
                ctx.note("pistol stacks' flags", stacks);
                ctx.note("equipped pistol", std::format("{} (its stack locked {})", canTake, lockedStack));
                ctx.note("no object", std::format("{}", none));
                if (none) {
                    return Step::fail("a null object can be taken off");
                }
                if (canTake == lockedStack) {
                    return Step::fail("the answer doesn't follow the equipped stack's lock");
                }
                if (!lockedStack) {
                    return Step::pass("the equipped pistol's stack isn't locked, and it can be taken off; a null object can't");
                }
                return Step::pass("the pistol equipped locked can't be taken off; a null object can't");
            });
        });

    // TESUniqueIDChangeEvent: Send, which notifies the engine's own source, reaches a sink registered on the source
    // GetEventSource gives, with its five numbers in the engine's order. A BSTEventSource has no vtable: no RTTI to read.
    REBENCH_PROBE("S17a", "unique-id-event", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESUniqueIDChangeEvent::Send(old ID, old owner, new ID, new owner, object) reaches a sink on GetEventSource's source with the same fields",
        },
        [](Context& ctx) -> Step {
            auto* source = RE::TESUniqueIDChangeEvent::GetEventSource();
            if (!source) {
                return Step::fail("no source");
            }
            RE::TESUniqueIDChangeEvent seen{};
            int count = 0;
            {
                MiscListener<RE::TESUniqueIDChangeEvent> sink(*source, [&](const RE::TESUniqueIDChangeEvent& a_event) {
                    if (a_event.baseObjectID == PISTOL) {
                        seen = a_event;
                        ++count;
                    }
                });
                RE::TESUniqueIDChangeEvent::Send(0x1234, 0x14, 0x5678, 0x7, PISTOL);
            }
            ctx.note("event", std::format("{} events: owners {:X} -> {:X}, IDs {:X} -> {:X}", count, seen.oldOwnerID, seen.newOwnerID, seen.oldUniqueID, seen.newUniqueID));
            if (count != 1 || seen.oldOwnerID != 0x14 || seen.newOwnerID != 0x7 || seen.oldUniqueID != 0x1234 || seen.newUniqueID != 0x5678) {
                return Step::fail("the event's fields don't match what was sent");
            }
            return Step::pass();
        });

    // TESWorldSpace's offset data for Fallout4.esm's Commonwealth: GetOffsetData and CreateOffsetData give the same data,
    // GetIndexForCellCoord is -1 far out, and FindCellInFile puts the file on the CELL record whose XCLC is the cell asked for.
    REBENCH_PROBE("S17a", "world-offset-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description =
                "the Commonwealth's offset data of Fallout4.esm: Get and Create agree, the index is -1 far out, FindCellInFile reaches the CELL record of (0, 0) (its XCLC)",
        },
        [](Context& ctx) -> Step {
            auto* world = RE::TESForm::GetFormByID<RE::TESWorldSpace>(COMMONWEALTH);
            auto* file = const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName("Fallout4.esm"));
            if (!world || !file) {
                return Step::fail("no Commonwealth or no Fallout4.esm");
            }
            auto* data = world->GetOffsetData(file);
            auto* made = world->CreateOffsetData(file);
            ctx.note("offset data", std::format("{} / {}", static_cast<const void*>(data), static_cast<const void*>(made)));
            if (!made || (data && data != made)) {
                return Step::fail("CreateOffsetData doesn't give GetOffsetData's data");
            }
            const auto index = world->GetIndexForCellCoord(file, 0, 0);
            const auto outside = world->GetIndexForCellCoord(file, 100000, 100000);
            ctx.note("index", std::format("(0, 0) {}, far out {}", index, outside));
            if (outside != -1 || (data && index < 0)) {
                return Step::fail("the index is wrong");
            }
            if (!world->FindCellInFile(file, 0, 0)) {
                return Step::fail("FindCellInFile doesn't find (0, 0)");
            }
            std::int32_t xy[2] = { -999, -999 };
            // SetOffset may leave the record's header read (currentform) or only the position: note both, and read on
            ctx.note("after FindCellInFile",
                std::format("form {:08X}, ID {:08X}, offsets {:X} / {:X}", file->currentform.form, file->currentform.formID, file->fileoffset, file->formoffset));
            bool isCell = file->currentform.form == 0x4C4C4543; // "CELL" as the file stores it
            if (isCell || file->NextForm(false)) {
                isCell = file->currentform.form == 0x4C4C4543;
                while (file->NextChunk()) {
                    if (file->GetTESChunk() == 0x434C4358) { // "XCLC"
                        (void)file->GetChunkData(xy, sizeof(xy));
                        break;
                    }
                }
            }
            (void)file->CloseTES(false);
            ctx.note("record", std::format("CELL {}, XCLC ({}, {})", isCell, xy[0], xy[1]));
            return isCell && xy[0] == 0 && xy[1] == 0 ? Step::pass() : Step::fail("the file isn't on the cell's record");
        });

    // TESResponse::GetAudioFileName for a topic info of Fallout4.esm: "<form ID>_<response>", and with the topic's name in front.
    REBENCH_PROBE("S17a", "voice-file-name", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "TESResponse::GetAudioFileName gives '<info form ID, 8 hex>_<response number>' for Fallout4.esm's infos, and '<topic>_<that>' with a_withTopicName",
        },
        [](Context& ctx) -> Step {
            RE::TESResponse response{};
            response.data.responseID = 2;
            int checked = 0;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                if (!topic || !topic->topicInfos || topic->numTopicInfos == 0 || checked >= 20) {
                    continue;
                }
                auto* info = topic->topicInfos[0];
                if (!info || info->dataInfo || (info->GetFormID() >> 24) != 0) {
                    continue;
                }
                char plain[260] = {};
                char named[260] = {};
                response.GetAudioFileName(plain, topic, info, false);
                response.GetAudioFileName(named, topic, info, true);
                const auto expected = std::format("{:08X}_2", info->GetFormID() & 0xFFFFFF);
                const std::string_view namedView(named);
                if (expected != plain) {
                    // an info with an override name gives "<name>_2"
                    if (!std::string_view(plain).ends_with("_2")) {
                        return Step::fail(std::format("info {:08X}: '{}', not '{}'", info->GetFormID(), plain, expected));
                    }
                    continue;
                }
                if (!namedView.ends_with("_" + expected) || namedView.size() <= expected.size() + 1) {
                    return Step::fail(std::format("info {:08X} with the topic: '{}'", info->GetFormID(), named));
                }
                if (checked == 0) {
                    ctx.note("first", std::format("'{}' / '{}'", plain, named));
                }
                ++checked;
            }
            ctx.note("infos", std::format("{}", checked));
            return checked > 0 ? Step::pass() : Step::fail("no info checked");
        });

    // QueuedItem::QueueFiles on an item of the probe's own: an equip of the pistol queues a file job (by RTTI), an unequip queues none.
    REBENCH_PROBE("S17a", "queue-files", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "QueuedItem::QueueFiles: a pistol equip for the player makes a queued file (its RTTI), an unequip makes none and answers false",
        },
        [](Context& ctx) -> Step {
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::QueuedItem unequip{};
            unequip.object = gun;
            unequip.equip = false;
            const bool none = unequip.QueueFiles(player);
            // the job stays referenced by this leaked item: the engine has no owner to give it to
            auto* equip = new RE::QueuedItem{};
            equip->object = gun;
            equip->equip = true;
            const bool queued = equip->QueueFiles(player);
            const auto job = misc_className(equip->queuedFile);
            ctx.note("unequip", std::format("{}, file {}", none, static_cast<const void*>(unequip.queuedFile)));
            ctx.note("equip", std::format("{}, file {}", queued, job));
            if (none || unequip.queuedFile) {
                return Step::fail("an unequip queued files");
            }
            return queued && equip->queuedFile && job.find("Queued") != std::string::npos ? Step::pass() : Step::fail("the equip queued nothing");
        });

    // BGSMod::Attachment::Mod::TryAttach3DRecurse on a placed 10mm pistol: one of the weapon mods connects to its 3D, which
    // then has more nodes.
    REBENCH_PROBE("S17a", "attach-mod-3d", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "BGSMod::Attachment::Mod::TryAttach3DRecurse connects a weapon mod's model to a placed pistol's 3D: true, and the 3D has more nodes",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::ObjectRefHandle handle;
                std::uint32_t index = 0;
                std::uint32_t tried = 0;
            };
            auto& state = ctx.state<State>();
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (ctx.step() == 0) {
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 120.0f;
                position.y += std::cos(player.data.angle.z) * 120.0f;
                position.z += 60.0f;
                state.handle = f4cf::game::placeInWorld(*gun, position, 0.0f);
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the pistol wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto finish = [&](Step outcome) {
                if (reference) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return outcome;
            };
            auto* root = reference ? reference->Get3D() : nullptr;
            auto* node = root ? root->IsNode() : nullptr;
            if (!node) {
                return ctx.step() < 600 ? Step::next() : finish(Step::fail("the pistol's 3D never loaded"));
            }
            // one mod a frame: each loads a model
            const auto& mods = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMod::Attachment::Mod>();
            for (; state.index < mods.size(); ++state.index) {
                auto* mod = mods[state.index];
                const char* model = mod ? mod->GetModel() : nullptr;
                if (!mod || mod->targetFormType.get() != RE::ENUM_FORM_ID::kWEAP || !model || !*model) {
                    continue;
                }
                const auto before = misc_countNodes(node);
                const bool attached = mod->TryAttach3DRecurse(node, "", nullptr);
                const auto after = misc_countNodes(node);
                ++state.index;
                ++state.tried;
                if (attached) {
                    ctx.note("mod", std::format("{:08X} {}: {} -> {} nodes after {} tries", mod->GetFormID(), model, before, after, state.tried));
                    return finish(after > before ? Step::pass() : Step::fail("attached, but the 3D has no more nodes"));
                }
                return state.tried < 400 ? Step::next() : finish(Step::fail("no weapon mod attached"));
            }
            return finish(Step::fail(std::format("no weapon mod attached ({} tried)", state.tried)));
        });

#ifdef ENABLE_FALLOUT_VR
    // VR: PlayerCharacter::SetWeaponShown(false) culls the drawn weapon's node and clears 12A4 bit 1; true sets it and the
    // half-second wait (12A3 0x80), after which the player update shows the node again.
    REBENCH_PROBE("S17a", "weapon-shown", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "VR PlayerCharacter::SetWeaponShown: a hide culls the 'Weapon' node of the first-person 3D, a show arms the wait and the update shows it again",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                RE::NiAVObject* weapon = nullptr;
                std::uint32_t since = 0;
            };
            auto& state = ctx.state<State>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* firstPerson = player->GetFirstPerson3D().get();
                state.weapon = firstPerson ? firstPerson->GetObjectByName("Weapon") : nullptr;
                player->SetWeaponShown(false);
                const bool culled = state.weapon && (state.weapon->GetFlags() & 1) != 0;
                ctx.note("after hide", std::format("12A4 {:02X}, node {}, culled {}", player->unk12A4, static_cast<const void*>(state.weapon), culled));
                if ((player->unk12A4 & 1) != 0 || (state.weapon && !culled)) {
                    return Step::fail("the hide left the weapon shown");
                }
                player->SetWeaponShown(true);
                ctx.note("after show", std::format("12A3 {:02X}, 12A4 {:02X}", player->unk12A3, player->unk12A4));
                if ((player->unk12A4 & 1) == 0 || (player->unk12A3 & 0x80) == 0) {
                    return Step::fail("the show set neither bit");
                }
                return Step::next();
            }
            if (!state.weapon) {
                return Step::pass("no weapon node: only the bits were checked");
            }
            if ((state.weapon->GetFlags() & 1) == 0) {
                ctx.note("shown again after", std::format("{} frames", state.since));
                return Step::pass();
            }
            return ++state.since < 300 ? Step::next() : Step::fail("the weapon stays culled after the show");
        });
#endif
}

namespace re_bench::probe
{
    namespace
    {
        constexpr std::uint32_t HV_STIMPAK = 0x23736;
        constexpr std::uint32_t HV_NO_BODY = 0x7FFFFFFF;
        constexpr std::uint32_t HV_PLACING_FRAMES = 240;

        std::string hvClass(const void* a_object)
        {
            const auto rtti = re::rttiName(a_object);
            return rtti ? rtti->name : "no object";
        }

        bool hvNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        std::string hvText(const RE::hkVector4f& a_v)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", a_v.x, a_v.y, a_v.z);
        }

        RE::hknpBSWorld* hvPlayerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell ? RE::hknpBSWorld::FromBhkWorld(cell->GetbhkWorld()) : nullptr;
        }

        /**
         * Two stimpaks the probe placed in front of the player, and their bodies once their 3D is in.
         */
        struct HvPair
        {
            RE::ObjectRefHandle handles[2];
            RE::hknpBodyId ids[2]{ { HV_NO_BODY }, { HV_NO_BODY } };
            RE::hknpBSWorld* havok = nullptr;
            std::uint32_t waited = 0;
        };

        /**
         * Places both stimpaks on the first call, then waits for their bodies: nothing while it waits, an error text, or
         * an empty one once both are in the world.
         */
        std::optional<std::string> hvPlacePair(Context& ctx, HvPair& a_pair)
        {
            if (ctx.step() == 0) {
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(HV_STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                for (int i = 0; i < 2; ++i) {
                    const float distance = 110.0f + 30.0f * static_cast<float>(i);
                    auto position = player.data.location;
                    position.x += std::sin(player.data.angle.z) * distance;
                    position.y += std::cos(player.data.angle.z) * distance;
                    position.z += 100.0f;
                    a_pair.handles[i] = game::placeInWorld(*object, position, 0.0f);
                    const auto reference = a_pair.handles[i] ? a_pair.handles[i].get() : RE::NiPointer<RE::TESObjectREFR>();
                    if (!reference) {
                        return "a stimpak wasn't placed";
                    }
                    ctx.ownRef(reference->GetFormID());
                }
                return std::nullopt;
            }
            a_pair.havok = hvPlayerWorld();
            bool ready = a_pair.havok != nullptr;
            for (int i = 0; i < 2; ++i) {
                const auto reference = a_pair.handles[i] ? a_pair.handles[i].get() : RE::NiPointer<RE::TESObjectREFR>();
                auto* root = reference ? reference->Get3D() : nullptr;
                auto* collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
                a_pair.ids[i] = collision ? collision->GetBodyId() : RE::hknpBodyId{ HV_NO_BODY };
                ready = ready && a_pair.ids[i].value != HV_NO_BODY;
            }
            if (ready) {
                return "";
            }
            return ++a_pair.waited > HV_PLACING_FRAMES ? std::optional<std::string>("no bodies after the placing frames") : std::nullopt;
        }

        Step hvFinish(Context& ctx, HvPair& a_pair, Step a_outcome)
        {
            for (auto& handle : a_pair.handles) {
                if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
            }
            return a_outcome;
        }

        // The count a pair filter keeps for two bodies: 0 when the pair isn't in its map.
        std::uint32_t hvPairCount(const RE::hknpPairCollisionFilter& a_filter, RE::hknpBodyId a_a, RE::hknpBodyId a_b)
        {
            const RE::hknpPairCollisionFilter::Key key{ a_a, a_b };
            const auto& map = a_filter.disabledPairs;
            if (!map.elem || map.hashMod < 0) {
                return 0;
            }
            for (std::int32_t i = 0; i <= map.hashMod; ++i) {
                const auto& pair = map.elem[i];
                if (pair.key.bodyA.value == key.bodyA.value && pair.key.bodyB.value == key.bodyB.value) {
                    return pair.value;
                }
            }
            return 0;
        }

        RE::hkTransformf hvIdentity(const RE::hkVector4f& a_translation)
        {
            RE::hkTransformf transform;
            transform.SetIdentity();
            transform.translation = RE::NiPoint4(RE::NiPoint3(a_translation.x, a_translation.y, a_translation.z));
            return transform;
        }

        /**
         * Makes the constraint data the probes use, in static storage, with a memory size of 0 so that the world never
         * counts or frees it.
         */
        RE::hkpLimitedHingeConstraintData& hvHinge()
        {
            alignas(16) static std::byte storage[sizeof(RE::hkpLimitedHingeConstraintData)];
            static auto* hinge = [] {
                auto* made = new (storage) RE::hkpLimitedHingeConstraintData();
                made->memSizeAndRefCount = 1;
                return made;
            }();
            return *hinge;
        }

        /**
         * The engine's constructors leave Havok's defaults, the setters move the pivot into each body's frame, and the
         * motor switch turns friction the other way.
         */
        Step hvConstraintData(Context& ctx)
        {
            auto& hinge = hvHinge();
            alignas(16) static std::byte prismaticStorage[sizeof(RE::hkpPrismaticConstraintData)];
            auto* prismatic = new (prismaticStorage) RE::hkpPrismaticConstraintData();
            ctx.note("classes", std::format("{}, {}", hvClass(&hinge), hvClass(prismatic)));
            if (hvClass(&hinge) != "hkpLimitedHingeConstraintData" || hvClass(prismatic) != "hkpPrismaticConstraintData") {
                return Step::fail("a constructor didn't leave its class's vtable");
            }
            const auto pi = std::numbers::pi_v<float>;
            ctx.note("hinge limits",
                std::format("{} {:.4f} {:.4f}, motor {}, friction {} axes {}",
                    hinge.limitEnabled,
                    hinge.minAngle,
                    hinge.maxAngle,
                    hinge.motorEnabled,
                    hinge.frictionEnabled,
                    hinge.numFrictionAxes));
            ctx.note("prismatic limits", std::format("{:g} {:g}", prismatic->minDistance, prismatic->maxDistance));
            if (!hinge.limitEnabled || !hvNear(hinge.minAngle, -pi, 1e-5f) || !hvNear(hinge.maxAngle, pi, 1e-5f) || hinge.transformsType != 2 || hinge.limitType != 14 ||
                hinge.ballSocketType != 5 || prismatic->linLimitType != 9 || prismatic->minDistance > -1e37f || prismatic->maxDistance < 1e37f || prismatic->motorType != 11) {
                return Step::fail("the constructors' defaults aren't where the layout has them");
            }
            const RE::hkVector4f pivot{ 1.0f, 2.0f, 3.0f, 0.0f };
            const RE::hkVector4f axis{ 0.0f, 0.0f, 1.0f, 0.0f };
            const auto bodyA = hvIdentity({ 0.0f, 0.0f, 0.0f, 0.0f });
            const auto bodyB = hvIdentity({ 1.0f, 0.0f, 0.0f, 0.0f });
            hinge.SetInWorldSpace(bodyA, bodyB, pivot, axis);
            prismatic->SetInWorldSpace(bodyA, bodyB, pivot, axis);
            ctx.note("hinge pivots", std::format("{} / {}", hvText(hinge.transformA[3]), hvText(hinge.transformB[3])));
            ctx.note("prismatic pivots", std::format("{} / {}", hvText(prismatic->transformA[3]), hvText(prismatic->transformB[3])));
            for (const auto* pivots : { hinge.transformA, hinge.transformB, prismatic->transformA, prismatic->transformB }) {
                const float shift = pivots == hinge.transformB || pivots == prismatic->transformB ? 1.0f : 0.0f;
                if (!hvNear(pivots[3].x, 1.0f - shift, 1e-4f) || !hvNear(pivots[3].y, 2.0f, 1e-4f) || !hvNear(pivots[3].z, 3.0f, 1e-4f)) {
                    return Step::fail("a pivot isn't in its body's frame");
                }
            }
            std::array<std::uint8_t, 0x20> runtime{};
            runtime.fill(0xAB);
            hinge.SetMotorEnabled(runtime.data(), true);
            const bool onMotor = hinge.motorEnabled, onFriction = hinge.frictionEnabled;
            hinge.SetMotorEnabled(nullptr, false);
            ctx.note("motor switch", std::format("on: motor {} friction {}, off: motor {} friction {}", onMotor, onFriction, hinge.motorEnabled, hinge.frictionEnabled));
            if (!onMotor || onFriction || hinge.motorEnabled || !hinge.frictionEnabled || std::ranges::any_of(runtime, [](auto byte) {
                    return byte != 0;
                })) {
                return Step::fail("SetMotorEnabled didn't switch motor and friction, or left the runtime");
            }
            RE::hkpBallAndSocketConstraintData ball{};
            ctx.note("ball-and-socket", std::format("{}, count {:X}, pivots {} / {}", hvClass(&ball), ball.memSizeAndRefCount & 0xFFFF, hvText(ball.pivotA), hvText(ball.pivotB)));
            if (hvClass(&ball) != "hkpBallAndSocketConstraintData" || (ball.memSizeAndRefCount & 0xFFFF) != 1 || !hvNear(ball.pivotA.x, 0.0f, 1e-6f) ||
                !hvNear(ball.pivotB.z, 0.0f, 1e-6f)) {
                return Step::fail("the ball-and-socket's constructor didn't leave its vtable, a count of 1 and zero pivots");
            }
            ball.SetInBodySpace(pivot, axis);
            if (!hvNear(ball.pivotA.z, 3.0f, 1e-6f) || !hvNear(ball.pivotB.z, 1.0f, 1e-6f)) {
                return Step::fail("SetInBodySpace");
            }
            return Step::pass();
        }

        /**
         * The world's filter is bhkCollisionFilter's singleton. Then a constraint filter of the probe's (the engine's
         * vtable, on zeroed static memory) counts the pairs: the constraint signals raise and lower the count of two
         * placed bodies joined by a hinge, and the pair functions do the same.
         */
        Step hvCollisionFilter(Context& ctx, HvPair& a_pair)
        {
            const auto placed = hvPlacePair(ctx, a_pair);
            if (!placed) {
                return Step::next();
            }
            if (!placed->empty()) {
                return hvFinish(ctx, a_pair, Step::fail(*placed));
            }
            auto& havok = *a_pair.havok;
            auto* filter = havok.GetCollisionFilter();
            auto* layers = RE::bhkCollisionFilter::GetSingleton();
            ctx.note("world filter", std::format("{} (type {}), the singleton {}", hvClass(filter), filter ? std::to_underlying(filter->type) : 0, filter == layers));
            if (!filter || filter != layers || hvClass(filter) != "bhkCollisionFilter" || layers->type != RE::hknpCollisionFilter::FilterType::kUser) {
                return hvFinish(ctx, a_pair, Step::fail("the world's filter isn't bhkCollisionFilter's singleton"));
            }
            ctx.note("layer names", std::format("{}, {}, {}", layers->layerNames[0].c_str(), layers->layerNames[1].c_str(), layers->layerNames[2].c_str()));
            if (std::string_view(layers->layerNames[1].c_str()) != "L_STATIC") {
                return hvFinish(ctx, a_pair, Step::fail("bhkCollisionFilter's layer names aren't there"));
            }

            alignas(16) static std::byte storage[sizeof(RE::hknpConstraintCollisionFilter)];
            std::memset(storage, 0, sizeof(storage));
            const auto vtable = RE::VTABLE::hknpConstraintCollisionFilter[0].address();
            std::memcpy(storage, &vtable, sizeof(vtable));
            auto& own = *reinterpret_cast<RE::hknpConstraintCollisionFilter*>(storage);
            own.memSizeAndRefCount = 1;
            own.type = RE::hknpCollisionFilter::FilterType::kConstraint;
            own.disabledPairs.hashMod = -1;
            own.subscribedWorld = &havok;

            const auto a = a_pair.ids[0], b = a_pair.ids[1];
            const RE::hknpBSWorld::WriteLock lock{ havok };
            // the signals, for a hinge between the two bodies
            auto& hinge = hvHinge();
            hinge.SetInWorldSpace(hvIdentity({}), hvIdentity({}), havok.GetBodyPosition(a), { 0.0f, 0.0f, 1.0f, 0.0f });
            RE::hknpConstraintCinfo cinfo{};
            cinfo.constraintData = &hinge;
            cinfo.bodyIdA = a.value;
            cinfo.bodyIdB = b.value;
            std::uint32_t id = 0x7FFFFFFF;
            havok.CreateConstraint(&id, cinfo);
            RE::hknpConstraintId constraintId;
            constraintId.value = id;
            own.OnConstraintEnabledSignal(&havok, constraintId);
            const auto enabled = hvPairCount(own, a, b);
            own.OnConstraintDisabledSignal(&havok, constraintId);
            const auto disabled = hvPairCount(own, a, b);
            havok.DestroyConstraints(&id, 1);
            ctx.note("signals", std::format("constraint {:X}: enabled {}, disabled {}", id, enabled, disabled));
            if (enabled != 1 || disabled != 0) {
                return hvFinish(ctx, a_pair, Step::fail("the constraint signals don't count the constraint's bodies"));
            }
            // the pair functions
            const auto first = own.DisableCollisionsBetween(&havok, a, b);
            const auto second = own.DisableCollisionsBetween(&havok, b, a);
            const auto counted = hvPairCount(own, a, b);
            const auto left = own.EnableCollisionsBetween(&havok, a, b);
            const auto removed = own.RemovePair({ a, b });
            const auto removedAgain = own.RemovePair({ a, b });
            const auto gone = hvPairCount(own, a, b);
            own.DisableCollisionsBetween(&havok, a, b);
            const auto beforeClear = own.disabledPairs.numElems & 0x3FFFFFFF;
            own.ClearAll();
            const auto afterClear = own.disabledPairs.numElems & 0x3FFFFFFF;
            ctx.note("pairs",
                std::format("disable {} {}, map {}, enable {}, remove {} {}, then {}, clear {} -> {}",
                    first,
                    second,
                    counted,
                    left,
                    removed == RE::hkResultEnum::kSuccess,
                    removedAgain == RE::hkResultEnum::kSuccess,
                    gone,
                    beforeClear,
                    afterClear));
            const bool right = first == 1 && second == 2 && counted == 2 && left == 1 && removed == RE::hkResultEnum::kSuccess && removedAgain == RE::hkResultEnum::kFailure &&
                               gone == 0 && beforeClear == 1 && afterClear == 0;
            return hvFinish(ctx, a_pair, right ? Step::pass() : Step::fail("the pair functions don't count as the map does"));
        }

        /**
         * Counts what the player's proxy tells it.
         */
        class HvListener : public RE::hknpCharacterProxyListener
        {
        public:
            HvListener()
            {
                memSizeAndRefCount = 1;
            }

            void ProcessConstraintsCallback(const RE::hknpCharacterProxy* a_proxy, const RE::hkArray<RE::hknpCharacterProxyContact>& a_manifold,
                RE::hkSimplexSolverInput& a_input) override
            {
                ++processed;
                if (a_proxy != proxy.load()) {
                    ++wrong;
                    return;
                }
                manifoldSize = a_manifold.size();
                if (!a_manifold.empty()) {
                    lastBody = a_manifold.data()[0].bodyId.value;
                }
                if (refire.exchange(false)) {
                    // the bound function, from inside the engine's own call: every listener hears it once more
                    const auto then = processed.load();
                    const_cast<RE::hknpCharacterProxy*>(a_proxy)->FireConstraintsProcessed(const_cast<RE::hkArray<RE::hknpCharacterProxyContact>&>(a_manifold), a_input);
                    refired = processed.load() - then;
                }
            }

            void ContactPointRemovedCallback(const RE::hknpCharacterProxy*, const RE::hknpCharacterProxyContact&) override
            {
                ++removedContacts;
            }

            void ShapeChangedCallback(RE::hknpCharacterProxy*) override
            {
                ++shapes;
            }

            std::atomic<const RE::hknpCharacterProxy*> proxy = nullptr;
            std::atomic<std::uint32_t> processed = 0;
            std::atomic<std::uint32_t> wrong = 0;
            std::atomic<std::uint32_t> shapes = 0;
            std::atomic<std::uint32_t> removedContacts = 0;
            std::atomic<std::int32_t> manifoldSize = -1;
            std::atomic<std::uint32_t> lastBody = HV_NO_BODY;
            std::atomic<bool> refire = false;
            std::atomic<std::uint32_t> refired = 0;
        };

        HvListener _hvListener;

        struct HvProxyState
        {
            RE::hknpCharacterProxy* proxy = nullptr;
            std::uint32_t addedAt = 0;
            std::uint32_t removedAt = 0;
            std::uint32_t processedThen = 0;
        };

        bool hvHasListener(const RE::hknpCharacterProxy& a_proxy, const RE::hknpCharacterProxyListener* a_listener)
        {
            return std::ranges::find(a_proxy.listeners, a_listener) != a_proxy.listeners.end();
        }

        /**
         * The player's controller and its proxy, then a listener of the probe's: added, told of the shape, of the solver's
         * surfaces each step and of a fired call, of SetShape, and quiet once removed.
         */
        Step hvCharacterProxy(Context& ctx, HvProxyState& a_state)
        {
            constexpr std::uint32_t LISTEN_FRAMES = 60;
            constexpr std::uint32_t QUIET_FRAMES = 30;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* middleHigh = player->currentProcess ? player->currentProcess->middleHigh : nullptr;
            auto* controller = middleHigh ? middleHigh->charController.get() : nullptr;
            if (ctx.step() == 0) {
                ctx.note("controller", hvClass(controller));
                if (hvClass(controller) != "bhkCharProxyController") {
                    return Step::fail("the player's controller isn't a bhkCharProxyController");
                }
                auto* proxyController = static_cast<RE::bhkCharProxyController*>(controller);
                auto* proxy = proxyController->GetCharacterProxy();
                ctx.note("proxy", std::format("{}, {} listeners, manifold {}", hvClass(proxy), proxy ? proxy->listeners.size() : 0, proxy ? proxy->manifold.size() : 0));
                if (hvClass(proxy) != "hknpBSCharacterProxy" || proxy->world != hvPlayerWorld() || !hvHasListener(*proxy, proxyController)) {
                    return Step::fail("the controller's proxy isn't the player's, in the player's world, with the controller listening");
                }
                const auto position = proxy->position;
                const auto& location = player->data.location;
                ctx.note("position", std::format("proxy {} x {:.2f}, player {:.1f} {:.1f} {:.1f}", hvText(position), RE::HK_TO_BS_SCALE, location.x, location.y, location.z));
                if (!hvNear(position.x * RE::HK_TO_BS_SCALE, location.x, 100.0f) || !hvNear(position.y * RE::HK_TO_BS_SCALE, location.y, 100.0f) ||
                    !hvNear(position.z * RE::HK_TO_BS_SCALE, location.z, 200.0f)) {
                    return Step::fail("the proxy's position isn't the player's");
                }
                a_state.proxy = proxy;
                // the listener is a static: an earlier run in the session left its counts
                _hvListener.processed = 0;
                _hvListener.wrong = 0;
                _hvListener.shapes = 0;
                _hvListener.removedContacts = 0;
                _hvListener.manifoldSize = -1;
                _hvListener.lastBody = HV_NO_BODY;
                _hvListener.refire = false;
                _hvListener.refired = 0;
                _hvListener.proxy = proxy;
                const RE::hknpBSWorld::WriteLock lock{ *hvPlayerWorld() };
                proxy->AddListener(&_hvListener);
                a_state.addedAt = ctx.step();
                ctx.note("on adding", std::format("in the list {}, shape calls {}", hvHasListener(*proxy, &_hvListener), _hvListener.shapes.load()));
                return hvHasListener(*proxy, &_hvListener) && _hvListener.shapes == 1 ? Step::next() : Step::fail("AddListener didn't add it or call ShapeChangedCallback");
            }
            auto& proxy = *a_state.proxy;
            if (a_state.removedAt == 0) {
                if (ctx.step() == a_state.addedAt + 10) {
                    _hvListener.refire = true;
                }
                if (ctx.step() < a_state.addedAt + LISTEN_FRAMES) {
                    return Step::next();
                }
                const auto contactsBefore = proxy.manifold.size();
                const auto removedBefore = _hvListener.removedContacts.load();
                {
                    const RE::hknpBSWorld::WriteLock lock{ *hvPlayerWorld() };
                    proxy.SetShape(proxy.shape.get());
                }
                const auto contactsAfter = proxy.manifold.size();
                ctx.note("set shape",
                    std::format("manifold {} -> {}, removed calls {}, shape calls {}",
                        contactsBefore,
                        contactsAfter,
                        _hvListener.removedContacts - removedBefore,
                        _hvListener.shapes.load()));
                ctx.note("listened",
                    std::format("{} calls, {} for another proxy, manifold {}, first body {:X}, fired inside {}",
                        _hvListener.processed.load(),
                        _hvListener.wrong.load(),
                        _hvListener.manifoldSize.load(),
                        _hvListener.lastBody.load(),
                        _hvListener.refired.load()));
                {
                    const RE::hknpBSWorld::WriteLock lock{ *hvPlayerWorld() };
                    proxy.RemoveListener(&_hvListener);
                }
                a_state.removedAt = ctx.step();
                a_state.processedThen = _hvListener.processed;
                if (_hvListener.processed < LISTEN_FRAMES / 2 || _hvListener.wrong > 0 || _hvListener.refired != 1) {
                    return Step::fail("the listener wasn't called each step, or FireConstraintsProcessed didn't reach it");
                }
                if (contactsAfter != 0 || _hvListener.shapes != 2 || _hvListener.removedContacts - removedBefore != static_cast<std::uint32_t>(contactsBefore)) {
                    return Step::fail("SetShape didn't clear the manifold and tell the listener");
                }
                return hvHasListener(proxy, &_hvListener) ? Step::fail("RemoveListener left it in the list") : Step::next();
            }
            if (ctx.step() < a_state.removedAt + QUIET_FRAMES) {
                return Step::next();
            }
            return _hvListener.processed == a_state.processedThen ? Step::pass() : Step::fail("the removed listener was still called");
        }

        // What the contact handler measured, on a physics thread.
        std::mutex _hvManifoldLock;
        std::atomic<std::uint32_t> _hvWatched = HV_NO_BODY;
        std::atomic<RE::hknpWorld*> _hvWatchedWorld = nullptr;
        std::atomic<std::uint32_t> _hvManifolds = 0;
        RE::hkcdManifold4 _hvManifold{};
        RE::hkVector4f _hvBodyAt{};

        void hvOnContact(const RE::hknpEventHandlerInput& a_input, const RE::hknpEvent& a_event)
        {
            const auto& contact = static_cast<const RE::hknpContactImpulseEvent&>(a_event);
            if (a_input.world != _hvWatchedWorld.load() || a_event.eventType != RE::hknpEventType::kContactImpulse || !contact.manifoldCache ||
                contact.status != RE::hknpContactImpulseEvent::Status::kStarted || a_input.bodyIndex > 1 || contact.bodyIds[a_input.bodyIndex].value != _hvWatched.load()) {
                return;
            }
            RE::hkcdManifold4 manifold{};
            contact.CalculateContactPointPositions(a_input.world, &manifold);
            const std::scoped_lock lock{ _hvManifoldLock };
            _hvManifold = manifold;
            _hvBodyAt = a_input.world->GetBodyPosition(contact.bodyIds[a_input.bodyIndex]);
            ++_hvManifolds;
        }

        struct HvDropped : HvPair
        {
            std::uint32_t subscribedAt = 0;
        };

        /**
         * A placed stimpak falls; at its first contact the event's manifold is worked out: up to four points, near the
         * body and under it, a unit normal, and the least distance among the points'.
         */
        Step hvContactManifold(Context& ctx, HvDropped& a_dropped)
        {
            constexpr std::uint32_t LANDING_FRAMES = 400;
            constexpr auto RAISE = std::to_underlying(RE::hknpCollisionFlagsEnum::kRaiseContactImpulseEvents);
            const auto placed = hvPlacePair(ctx, a_dropped);
            if (!placed) {
                return Step::next();
            }
            if (!placed->empty()) {
                return hvFinish(ctx, a_dropped, Step::fail(*placed));
            }
            auto& havok = *a_dropped.havok;
            const auto id = a_dropped.ids[0];
            if (a_dropped.subscribedAt == 0) {
                _hvManifolds = 0;
                _hvWatched = id.value;
                _hvWatchedWorld = &havok;
                a_dropped.subscribedAt = ctx.step();
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.EnableBodyFlags(id, RAISE, std::to_underlying(RE::hknpWorld::RebuildCachesMode::kRebuild));
                havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, id)->Subscribe(&hvOnContact);
                return Step::next();
            }
            if (_hvManifolds == 0 && ctx.step() < a_dropped.subscribedAt + LANDING_FRAMES) {
                return Step::next();
            }
            {
                const RE::hknpBSWorld::WriteLock lock{ havok };
                havok.GetEventSignalForBody(RE::hknpEventType::kContactImpulse, id)->Unsubscribe(&hvOnContact);
            }
            const std::scoped_lock lock{ _hvManifoldLock };
            const auto& m = _hvManifold;
            const float normal = std::sqrt(m.normal.x * m.normal.x + m.normal.y * m.normal.y + m.normal.z * m.normal.z);
            ctx.note("manifold",
                std::format("{} events, {} points, normal {} ({:.3f}), body at {}", _hvManifolds.load(), m.numPoints, hvText(m.normal), normal, hvText(_hvBodyAt)));
            if (_hvManifolds == 0) {
                return hvFinish(ctx, a_dropped, Step::fail("the stimpak fell without a contact event"));
            }
            if (m.numPoints < 1 || m.numPoints > 4 || !hvNear(normal, 1.0f, 0.01f)) {
                return hvFinish(ctx, a_dropped, Step::fail("the manifold's count or normal is wrong"));
            }
            float least = std::numeric_limits<float>::max();
            for (std::int32_t i = 0; i < m.numPoints; ++i) {
                const auto& p = m.positions[i];
                ctx.note(std::format("point {}", i), std::format("{} at {:.4f}", hvText(p), m.distances[i]));
                least = std::min(least, m.distances[i]);
                // a stimpak is about 10 game units across: its contact points lie within a Havok unit of its body
                if (!hvNear(p.x, _hvBodyAt.x, 1.0f) || !hvNear(p.y, _hvBodyAt.y, 1.0f) || !hvNear(p.z, _hvBodyAt.z, 1.0f) || p.z > _hvBodyAt.z + 0.05f) {
                    return hvFinish(ctx, a_dropped, Step::fail("a contact point isn't at the stimpak's underside"));
                }
            }
            return hvFinish(ctx, a_dropped, hvNear(least, m.minDistance, 1e-5f) ? Step::pass() : Step::fail("minDistance isn't the least of the distances"));
        }
    }

    // The constructors and setters of the limited hinge and the prismatic data, and the ball-and-socket's pivots
    REBENCH_PROBE("S17a", "constraint-data", Safety::Safe,
        {
            .kind = Kind::Call,
            .description = "the constraint data's constructors leave Havok's defaults where the layouts have them; the world-space setters put the pivot in each body's frame; the "
                           "motor switch turns friction the other way",
        },
        [](Context& ctx) {
            return hvConstraintData(ctx);
        });

    // The world's collision filter, and the constraint filter's signals and pair functions on a filter of the probe's
    REBENCH_PROBE("S17a", "collision-filter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = HV_PLACING_FRAMES + 5,
            .description = "the world's filter is bhkCollisionFilter's singleton; on a constraint filter of the probe's, a hinge's signals count two placed stimpaks' pair, "
                           "and the pair functions count it",
        },
        [](Context& ctx) {
            return hvCollisionFilter(ctx, ctx.state<HvPair>());
        });

    // The player's character proxy, through a listener of the probe's
    REBENCH_PROBE("S17a", "character-proxy", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "the player's bhkCharProxyController has a hknpBSCharacterProxy at the player's position; a listener added to it hears each step's surfaces, a fired "
                           "call, SetShape, and nothing once removed",
        },
        [](Context& ctx) {
            return hvCharacterProxy(ctx, ctx.state<HvProxyState>());
        });

    // The contact points of a contact event, worked out in its handler
    REBENCH_PROBE("S17a", "contact-manifold", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = HV_PLACING_FRAMES + 420,
            .description = "at a falling stimpak's first contact, CalculateContactPointPositions gives 1 to 4 points at its underside, a unit normal and the least distance",
        },
        [](Context& ctx) {
            return hvContactManifold(ctx, ctx.state<HvDropped>());
        });
}
