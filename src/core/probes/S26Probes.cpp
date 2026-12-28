// Slice S26: the animation graph and ragdoll. Havok Behavior's character, graph, nodes and ragdoll driver, Havok
// Animation's skeletons, mappers and bindings, the hknp ragdoll, and the engine's BShkbAnimationGraph and its helpers.
// The probes that need an actor place one themselves; ragdolled NPCs and set graph variables are left as they are.

#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <string>
#include <vector>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID GRAPH_SETTLER = 0x20593;
        constexpr std::uint32_t GRAPH_PLACING_FRAMES = 900;
        constexpr std::uint32_t GRAPH_RAGDOLL_FRAMES = 300;

        std::string graphRtti(const void* a_object)
        {
            const auto name = a_object ? re::rttiName(a_object) : std::nullopt;
            return name ? name->name : std::string("<none>");
        }

        /**
         * The engine's own BSIRagdollDriver::IsPhysicsDrivenImpl over the manager's graphs, through the C++ template: true
         * when any graph is.
         */
        bool graphAnyPhysicsDriven(RE::BSAnimationGraphManager& a_manager)
        {
            bool driven = false;
            a_manager.ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                driven = a_graph && a_graph->IsPhysicsDrivenImpl();
                return !driven;
            });
            return driven;
        }

        /**
         * The ragdoll's bodies of a graph and how many of them the simulation has (broadPhaseId set). False without a
         * ragdoll in a world.
         */
        bool graphRagdollBodies(RE::BShkbAnimationGraph& a_graph, std::uint32_t& a_bodies, std::uint32_t& a_inWorld)
        {
            a_bodies = a_inWorld = 0;
            auto* driver = a_graph.character.ragdollDriver.get();
            auto* iface = driver ? static_cast<RE::hkbnpRagdollInterface*>(driver->ragdollInterface) : nullptr;
            auto* ragdoll = iface ? iface->ragdoll.get() : nullptr;
            auto* world = a_graph.physicsWorld;
            if (!ragdoll || !ragdoll->world || !world || !world->worldNP) {
                return false;
            }
            const RE::hknpBSWorld::WriteLock lock{ *world->worldNP };
            for (const auto id : ragdoll->bodyIds) {
                if (id.value == 0x7FFFFFFF) {
                    continue;
                }
                ++a_bodies;
                if (ragdoll->world->GetBody(id).broadPhaseId != 0xFFFFFFFF) {
                    ++a_inWorld;
                }
            }
            return a_bodies > 0;
        }

        struct GraphRagdollState
        {
            RE::ObjectRefHandle handle;
            bool killed{ false };
            std::uint32_t killedAt{ 0 };
            std::uint32_t phase{ 0 };
        };

        Step graphFinish(GraphRagdollState& a_state, Step a_step)
        {
            if (a_state.handle) {
                if (const auto reference = a_state.handle.get()) {
                    f4cf::game::deleteReference(*reference);
                }
            }
            a_state.handle = {};
            return a_step;
        }

        /**
         * The checks on one of the player's graphs. "ok" or what is wrong.
         */
        std::string graphCheckPlayerGraph(Context& ctx, RE::PlayerCharacter& a_player, RE::BShkbAnimationGraph& a_graph, std::size_t a_index)
        {
            if (graphRtti(&a_graph) != "BShkbAnimationGraph" || graphRtti(&a_graph.character) != "hkbCharacter") {
                return std::format("graph {} is a {} with a character {}", a_index, graphRtti(&a_graph), graphRtti(&a_graph.character));
            }
            if (a_graph.holder != &a_player) {
                return std::format("graph {}'s holder isn't the player", a_index);
            }
            const auto* thirdPerson = a_player.Get3D(false);
            const auto* firstPerson = a_player.Get3D(true);
            if (!a_graph.target || (a_graph.target != thirdPerson && a_graph.target != firstPerson)) {
                return std::format("graph {}'s target isn't one of the player's 3D roots", a_index);
            }
            const auto* cell = a_player.GetParentCell();
            const auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (a_graph.physicsWorld != world) {
                return std::format("graph {}'s physicsWorld isn't the cell's bhkWorld", a_index);
            }
            if (a_graph.HasRagdollImpl() != static_cast<bool>(a_graph.character.ragdollInterface)) {
                return std::format("graph {}: HasRagdollImpl doesn't follow character.ragdollInterface", a_index);
            }
            if (a_graph.character.ragdollInterface) {
                RE::hknpBSWorld* np = nullptr;
                RE::bhkWorld* bhk = nullptr;
                a_graph.GetRagdollPhysicsWorldImpl(np, bhk);
                if (bhk != world) {
                    return std::format("graph {}: GetRagdollPhysicsWorldImpl gives another bhkWorld", a_index);
                }
            }

            // the bone mapping, made again from the character's animation skeleton and the graph's target
            const auto* setup = a_graph.character.setup.get();
            const auto* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
            if (!skeleton) {
                return std::format("graph {} has no animation skeleton", a_index);
            }
            RE::BSTArray<RE::BSFlattenedBoneRef> bones;
            RE::BShkbUtils::CreateBoneMapping(RE::BSFixedString(), *skeleton, *a_graph.target, bones);
            if (bones.size() != static_cast<std::uint32_t>(skeleton->bones.size()) || bones.size() != a_graph.boneNodes.size()) {
                return std::format("graph {}: {} bones mapped, {} in the skeleton, {} in boneNodes", a_index, bones.size(), skeleton->bones.size(), a_graph.boneNodes.size());
            }
            std::uint32_t found = 0, same = 0;
            std::string differ;
            // the graph maps a bone without a node as the bone tree and its index; a mod may have the tree make the node later (FRIK
            // does for the fingers), and the bone is then found as that node
            const auto isSame = [](const RE::BSFlattenedBoneRef& a_mapped, const RE::BSFlattenedBoneRef& a_now) {
                if (a_mapped.object == a_now.object && a_mapped.boneIndex == a_now.boneIndex) {
                    return true;
                }
                return a_mapped.object && a_mapped.boneIndex >= 0 && a_now.object && a_now.boneIndex == -1 &&
                       static_cast<RE::BSFlattenedBoneTree*>(a_mapped.object.get())->GetBoneNode(a_mapped.boneIndex) == a_now.object.get();
            };
            const auto describe = [](const RE::BSFlattenedBoneRef& a_bone) {
                return a_bone.object ? std::format("{} {}", graphRtti(a_bone.object.get()), a_bone.boneIndex) : std::string("none");
            };
            for (std::uint32_t i = 0; i < bones.size(); ++i) {
                found += bones[i].object ? 1 : 0;
                if (isSame(a_graph.boneNodes[i], bones[i])) {
                    ++same;
                } else {
                    differ += std::format("{} {} ({}, now {}) ",
                        i,
                        skeleton->bones[i].name.c_str() ? skeleton->bones[i].name.c_str() : "",
                        describe(a_graph.boneNodes[i]),
                        describe(bones[i]));
                }
            }
            ctx.note(std::format("graph {} bones", a_index),
                std::format("{} of {} found, {} as in boneNodes{}", found, bones.size(), same, differ.empty() ? "" : "; other: " + differ));
            // a node the game made again since the graph mapped it (the weapon's, after an equip) may differ
            if (found == 0 || same + 2 < bones.size()) {
                return std::format("graph {}: CreateBoneMapping found {} bones, {} of {} as boneNodes has them", a_index, found, same, bones.size());
            }
            return "ok";
        }

        /**
         * The player's animation graph channels: the direction channel's owner and its slot 1 (PollChannelUpdateImpl).
         */
        std::string graphCheckChannels(Context& ctx, RE::PlayerCharacter& a_player, RE::BSAnimationGraphManager& a_manager)
        {
            using Direction = RE::BSTAnimationGraphDataChannel<RE::Actor, float, RE::ActorDirectionChannel>;
            using Speed = RE::BSTAnimationGraphDataChannel<RE::Actor, float, RE::ActorSpeedChannel>;
            const auto direction = REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTAnimationGraphDataChannel_Actor_float_ActorDirectionChannel_[0] }.address();
            const auto speed = REL::Relocation<std::uintptr_t>{ RE::VTABLE::BSTAnimationGraphDataChannel_Actor_float_ActorSpeedChannel_[0] }.address();
            std::uint32_t seen = 0;
            for (auto& entry : a_manager.boundChannel) {
                auto* channel = entry.get();
                if (!channel || graphRtti(channel).find("BSTAnimationGraphDataChannel") == std::string::npos) {
                    return "a bound channel is a " + graphRtti(channel);
                }
                const auto vtable = *reinterpret_cast<const std::uintptr_t*>(channel);
                if (vtable != direction && vtable != speed) {
                    continue;
                }
                const auto slot1 = *reinterpret_cast<const std::uintptr_t*>(vtable + 8);
                const auto bound = vtable == direction ? REL::Relocation<std::uintptr_t>{ REL::VariantID(377344, 2230863, 0xE3FDF0) }.address()
                                                       : REL::Relocation<std::uintptr_t>{ REL::VariantID(881764, 2230869, 0xE3FFD0) }.address();
                const auto* owner = vtable == direction ? static_cast<Direction*>(channel)->owner : static_cast<Speed*>(channel)->owner;
                if (slot1 != bound || owner != &a_player || channel->channelName.empty()) {
                    return std::format("{}: slot 1 {} the bound PollChannelUpdateImpl, owner {} the player, name '{}'",
                        graphRtti(channel),
                        slot1 == bound ? "is" : "isn't",
                        owner == &a_player ? "is" : "isn't",
                        channel->channelName.c_str());
                }
                channel->PollChannelUpdateImpl(false);
                const float value = vtable == direction ? static_cast<Direction*>(channel)->value : static_cast<Speed*>(channel)->value;
                if (!std::isfinite(value)) {
                    return std::format("{} polled a value that isn't finite", channel->channelName.c_str());
                }
                ctx.note(std::string("channel ") + channel->channelName.c_str(), std::format("{}", value));
                ++seen;
            }
            ctx.note("bound channels", std::format("{}, {} of them direction or speed", a_manager.boundChannel.size(), seen));
            return seen ? "ok" : "the player's graph manager has no direction or speed channel";
        }
    }

    REBENCH_PROBE("S26", "graph-player", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "The player's BShkbAnimationGraphs: RTTI, holder, target, physicsWorld, HasRagdollImpl, GetRagdollPhysicsWorldImpl, "
                           "CreateBoneMapping against boneNodes, ForEachAnimationGraph<HasRagdollFunctor> and the template, the direction/speed channels",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& holder = static_cast<RE::IAnimationGraphManagerHolder&>(*player);
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!holder.HasAnimationGraphManager() || !holder.GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty()) {
                return Step::fail("the player has no animation graph manager (HasAnimationGraphManager)");
            }
            bool anyRagdoll = false;
            std::size_t index = 0;
            for (auto& entry : manager->graph) {
                if (!entry) {
                    return Step::fail(std::format("graph {} is null", index));
                }
                anyRagdoll = anyRagdoll || static_cast<bool>(entry->character.ragdollInterface);
                const auto answer = graphCheckPlayerGraph(ctx, *player, *entry, index++);
                if (answer != "ok") {
                    return Step::fail(answer);
                }
            }
            RE::RagdollSystemUtils::HasRagdollFunctor hasRagdoll;
            manager->ForEachAnimationGraph(hasRagdoll);
            std::size_t counted = 0;
            manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>&) {
                ++counted;
                return true;
            });
            if (hasRagdoll.hasRagdoll != anyRagdoll || counted != manager->graph.size()) {
                return Step::fail(std::format("HasRagdollFunctor says {}, the characters {}; the template saw {} of {} graphs",
                    hasRagdoll.hasRagdoll,
                    anyRagdoll,
                    counted,
                    manager->graph.size()));
            }
            if (graphAnyPhysicsDriven(*manager)) {
                return Step::fail("a graph of the standing player is physics driven");
            }
            ctx.note("graphs", std::format("{}, ragdoll {}", manager->graph.size(), anyRagdoll));
            const auto channels = graphCheckChannels(ctx, *player, *manager);
            return channels == "ok" ? Step::pass("the player's graphs, bone maps, functors and channels agree") : Step::fail(channels);
        });

    REBENCH_PROBE("S26", "graph-ragdoll-functors", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1400,
            .description = "A placed settler, alive then killed: the RagdollSystemUtils functors through the engine's ForEachAnimationGraph "
                           "(HasRagdoll, SetPhysicsWorld, RemoveRagdollFromWorld, AddRagdollToWorld, the rest) and the template (ResetDrivers, physics driven), "
                           "read back from the ragdoll's bodies in the world",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<GraphRagdollState>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(GRAPH_SETTLER);
                if (!base) {
                    return Step::fail("there is no settler");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                state.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!actor || !actor->GetAnimationGraphManagerImpl(manager) || !manager) {
                return state.killed || ctx.frame() >= GRAPH_PLACING_FRAMES ? graphFinish(state, Step::fail("the settler or its graph manager is gone")) : Step::next();
            }
            if (!state.killed) {
                if (!actor->Get3D() || manager->graph.empty() || !manager->graph[0]) {
                    return ctx.frame() < GRAPH_PLACING_FRAMES ? Step::next() : graphFinish(state, Step::fail("the settler's 3D never loaded"));
                }
                if (graphAnyPhysicsDriven(*manager)) {
                    return graphFinish(state, Step::fail("a graph of the living settler is physics driven"));
                }
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0f, true, true);
                state.killed = true;
                state.killedAt = ctx.frame();
                return Step::next();
            }
            auto& graph = *manager->graph[0];
            std::uint32_t bodies = 0, inWorld = 0;
            switch (state.phase) {
            case 0: // wait for the ragdoll in the world
            {
                if (!graphRagdollBodies(graph, bodies, inWorld) || inWorld != bodies) {
                    return ctx.frame() - state.killedAt < GRAPH_RAGDOLL_FRAMES ? Step::next()
                                                                               : graphFinish(state, Step::fail("the killed settler's ragdoll never came into the world"));
                }
                RE::RagdollSystemUtils::HasRagdollFunctor hasRagdoll;
                manager->ForEachAnimationGraph(hasRagdoll);
                if (!hasRagdoll.hasRagdoll || !graphAnyPhysicsDriven(*manager)) {
                    return graphFinish(state,
                        Step::fail(std::format("ragdolled: HasRagdollFunctor {}, physics driven {}", hasRagdoll.hasRagdoll, graphAnyPhysicsDriven(*manager))));
                }
                RE::RagdollSystemUtils::SetPhysicsWorldFunctor setWorld;
                setWorld.world = graph.physicsWorld;
                manager->ForEachAnimationGraph(setWorld);
                const auto* cell = actor->GetParentCell();
                if (!setWorld.done || graph.physicsWorld != (cell ? cell->GetbhkWorld() : nullptr)) {
                    return graphFinish(state, Step::fail("SetPhysicsWorldFunctor: not done, or physicsWorld isn't the cell's bhkWorld"));
                }
                RE::RagdollSystemUtils::RemoveRagdollFromWorldFunctor remove;
                manager->ForEachAnimationGraph(remove);
                ctx.note("ragdoll bodies", std::format("{}", bodies));
                if (!remove.removed) {
                    return graphFinish(state, Step::fail("RemoveRagdollFromWorldFunctor removed nothing"));
                }
                state.phase = 1;
                return Step::next();
            }
            case 1: // out of the world by the engine's loop: add it again by the engine's loop
            case 3: // out of the world by the functor's own call: add it again by its own call
            {
                graphRagdollBodies(graph, bodies, inWorld);
                if (inWorld != 0) {
                    return graphFinish(state,
                        Step::fail(std::format("phase {}: after RemoveRagdollFromWorldFunctor {} of {} bodies are still in the world", state.phase, inWorld, bodies)));
                }
                RE::RagdollSystemUtils::AddRagdollToWorldFunctor add;
                if (state.phase == 1) {
                    manager->ForEachAnimationGraph(add);
                } else {
                    manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                        return add(a_graph);
                    });
                }
                if (!add.added) {
                    return graphFinish(state, Step::fail(std::format("phase {}: AddRagdollToWorldFunctor added nothing", state.phase)));
                }
                ++state.phase;
                return Step::next();
            }
            case 2: // back in the world: out again, by the functors' own calls through the template
            {
                graphRagdollBodies(graph, bodies, inWorld);
                if (bodies == 0 || inWorld != bodies) {
                    return graphFinish(state, Step::fail(std::format("after AddRagdollToWorldFunctor (the engine's loop) {} of {} bodies are in the world", inWorld, bodies)));
                }
                RE::RagdollSystemUtils::HasRagdollFunctor hasRagdoll;
                RE::RagdollSystemUtils::SetPhysicsWorldFunctor setWorld;
                setWorld.world = graph.physicsWorld;
                RE::RagdollSystemUtils::RemoveRagdollFromWorldFunctor remove;
                manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                    return hasRagdoll(a_graph);
                });
                manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                    return setWorld(a_graph);
                });
                manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                    return remove(a_graph);
                });
                if (!hasRagdoll.hasRagdoll || !setWorld.done || !remove.removed) {
                    return graphFinish(state,
                        Step::fail(std::format("the functors' own calls: hasRagdoll {}, set world {}, removed {}", hasRagdoll.hasRagdoll, setWorld.done, remove.removed)));
                }
                state.phase = 3;
                return Step::next();
            }
            default: // back in the world: the rest, each by the engine's loop and by its own call
            {
                graphRagdollBodies(graph, bodies, inWorld);
                if (bodies == 0 || inWorld != bodies) {
                    return graphFinish(state, Step::fail(std::format("after AddRagdollToWorldFunctor (its own call) {} of {} bodies are in the world", inWorld, bodies)));
                }
                RE::RagdollSystemUtils::UpdateRagdollConstraints constraints, constraintsOwn;
                RE::RagdollSystemUtils::RemoveAttachmentsFromWorldFunctor attachments, attachmentsOwn;
                RE::RagdollSystemUtils::RestoreOriginalMassInRagdollFunctor mass, massOwn;
                RE::RagdollSystemUtils::ResetDriversFunctor reset;
                manager->ForEachAnimationGraph(constraints);
                manager->ForEachAnimationGraph(attachments);
                manager->ForEachAnimationGraph(mass);
                manager->ForEachAnimationGraph([&](RE::BSTSmartPointer<RE::BShkbAnimationGraph>& a_graph) {
                    return constraintsOwn(a_graph) && attachmentsOwn(a_graph) && massOwn(a_graph) && reset(a_graph);
                });
                if (!constraints.done || !attachments.done || !mass.done || !constraintsOwn.done || !attachmentsOwn.done || !massOwn.done || !reset.done) {
                    return graphFinish(state,
                        Step::fail(std::format("done: constraints {}/{}, attachments {}/{}, mass {}/{}, reset {}",
                            constraints.done,
                            constraintsOwn.done,
                            attachments.done,
                            attachmentsOwn.done,
                            mass.done,
                            massOwn.done,
                            reset.done)));
                }
                return graphFinish(state, Step::pass("the functors took the ragdoll out of the world and back twice (the engine's loops, their own calls) and ran on every graph"));
            }
            }
        });
}

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID BEH_SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t BEH_PLACING_FRAMES = 900;

        std::string behRtti(const void* a_object)
        {
            if (!a_object) {
                return "null";
            }
            const auto name = re::rttiName(a_object);
            return name ? name->name : std::string("no RTTI");
        }

        /**
         * The reference's animation graphs, through IAnimationGraphManagerHolder.
         */
        std::vector<RE::BShkbAnimationGraph*> behGraphs(RE::TESObjectREFR& a_ref, RE::BSTSmartPointer<RE::BSAnimationGraphManager>& a_manager)
        {
            std::vector<RE::BShkbAnimationGraph*> graphs;
            if (a_ref.GetAnimationGraphManagerImpl(a_manager) && a_manager) {
                for (std::uint32_t i = 0; i < a_manager->graph.size(); ++i) {
                    if (auto* graph = a_manager->graph[i].get()) {
                        graphs.push_back(graph);
                    }
                }
            }
            return graphs;
        }

        // --- Havok's transform algebra, written out here to check the engine's against

        struct BehQuat
        {
            float x, y, z, w;
        };

        BehQuat behQuat(const RE::hkQuaternionf& a_q)
        {
            return { a_q.vec.x, a_q.vec.y, a_q.vec.z, a_q.vec.w };
        }

        BehQuat behMul(const BehQuat& a, const BehQuat& b)
        {
            return { a.w * b.x + b.w * a.x + (a.y * b.z - a.z * b.y),
                a.w * b.y + b.w * a.y + (a.z * b.x - a.x * b.z),
                a.w * b.z + b.w * a.z + (a.x * b.y - a.y * b.x),
                a.w * b.w - (a.x * b.x + a.y * b.y + a.z * b.z) };
        }

        std::array<float, 3> behRotate(const BehQuat& q, const std::array<float, 3>& v)
        {
            // v + 2w (q x v) + 2 q x (q x v)
            const std::array<float, 3> c{ q.y * v[2] - q.z * v[1], q.z * v[0] - q.x * v[2], q.x * v[1] - q.y * v[0] };
            const std::array<float, 3> cc{ q.y * c[2] - q.z * c[1], q.z * c[0] - q.x * c[2], q.x * c[1] - q.y * c[0] };
            return { v[0] + 2 * (q.w * c[0] + cc[0]), v[1] + 2 * (q.w * c[1] + cc[1]), v[2] + 2 * (q.w * c[2] + cc[2]) };
        }

        RE::hkQsTransformf behCompose(const RE::hkQsTransformf& a, const RE::hkQsTransformf& b)
        {
            RE::hkQsTransformf out;
            const std::array<float, 3> scaled{ a.scale.x * b.translation.x, a.scale.y * b.translation.y, a.scale.z * b.translation.z };
            const auto t = behRotate(behQuat(a.rotation), scaled);
            out.translation.x = a.translation.x + t[0];
            out.translation.y = a.translation.y + t[1];
            out.translation.z = a.translation.z + t[2];
            const auto r = behMul(behQuat(a.rotation), behQuat(b.rotation));
            out.rotation.vec.x = r.x;
            out.rotation.vec.y = r.y;
            out.rotation.vec.z = r.z;
            out.rotation.vec.w = r.w;
            out.scale.x = a.scale.x * b.scale.x;
            out.scale.y = a.scale.y * b.scale.y;
            out.scale.z = a.scale.z * b.scale.z;
            out.scale.w = 1.0f;
            return out;
        }

        /**
         * How far apart two transforms are: translation distance plus the rotation's difference (sign-free).
         */
        float behDistance(const RE::hkQsTransformf& a, const RE::hkQsTransformf& b)
        {
            const float dt = std::hypot(a.translation.x - b.translation.x, a.translation.y - b.translation.y, a.translation.z - b.translation.z);
            const auto qa = behQuat(a.rotation);
            const auto qb = behQuat(b.rotation);
            const float dot = std::fabs(qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w);
            return dt + (1.0f - std::fmin(dot, 1.0f));
        }

        bool behFinite(const RE::hkQsTransformf& a)
        {
            return std::isfinite(a.translation.x) && std::isfinite(a.translation.y) && std::isfinite(a.translation.z) && std::isfinite(a.rotation.vec.x) &&
                   std::isfinite(a.rotation.vec.w);
        }

        /**
         * The skeleton's reference pose in model space, composed here from its local one.
         */
        std::vector<RE::hkQsTransformf> behModelPose(const RE::hkaSkeleton& a_skeleton)
        {
            std::vector<RE::hkQsTransformf> model(a_skeleton.referencePose.size());
            for (std::int32_t i = 0; i < a_skeleton.referencePose.size(); ++i) {
                const auto parent = a_skeleton.parentIndices[i];
                model[i] = parent < 0 ? a_skeleton.referencePose[i] : behCompose(model[parent], a_skeleton.referencePose[i]);
            }
            return model;
        }

        std::int32_t behCompareCalls = 0;

        std::int32_t behCompareNoCase(const char* a_lhs, const char* a_rhs)
        {
            ++behCompareCalls;
            return _stricmp(a_lhs, a_rhs);
        }

        /**
         * The skeleton's checks: its arrays agree, parents come first, FindBoneWithName finds each bone by its name (also
         * with a compare function of the probe's, in upper case) and nothing for a made-up one, and
         * TransformLocalPoseToWorldPose matches the probe's own composition.
         */
        std::string behCheckSkeleton(Context& ctx, const RE::hkaSkeleton& a_skeleton, const char* a_what, bool a_namesOptional = false)
        {
            const auto bones = a_skeleton.bones.size();
            if (bones <= 0 || a_skeleton.parentIndices.size() != bones || a_skeleton.referencePose.size() != bones) {
                return std::format("{}: {} bones, {} parents, {} reference transforms", a_what, bones, a_skeleton.parentIndices.size(), a_skeleton.referencePose.size());
            }
            std::int32_t unnamed = 0;
            for (std::int32_t i = 0; i < bones; ++i) {
                if (a_skeleton.parentIndices[i] >= i || a_skeleton.parentIndices[i] < -1) {
                    return std::format("{}: bone {}'s parent is {}", a_what, i, a_skeleton.parentIndices[i]);
                }
                if (!a_skeleton.bones[i].name.c_str()) {
                    if (!a_namesOptional) {
                        return std::format("{}: bone {} has no name", a_what, i);
                    }
                    ++unnamed;
                }
            }
            ctx.note(std::format("{} names", a_what),
                std::format("skeleton \"{}\", {} of {} bones without a name", a_skeleton.name.c_str() ? a_skeleton.name.c_str() : "(null)", unnamed, bones));
            // FindBoneWithName compares every bone's name and crashes on a null one: only a fully named skeleton is searched
            for (std::int32_t i = 0; i < bones && unnamed == 0; ++i) {
                const char* name = a_skeleton.bones[i].name.c_str();
                const auto found = RE::hkaSkeletonUtils::FindBoneWithName(a_skeleton, name);
                if (found < 0 || found > i || std::strcmp(a_skeleton.bones[found].name.c_str(), name) != 0) {
                    return std::format("{}: FindBoneWithName(\"{}\") gave {}, the bone is {}", a_what, name, found, i);
                }
            }
            if (unnamed == 0 && RE::hkaSkeletonUtils::FindBoneWithName(a_skeleton, "REBench no such bone") != -1) {
                return std::format("{}: FindBoneWithName found a made-up bone", a_what);
            }
            const char* last = unnamed == 0 ? a_skeleton.bones[bones - 1].name.c_str() : nullptr;
            std::string upper(last ? last : "");
            for (auto& c : upper) {
                c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            }
            behCompareCalls = 0;
            const auto byCompare = last ? RE::hkaSkeletonUtils::FindBoneWithName(a_skeleton, upper.c_str(), behCompareNoCase) : -1;
            if (last && (byCompare < 0 || _stricmp(a_skeleton.bones[byCompare].name.c_str(), last) != 0 || behCompareCalls == 0)) {
                return std::format("{}: FindBoneWithName(\"{}\", no case) gave {} after {} compares", a_what, upper, byCompare, behCompareCalls);
            }
            // a world pose under a turned and moved root, by the engine and here
            RE::hkQsTransformf worldFromModel;
            const float half = 0.6f;
            worldFromModel.rotation.vec.z = std::sin(half);
            worldFromModel.rotation.vec.w = std::cos(half);
            worldFromModel.translation.x = 3.0f;
            worldFromModel.translation.y = -7.0f;
            worldFromModel.translation.z = 1.5f;
            worldFromModel.scale.x = worldFromModel.scale.y = worldFromModel.scale.z = worldFromModel.scale.w = 1.0f;
            std::vector<RE::hkQsTransformf> world(bones);
            RE::hkaSkeletonUtils::TransformLocalPoseToWorldPose(bones, a_skeleton.parentIndices.data(), worldFromModel, a_skeleton.referencePose.data(), world.data());
            const auto model = behModelPose(a_skeleton);
            float worst = 0.0f;
            for (std::int32_t i = 0; i < bones; ++i) {
                worst = std::fmax(worst, behDistance(world[i], behCompose(worldFromModel, model[i])));
            }
            ctx.note(std::format("{} bones", a_what), std::format("{}, worst world-pose difference {:.5f}", bones, worst));
            if (!(worst < 0.01f)) {
                return std::format("{}: TransformLocalPoseToWorldPose differs from the composition by {}", a_what, worst);
            }
            return {};
        }

        /**
         * The graph's clones: GetNodeClone of each template in the template-to-clone map is the map's clone, and every
         * clip generator among them has a name, a playback mode, and (when active) a binding whose animation's type is
         * its class.
         */
        std::string behCheckClones(Context& ctx, RE::hkbBehaviorGraph& a_graph, std::uint32_t& a_clips, std::uint32_t& a_bound)
        {
            auto* map = a_graph.nodeTemplateToCloneMap;
            if (!map) {
                auto* root = a_graph.rootGenerator.get();
                return root && a_graph.GetNodeClone(root) != root ? "GetNodeClone without a clone map didn't give the node back" : "";
            }
            std::uint32_t checked = 0;
            for (std::int32_t i = 0; i <= map->map.hashMod; ++i) {
                const auto& pair = map->map.elem[i];
                if (pair.key == ~std::uint64_t{ 0 } || pair.key == 0) {
                    continue;
                }
                auto* templateNode = reinterpret_cast<RE::hkbNode*>(pair.key);
                auto* clone = reinterpret_cast<RE::hkbNode*>(pair.value);
                if (a_graph.GetNodeClone(templateNode) != clone) {
                    return std::format("GetNodeClone of template {} isn't the map's clone", static_cast<const void*>(templateNode));
                }
                ++checked;
                if (!clone || behRtti(clone) != "hkbClipGenerator") {
                    continue;
                }
                ++a_clips;
                auto* clip = static_cast<RE::hkbClipGenerator*>(clone);
                if (clip->animationName.empty() || static_cast<std::int8_t>(clip->mode) < 0 || static_cast<std::int8_t>(clip->mode) > 3 || !std::isfinite(clip->playbackSpeed)) {
                    return std::format("clip {}: name \"{}\", mode {}, speed {}",
                        static_cast<const void*>(clip),
                        clip->animationName.c_str() ? clip->animationName.c_str() : "",
                        static_cast<int>(clip->mode),
                        clip->playbackSpeed);
                }
                if (auto* binding = clip->binding) {
                    ++a_bound;
                    const auto bindingClass = behRtti(binding);
                    auto* animation = binding->animation.get();
                    const auto animationClass = behRtti(animation);
                    using Type = RE::hkaAnimation::AnimationType;
                    const char* expected = !animation                                      ? ""
                                           : animation->type == Type::kSplineCompressed    ? "hkaSplineCompressedAnimation"
                                           : animation->type == Type::kInterleaved         ? "hkaInterleavedUncompressedAnimation"
                                           : animation->type == Type::kQuantizedCompressed ? "hkaQuantizedAnimation"
                                                                                           :
                                                                                           // kUnknown: a class of Havok's own type (hkaLosslessCompressedAnimation)
                                               animation->type == Type::kUnknown && animationClass.starts_with("hka") && animationClass.ends_with("Animation")
                                               ? animationClass.c_str()
                                               : "";
                    if (bindingClass != "hkaAnimationBinding" || !animation || animationClass != expected || !(animation->duration >= 0.0f)) {
                        return std::format("clip \"{}\": binding {}, animation {} of type {} ({} s)",
                            clip->animationName.c_str(),
                            bindingClass,
                            animationClass,
                            animation ? static_cast<int>(animation->type) : -1,
                            animation ? animation->duration : 0.0f);
                    }
                    if (a_bound == 1) {
                        ctx.note("a bound clip",
                            std::format("\"{}\": {} of {:.2f} s, {} transform tracks",
                                clip->animationName.c_str(),
                                animationClass,
                                animation->duration,
                                animation->numberOfTransformTracks));
                    }
                }
            }
            ctx.note("clones checked", std::to_string(checked));
            return {};
        }

        std::string behCheckGraphs(Context& ctx, RE::TESObjectREFR& a_ref)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            const auto graphs = behGraphs(a_ref, manager);
            if (graphs.empty()) {
                return "the reference has no animation graph";
            }
            std::uint32_t clips = 0, bound = 0;
            for (std::size_t g = 0; g < graphs.size(); ++g) {
                auto& character = graphs[g]->character;
                const auto what = std::format("graph {}", g);
                if (behRtti(&character) != "hkbCharacter") {
                    return std::format("{}: the character is {}", what, behRtti(&character));
                }
                auto* setup = character.setup.get();
                auto* behavior = character.behaviorGraph.get();
                if (behRtti(setup) != "hkbCharacterSetup" || behRtti(behavior) != "hkbBehaviorGraph") {
                    return std::format("{}: setup {}, behavior {}", what, behRtti(setup), behRtti(behavior));
                }
                auto* skeleton = setup->animationSkeleton.get();
                if (behRtti(skeleton) != "hkaSkeleton") {
                    return std::format("{}: the animation skeleton is {}", what, behRtti(skeleton));
                }
                if (auto error = behCheckSkeleton(ctx, *skeleton, what.c_str()); !error.empty()) {
                    return error;
                }
                for (auto* mapper : { setup->ragdollToAnimationSkeletonMapper.get(), setup->animationToRagdollSkeletonMapper.get() }) {
                    if (mapper && (behRtti(mapper) != "hkaSkeletonMapper" || behRtti(mapper->mapping.skeletonA.get()) != "hkaSkeleton" ||
                                      behRtti(mapper->mapping.skeletonB.get()) != "hkaSkeleton")) {
                        return std::format("{}: a mapper is {} of {} and {}",
                            what,
                            behRtti(mapper),
                            behRtti(mapper->mapping.skeletonA.get()),
                            behRtti(mapper->mapping.skeletonB.get()));
                    }
                }
                auto* root = behavior->rootGenerator.get();
                if (!root || behRtti(root) == "no RTTI" || (behavior->templateGraph && behRtti(behavior->templateGraph.get()) != "hkbBehaviorGraph")) {
                    return std::format("{}: root generator {}, template {}", what, behRtti(root), behRtti(behavior->templateGraph.get()));
                }
                // the queue is a ring buffer: its counters stay inside it, or at its end until the next use wraps them
                if (auto* queue = character.eventQueue) {
                    if (queue->elementsInUse < 0 || queue->elementsInUse > queue->capacity ||
                        (queue->capacity > 0 && (queue->head > queue->capacity || queue->tail > queue->capacity))) {
                        return std::format("{}: event queue {} of {}, head {}, tail {}", what, queue->elementsInUse, queue->capacity, queue->head, queue->tail);
                    }
                } else {
                    return std::format("{}: the character has no event queue", what);
                }
                ctx.note(what,
                    std::format("behavior {} ({}), root {} \"{}\", {} active, setup mappers {}/{}",
                        behRtti(behavior),
                        behavior->name.c_str() ? behavior->name.c_str() : "",
                        behRtti(root),
                        root->name.c_str() ? root->name.c_str() : "",
                        behavior->isActive,
                        static_cast<bool>(setup->ragdollToAnimationSkeletonMapper),
                        static_cast<bool>(setup->animationToRagdollSkeletonMapper)));
                if (auto error = behCheckClones(ctx, *behavior, clips, bound); !error.empty()) {
                    return std::format("{}: {}", what, error);
                }
            }
            ctx.note("clip generators", std::format("{}, {} with a binding", clips, bound));
            if (clips == 0) {
                return "no graph has a clip generator among its clones";
            }
            return {};
        }

        struct BehPlaced
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        Step behFinish(Context& ctx, BehPlaced& a_placed, Step a_outcome)
        {
            if (const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_placed = {};
            return a_outcome;
        }

        /**
         * MapPose of the settler's animation-to-ragdoll mapper on skeleton A's reference pose (model space, composed
         * here): every output is finite, and each bone lands within 4 units of skeleton B's own reference pose.
         */
        std::string behCheckMapper(Context& ctx, RE::Actor& a_actor)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            for (auto* graph : behGraphs(a_actor, manager)) {
                auto* setup = graph->character.setup.get();
                auto* mapper = setup ? setup->animationToRagdollSkeletonMapper.get() : nullptr;
                if (!mapper) {
                    continue;
                }
                const auto* a = mapper->mapping.skeletonA.get();
                const auto* b = mapper->mapping.skeletonB.get();
                if (!a || !b) {
                    return "the mapper has no skeletons";
                }
                if (auto error = behCheckSkeleton(ctx, *b, "ragdoll skeleton", true); !error.empty()) {
                    return error;
                }
                const auto poseA = behModelPose(*a);
                const auto poseB = behModelPose(*b);
                auto out = poseB;
                mapper->MapPose(poseA.data(), b->referencePose.data(), out.data(), RE::hkaSkeletonMapper::ConstraintSource::kNoConstraints);
                std::int32_t close = 0;
                float worst = 0.0f;
                for (std::size_t i = 0; i < out.size(); ++i) {
                    if (!behFinite(out[i])) {
                        return std::format("MapPose wrote a non-finite transform for bone {}", i);
                    }
                    const float d = behDistance(out[i], poseB[i]);
                    worst = std::fmax(worst, d);
                    // the two reference poses differ by a few units (2.4 at most on VR's settler, of a body ~128 tall)
                    close += d < 4.0f ? 1 : 0;
                }
                ctx.note("mapper",
                    std::format("{} -> {} bones ({} -> {}), type {}, {} of {} land on B's reference pose, worst {:.3f}",
                        a->bones.size(),
                        b->bones.size(),
                        a->name.c_str() ? a->name.c_str() : "",
                        b->name.c_str() ? b->name.c_str() : "",
                        static_cast<int>(mapper->mapping.mappingType),
                        close,
                        out.size(),
                        worst));
                if (close < static_cast<std::int32_t>(out.size())) {
                    return std::format("only {} of {} mapped bones land on the reference pose", close, out.size());
                }
                return {};
            }
            return "the settler has no animation-to-ragdoll mapper";
        }

        constexpr std::uint64_t BEH_CLIP_ACTIVATE[] = { 752071, 2261060 };
        constexpr std::uint64_t BEH_CLIP_DEACTIVATE[] = { 707979, 2261062 };
        constexpr std::uint64_t BEH_BLEND_UPDATE[] = { 1547691, 2282534 };

        std::uintptr_t behAddress(const std::uint64_t (&a_ids)[2], std::uintptr_t a_vr)
        {
#ifdef ENABLE_FALLOUT_VR
            (void)a_ids;
            return REL::Module::get().base() + a_vr;
#else
            (void)a_vr;
            return REL::RelocationID(a_ids[0], a_ids[1]).address();
#endif
        }
    }

    REBENCH_PROBE("S26", "behavior-character", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "The player's graphs: hkbCharacter, setup, behavior graph and skeleton by RTTI; FindBoneWithName, TransformLocalPoseToWorldPose, "
                           "GetNodeClone against the clone map; clip generators, bindings and animations",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::fail("no player");
            }
            const auto error = behCheckGraphs(ctx, *player);
            return error.empty() ? Step::pass("the player's graphs read as Havok's classes") : Step::fail(error);
        });

    REBENCH_PROBE("S26", "behavior-event-queue", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 1,
            .description = "hkbEventQueue::EnqueueAll copies a queue's events in order and leaves them in it, on queues in the probe's own buffers",
        },
        [](Context&) -> Step {
            std::array<RE::hkbEvent, 4> sourceBuffer{};
            std::array<RE::hkbEvent, 8> targetBuffer{};
            RE::hkbEventQueue source, target;
            source.data = sourceBuffer.data();
            source.capacity = 4;
            // three events, the ring already wrapped: head 2, tail 1
            const std::int32_t ids[] = { 11, 22, 33 };
            source.head = 2;
            for (std::int32_t i = 0; i < 3; ++i) {
                sourceBuffer[(2 + i) % 4] = RE::hkbEvent{ ids[i], nullptr, reinterpret_cast<const void*>(std::uintptr_t{ 0x100 } + i) };
            }
            source.tail = 1;
            source.elementsInUse = 3;
            target.data = targetBuffer.data();
            target.capacity = 8;
            target.head = target.tail = 7;
            target.elementsInUse = 0;
            source.EnqueueAll(target);
            if (target.elementsInUse != 0) {
                return Step::fail("EnqueueAll changed the queue it was given as its argument's target");
            }
            target.EnqueueAll(source);
            if (target.elementsInUse != 3 || source.elementsInUse != 3 || target.data != targetBuffer.data() || source.data != sourceBuffer.data()) {
                return Step::fail(std::format("after EnqueueAll: {} events in the queue, {} left in the source", target.elementsInUse, source.elementsInUse));
            }
            for (std::int32_t i = 0; i < 3; ++i) {
                const auto& copied = targetBuffer[(7 + i) % 8];
                const auto& kept = sourceBuffer[(source.head + i) % 4];
                if (copied.id != ids[i] || copied.sender != reinterpret_cast<const void*>(std::uintptr_t{ 0x100 } + i) || kept.id != ids[i]) {
                    return Step::fail(std::format("event {}: copied {}, kept {}", i, copied.id, kept.id));
                }
            }
            return Step::pass("EnqueueAll copied three events in order and the source kept them");
        });

    REBENCH_PROBE("S26", "behavior-ragdoll-mapper", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "A placed settler's graphs as behavior-character checks the player's, and hkaSkeletonMapper::MapPose of its animation-to-ragdoll mapper",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<BehPlaced>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(BEH_SETTLER);
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!base || !player) {
                    return Step::fail("there is no settler or player");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 250.0f;
                position.y += std::cos(player->data.angle.z) * 250.0f;
                placed.handle = f4cf::game::placeInWorld(*base, position, player->data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!actor || !actor->Get3D() || behGraphs(*actor, manager).empty() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                return ++placed.waited > BEH_PLACING_FRAMES ? behFinish(ctx, placed, Step::fail("the settler's graphs never loaded")) : Step::next();
            }
            if (auto error = behCheckGraphs(ctx, *actor); !error.empty()) {
                return behFinish(ctx, placed, Step::fail("settler: " + error));
            }
            const auto error = behCheckMapper(ctx, *actor);
            return behFinish(ctx, placed, error.empty() ? Step::pass("the settler's graphs and its mapper's MapPose check out") : Step::fail(error));
        });

    REBENCH_PROBE("S26", "behavior-slots", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 1,
            .description = "hkbClipGenerator::Activate and Deactivate are its vtable's slots 7 and 10, hkbBlendingTransitionEffect::Update its slot 8",
        },
        [](Context& ctx) -> Step {
            const auto* clip = reinterpret_cast<const std::uintptr_t*>(RE::VTABLE::hkbClipGenerator[0].address());
            const auto* blend = reinterpret_cast<const std::uintptr_t*>(RE::VTABLE::hkbBlendingTransitionEffect[0].address());
            const auto base = REL::Module::get().base();
            ctx.note("slots", std::format("clip 7 {:X} 10 {:X}, blend 8 {:X}", clip[7] - base, clip[10] - base, blend[8] - base));
            if (clip[7] != behAddress(BEH_CLIP_ACTIVATE, 0x192CA40) || clip[10] != behAddress(BEH_CLIP_DEACTIVATE, 0x192D510) ||
                blend[8] != behAddress(BEH_BLEND_UPDATE, 0x1F79FA0)) {
                return Step::fail("the bound addresses aren't the vtables' slots");
            }
            return Step::pass("Activate, Deactivate and the blend's Update are the vtables' slots");
        });
}

namespace re_bench::probe
{
    namespace
    {
        constexpr RE::TESFormID RAG_SETTLER = 0x20593;
        constexpr std::uint32_t RAG_PLACING_FRAMES = 900;
        constexpr std::uint32_t RAG_RAGDOLL_FRAMES = 300;

        std::string ragRtti(const void* a_object)
        {
            const auto name = a_object ? re::rttiName(a_object) : std::nullopt;
            return name ? name->name : std::string("<none>");
        }

        bool ragNear(float a_value, float a_expected)
        {
            return std::fabs(a_value - a_expected) < 1.0e-4f;
        }

        bool ragVectorIs(const RE::hkVector4f& a_vector, float a_x, float a_y, float a_z)
        {
            const auto* v = reinterpret_cast<const float*>(&a_vector);
            return ragNear(v[0], a_x) && ragNear(v[1], a_y) && ragNear(v[2], a_z);
        }

        std::uint16_t ragRefCount(const RE::hkReferencedObject* a_object)
        {
            return static_cast<std::uint16_t>(a_object->memSizeAndRefCount & 0xFFFF);
        }

        struct RagState
        {
            RE::ObjectRefHandle handle;
            std::uint32_t killedAt = 0;
            bool killed = false;
        };

        Step ragFinish(Context& ctx, RagState& a_state, Step a_outcome)
        {
            if (const auto reference = a_state.handle ? a_state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_state = {};
            return a_outcome;
        }

        /**
         * The checks on a ragdolled settler. An empty text when its ragdoll isn't in the world yet.
         */
        std::string ragCheckDriver(Context& ctx, RE::Actor& a_actor, bool& a_done)
        {
            a_done = false;
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!a_actor.GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty()) {
                return {};
            }
            auto* graph = manager->graph[0].get();
            auto& character = graph->character;
            auto* driver = character.ragdollDriver.get();
            auto* iface = driver ? static_cast<RE::hkbnpRagdollInterface*>(driver->ragdollInterface) : nullptr;
            if (!driver || !iface || !iface->ragdoll || !iface->ragdoll->world) {
                return {};
            }
            a_done = true;
            if (ragRtti(driver) != "hkbRagdollDriver") {
                return "the character's ragdollDriver is a " + ragRtti(driver);
            }
            if (driver->character != &character) {
                return "hkbRagdollDriver::character isn't the graph's character";
            }
            if (ragRtti(iface) != "hkbnpRagdollInterface" || character.ragdollInterface.get() != driver->ragdollInterface) {
                return "the driver's ragdollInterface is a " + ragRtti(iface) + ", the character's another";
            }
            const auto* cell = a_actor.GetParentCell();
            const auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world) {
                return "the settler's cell has no bhkWorld";
            }
            // the world's lock for the reads and the calls that change its bodies and constraints
            const RE::hknpBSWorld::WriteLock lock{ *world->worldNP };
            auto* physics = iface->physicsInterface.get();
            if (physics != world->behaviorInterface.get() || ragRtti(physics) != "hkbnpPhysicsInterface") {
                return "hkbnpRagdollInterface::physicsInterface is a " + ragRtti(physics) + ", not bhkWorld::behaviorInterface";
            }
            if (static_cast<const void*>(physics->world.get()) != static_cast<const void*>(world->worldNP.get())) {
                return "hkbnpPhysicsInterface::world isn't bhkWorld::worldNP";
            }
            auto* ragdoll = iface->ragdoll.get();
            if (ragRtti(ragdoll) != "hknpRagdoll" || ragRtti(ragdoll->data.get()) != "hknpRagdollData") {
                return "the interface's ragdoll is a " + ragRtti(ragdoll) + " with data " + ragRtti(ragdoll->data.get());
            }
            if (static_cast<const void*>(ragdoll->world.get()) != static_cast<const void*>(physics->world.get())) {
                return "the ragdoll's world isn't the physics interface's";
            }
            const auto* skeleton = ragdoll->skeleton.get();
            if (iface->GetSkeleton() != skeleton || ragRtti(skeleton) != "hkaSkeleton") {
                return "GetSkeleton (slot 0A) isn't hknpRagdoll::skeleton, a " + ragRtti(skeleton);
            }
            const auto* data = static_cast<const RE::hknpRagdollData*>(ragdoll->data.get());
            const auto bones = skeleton->bones.size();
            if (ragdoll->boneToBodyMap.size() != bones || data->skeleton.get() != skeleton || data->boneToBodyMap.size() != bones) {
                return std::format("boneToBodyMap has {} entries (data {}), the skeleton {} bones", ragdoll->boneToBodyMap.size(), data->boneToBodyMap.size(), bones);
            }
            ctx.note("ragdoll", std::format("{} bones, {} bodies, {} constraints", bones, ragdoll->bodyIds.size(), ragdoll->constraintIds.size()));
            auto* hknp = ragdoll->world.get();
            std::int32_t firstBone = -1;
            for (std::int32_t bone = 0; bone < static_cast<std::int32_t>(bones); ++bone) {
                const auto index = ragdoll->boneToBodyMap[bone];
                if (index < 0) {
                    continue;
                }
                if (index >= static_cast<std::int32_t>(ragdoll->bodyIds.size())) {
                    return std::format("bone {} maps to body {} of {}", bone, index, ragdoll->bodyIds.size());
                }
                const auto& body = hknp->GetBody(ragdoll->bodyIds[index]);
                const auto owner = ragRtti(reinterpret_cast<const void*>(body.userData));
                if (owner.find("bhkNPCollisionObject") == std::string::npos) {
                    return std::format("the body of bone {} belongs to a {}", bone, owner);
                }
                if (firstBone < 0) {
                    firstBone = bone;
                }
            }
            if (firstBone < 0) {
                return "no bone has a body";
            }
            std::uint32_t ragdollDatas = 0;
            for (const auto id : ragdoll->constraintIds) {
                const auto& constraint = hknp->constraintManager.constraintBuffer[id.value];
                if (ragRtti(constraint.constraintData) == "hkpRagdollConstraintData") {
                    ++ragdollDatas;
                }
            }
            ctx.note("constraint datas", std::format("{} of {} are hkpRagdollConstraintData", ragdollDatas, ragdoll->constraintIds.size()));

            // SetRigidBodyDisabled marks the bone of the body, and clears it again
            const auto body = ragdoll->bodyIds[ragdoll->boneToBodyMap[firstBone]];
            const auto bit = [&] {
                return iface->disabledBones.Get(firstBone);
            };
            const bool before = bit();
            iface->SetRigidBodyDisabled(body, true);
            const bool set = bit();
            iface->SetRigidBodyDisabled(body, false);
            if (before || !set || bit()) {
                return std::format("SetRigidBodyDisabled on bone {}: bit {} before, {} set, {} cleared", firstBone, before, set, bit());
            }

            // a second ragdoll from the same data, made but not added: its bodies, skeleton and map are the data's
            RE::hkTransformf identity;
            identity.SetIdentity();
            if (auto* copy = RE::hknpRagdoll::Create(data, hknp, identity, RE::hknpWorld::AdditionMode::kDoNotAddBody)) {
                const bool same = ragRtti(copy) == "hknpRagdoll" && copy->skeleton.get() == skeleton && copy->boneToBodyMap.size() == bones &&
                                  copy->bodyIds.size() == ragdoll->bodyIds.size() && copy->world.get() == hknp && copy->data.get() == data;
                const auto bodies = copy->bodyIds.size();
                copy->RemoveReference();
                if (!same) {
                    return std::format("hknpRagdoll::Create: a {} with {} bodies, its skeleton or map not the data's", ragRtti(copy), bodies);
                }
            } else {
                return "hknpRagdoll::Create gave null";
            }

            // ScalePose copies the transforms and scales their translations by a_scale times a fixed factor
            RE::hkQsTransformf in[2]{};
            in[0].translation = RE::hkVector4f(1.0f, 2.0f, 3.0f);
            in[1].translation = RE::hkVector4f(-4.0f, 5.0f, 0.5f);
            in[0].rotation.vec = RE::hkVector4f(0.0f, 0.0f, 0.0f, 1.0f);
            in[1].rotation.vec = RE::hkVector4f(0.0f, 0.6f, 0.0f, 0.8f);
            RE::hkQsTransformf one[2]{}, two[2]{};
            RE::hkbRagdollDriver::ScalePose(false, 2, in, one, 1.0f);
            RE::hkbRagdollDriver::ScalePose(false, 2, in, two, 2.0f);
            const float k = one[0].translation.x;
            if (std::fabs(k) < 1.0e-6f || !ragNear(one[0].translation.z / k, 3.0f) || !ragNear(one[1].translation.x / k, -4.0f) || !ragNear(two[1].translation.y / k, 10.0f) ||
                !ragVectorIs(one[1].rotation.vec, 0.0f, 0.6f, 0.0f)) {
                return std::format("ScalePose: factor {}, then {} {} {}", k, one[0].translation.z, one[1].translation.x, two[1].translation.y);
            }
            ctx.note("ScalePose factor", std::format("{}", k));

            // the powered controller and its motors, while the driver has one
            if (auto* powered = driver->ragdollPoweredController) {
                const auto* controller = static_cast<RE::hkbnpRagdollPoweredConstraintController*>(powered);
                auto* motors = controller->motorController;
                if (ragRtti(powered) != "hkbnpRagdollPoweredConstraintController" || ragRtti(motors) != "hknpRagdollMotorController" || motors->ragdoll.get() != ragdoll) {
                    return "the powered controller is a " + ragRtti(powered) + " with " + ragRtti(motors);
                }
                const auto done = motors->UpdateMotors();
                ctx.note("motor controller", std::format("UpdateMotors did {} constraints", done));
                if (done < 0 || done > 200) {
                    return std::format("UpdateMotors gave {} constraints", done);
                }
            } else {
                ctx.note("motor controller", "none: the driver has no powered controller now");
            }

            // the actor's ragdoll penetration util
            const auto* middleHigh = a_actor.currentProcess ? a_actor.currentProcess->middleHigh : nullptr;
            const auto* util = middleHigh ? middleHigh->penetrationDetectUtil.get() : nullptr;
            if (util && ragRtti(util) != "bhkRagdollPenetrationUtil") {
                return "penetrationDetectUtil is a " + ragRtti(util);
            }
            ctx.note("penetration util", util ? "bhkRagdollPenetrationUtil" : "none");
            return "ok";
        }
    }

    REBENCH_PROBE("S26", "ragdoll-driver", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1300,
            .description = "a settler killed into its ragdoll: hkbRagdollDriver, hkbnpRagdollInterface (GetSkeleton, SetRigidBodyDisabled), hkbnpPhysicsInterface "
                           "against bhkWorld, hknpRagdoll and hknpRagdollData against the skeleton and the world's bodies, the motor controller's UpdateMotors",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<RagState>();
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(RAG_SETTLER);
                if (!base) {
                    return Step::fail("there is no settler");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                state.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the settler wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return ragFinish(ctx, state, Step::fail("the settler is gone"));
            }
            if (!state.killed) {
                if (!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                    return ctx.frame() < RAG_PLACING_FRAMES ? Step::next() : ragFinish(ctx, state, Step::fail("the settler's 3D never loaded"));
                }
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0f, true, true);
                state.killed = true;
                state.killedAt = ctx.frame();
                return Step::next();
            }
            bool done = false;
            const auto answer = ragCheckDriver(ctx, *actor, done);
            if (!done) {
                return ctx.frame() - state.killedAt < RAG_RAGDOLL_FRAMES ? Step::next()
                                                                         : ragFinish(ctx, state, Step::fail("the killed settler's ragdoll never came into the world"));
            }
            return ragFinish(ctx, state, answer == "ok" ? Step::pass("driver, interfaces, ragdoll, world and controller agree") : Step::fail(answer));
        });

    REBENCH_PROBE("S26", "ragdoll-constraint-data", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 1,
            .description = "hkpRagdollConstraintData::Create (RTTI, the constructor's limits), SetInBodySpace's frames, SetMotor's reference; both made here are released",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::hkpRagdollConstraintData::Create();
            auto* other = RE::hkpRagdollConstraintData::Create();
            if (!data || !other) {
                return Step::fail("Create gave null");
            }
            const auto release = [&](std::string a_failure) {
                data->SetMotor(RE::hkpRagdollConstraintData::MotorIndex::kCone, nullptr);
                reinterpret_cast<RE::hkReferencedObject*>(data)->RemoveReference();
                reinterpret_cast<RE::hkReferencedObject*>(other)->RemoveReference();
                return a_failure.empty() ? Step::pass("constructor, frames and motor reference as Havok's reflection places them") : Step::fail(a_failure);
            };
            const auto* raw = reinterpret_cast<const std::byte*>(data);
            const auto at = [&](std::size_t a_offset) {
                return *reinterpret_cast<const float*>(raw + a_offset);
            };
            const auto vector = [&](std::size_t a_offset) -> const RE::hkVector4f& {
                return *reinterpret_cast<const RE::hkVector4f*>(raw + a_offset);
            };
            if (ragRtti(data) != "hkpRagdollConstraintData" || ragRefCount(reinterpret_cast<RE::hkReferencedObject*>(data)) != 1) {
                return release("Create made a " + ragRtti(data));
            }
            // the constructor's twist limit (0x138, 0x13C) and cone limit (0x158, 0x15C)
            if (!ragNear(at(0x138), -0.5236f) || !ragNear(at(0x13C), 0.5236f) || !ragNear(at(0x158), -100.0f) || !ragNear(at(0x15C), 1.0f)) {
                return release(std::format("limits after the constructor: twist {} {}, cone {} {}", at(0x138), at(0x13C), at(0x158), at(0x15C)));
            }
            const RE::hkVector4f pivotA{ 1.0f, 2.0f, 3.0f, 0.0f };
            const RE::hkVector4f pivotB{ 4.0f, 5.0f, 6.0f, 0.0f };
            const RE::hkVector4f planeA{ 0.0f, 2.0f, 0.0f, 0.0f };
            const RE::hkVector4f planeB{ 0.0f, 0.0f, 3.0f, 0.0f };
            const RE::hkVector4f twistA{ 2.0f, 0.0f, 0.0f, 0.0f };
            const RE::hkVector4f twistB{ 0.0f, 4.0f, 0.0f, 0.0f };
            data->SetInBodySpace(pivotA, pivotB, planeA, planeB, twistA, twistB);
            // transformA at 0x30: twist, plane, cross, pivot; transformB at 0x70
            if (!ragVectorIs(vector(0x30), 1, 0, 0) || !ragVectorIs(vector(0x40), 0, 1, 0) || !ragVectorIs(vector(0x50), 0, 0, 1) || !ragVectorIs(vector(0x60), 1, 2, 3) ||
                !ragVectorIs(vector(0x70), 0, 1, 0) || !ragVectorIs(vector(0x80), 0, 0, 1) || !ragVectorIs(vector(0x90), 1, 0, 0) || !ragVectorIs(vector(0xA0), 4, 5, 6)) {
                return release("SetInBodySpace's frames aren't at 0x30..0xAF as normalized axes and pivots");
            }
            // any hkReferencedObject shows SetMotor's reference: the other constraint data stands in for a motor
            auto* motor = reinterpret_cast<RE::hkpConstraintMotor*>(other);
            data->SetMotor(RE::hkpRagdollConstraintData::MotorIndex::kCone, motor);
            const auto held = ragRefCount(reinterpret_cast<RE::hkReferencedObject*>(other));
            const auto stored = *reinterpret_cast<RE::hkpConstraintMotor* const*>(raw + 0x110);
            data->SetMotor(RE::hkpRagdollConstraintData::MotorIndex::kCone, nullptr);
            const auto released = ragRefCount(reinterpret_cast<RE::hkReferencedObject*>(other));
            if (held != 2 || stored != motor || released != 1) {
                return release(std::format("SetMotor: count {} then {}, stored at 0x110: {}", held, released, stored == motor));
            }
            ctx.note("constraint data", "Create, SetInBodySpace and SetMotor as expected");
            return release({});
        });
}
