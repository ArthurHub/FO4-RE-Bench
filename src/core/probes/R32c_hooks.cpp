// Round 32 (R32), third batch, objects that live only while the engine works with them: a hook on a function of the class reads the
// object right after the call, on the thread that made it, and the probes judge what the hooks saw.

#include <atomic>
#include <deque>
#include <mutex>

#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSScript/CompiledScriptLoader.h"
#include "RE/Bethesda/BSThread.h"
#include "RE/Bethesda/BShkbAnimationGraph.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Bethesda/VATSMenuPrivate.h"
#include "RE/Bethesda/bhkPickData.h"
#include "RE/Havok/hkThreadPool.h"
#include "RE/NetImmerse/NiAllocator.h"

#include "core/probes/R32_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r32c_hooks
{
    namespace
    {
        using namespace r32_common;

        /**
         * Reads the object a hooked function was called on (the call's first argument) and tells the tally.
         */
        using Reader = void (*)(const re::WatchCall&, Tally&);

        /**
         * One hooked function, with what its hook saw. The hook runs on the engine's threads, so the tally has a lock.
         */
        struct Site
        {
            re::WatchSpec spec;
            Reader read = nullptr;
            // the calls that are read: a function called many times a frame isn't slowed down for good
            std::uint32_t most = 0;
            std::atomic<std::uint32_t> seen = 0;
            std::mutex lock;
            Tally tally;

            Site(re::WatchSpec a_spec, const Reader a_read, const std::uint32_t a_most = 5000)
                : spec(std::move(a_spec)),
                  read(a_read),
                  most(a_most)
            {}

            void install(const bool a_atLoad)
            {
                re::installWatch(spec, a_atLoad).setAfter([this](const re::WatchCall& a_call) {
                    if (a_call.args[0] && seen.fetch_add(1) < most) {
                        const std::scoped_lock guard(lock);
                        read(a_call, tally);
                    }
                });
            }
        };

        using Sites = std::deque<Site>;

        template <class T>
        const T& self(const re::WatchCall& a_call)
        {
            return *reinterpret_cast<const T*>(a_call.args[0]);
        }

        std::uintptr_t addressOf(const REL::VariantID& a_id)
        {
            return a_id.address();
        }

        bool isAmount(const float a_value, const float a_most = 1.0e7F)
        {
            return std::isfinite(a_value) && a_value >= 0.0F && a_value <= a_most;
        }

        bool isCode(const void* a_function)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            const auto address = reinterpret_cast<std::uintptr_t>(a_function);
            return address >= text.address() && address < text.address() + text.size();
        }

        void jobList(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& list = self<RE::BSJobs::JobListLocal>(a_call);
            a_tally.that(list.jobs.size() < 100000 && list.signalJobCounts.size() < 10000, "BSJobs::JobListLocal::jobs", [&] {
                return std::format("{} jobs, {} waiting places", list.jobs.size(), list.signalJobCounts.size());
            });
            for (std::uint32_t i = 0; i < list.jobs.size() && i < 64; ++i) {
                a_tally.that(!list.jobs[i].function || isCode(list.jobs[i].function), "BSJobs::JobListLocal::JobInstance::function", [&] {
                    return std::format("{:p} is no function of the game's", list.jobs[i].function);
                });
            }
            a_tally.that(list.currentDoneGuard < std::size(list.doneGuards), "BSJobs::JobListLocal::currentDoneGuard", [&] {
                return std::to_string(list.currentDoneGuard);
            });
            a_tally.that(list.usedThreads <= 64 && list.syncCount < 10000, "BSJobs::JobListLocal::usedThreads", [&] {
                return std::format("{} threads, {} waits", list.usedThreads, list.syncCount);
            });
        }

        void cullingGroup(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& group = self<RE::BSCullingGroup>(a_call);
            a_tally.isA(group.camera, { "NiCamera" }, "BSCullingGroup::camera");
            a_tally.isFlag(group.useExistingVisibility, "BSCullingGroup::useExistingVisibility");
            a_tally.isFlag(group.callFadeNodeOnVisible, "BSCullingGroup::callFadeNodeOnVisible");
            a_tally.isFlag(group.ignorePreCull, "BSCullingGroup::ignorePreCull");
        }

        /**
         * A culler's entries are drawn objects, and for some of them at least the bound has the object's own radius: others are culled by
         * the bound of what holds them.
         */
        void culler(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& entries = self<RE::BSCuller>(a_call);
            const auto count = (std::min)(entries.size, static_cast<std::uint32_t>(std::size(entries.objects)));
            a_tally.that(entries.size == count, "BSCuller::size", [&] {
                return std::to_string(entries.size);
            });
            std::uint32_t own = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                const float radius = entries.sphereBounds[i / 4][3][i % 4];
                a_tally.that(entries.objects[i] != nullptr, "BSCuller::objects");
                own += entries.objects[i] && common::fEqual(radius, entries.objects[i]->worldBound.fRadius) ? 1 : 0;
            }
            if (count > 32) {
                a_tally.that(own > 0, "BSCuller::sphereBounds", [&] {
                    return std::format("none of {} has its object's radius", count);
                });
            }
        }

        void pathTask(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& task = self<RE::PathingTaskData>(a_call);
            a_tally.that(task.refCount > 0 && task.refCount < 1000, "PathingTaskData::refCount", [&] {
                return std::to_string(task.refCount);
            });
            a_tally.isA(task.request.get(), { "PathingRequest" }, "PathingTaskData::request", false);
            // a solution has no vtable: it starts with its reference count
            if (const auto* solution = task.solution.get()) {
                const auto references = *reinterpret_cast<const std::uint32_t*>(solution);
                a_tally.that(references > 0 && references < 1000, "PathingTaskData::solution", [&] {
                    return std::format("{} references", references);
                });
            }
            a_tally.isA(task.pathBuilder, { "PathBuilder" }, "PathingTaskData::pathBuilder");
            a_tally.isFlag(task.waitingForRayCasts, "PathingTaskData::waitingForRayCasts");
            a_tally.isFlag(task.waitingForHavokPath, "PathingTaskData::waitingForHavokPath");
            a_tally.isFlag(task.running, "PathingTaskData::running");
        }

        /**
         * The chunk the allocator finds for a block it is to take back holds that block.
         */
        void blocks(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& allocator = self<RE::NiFixedAllocator>(a_call);
            const auto* block = reinterpret_cast<const std::uint8_t*>(a_call.args[1]);
            const auto* chunk = reinterpret_cast<const RE::NiFixedAllocator::Chunk*>(a_call.result);
            a_tally.that(allocator.numChunks <= allocator.maxNumChunks && allocator.numChunks > 0, "NiFixedAllocator::numChunks", [&] {
                return std::format("{} of {}", allocator.numChunks, allocator.maxNumChunks);
            });
            if (chunk) {
                const bool listed = chunk >= allocator.chunks && chunk < allocator.chunks + allocator.numChunks;
                a_tally.that(listed, "NiFixedAllocator::chunks");
                a_tally.that(listed && block >= chunk->data && block < chunk->data + allocator.blockSize * allocator.numBlocks, "NiFixedAllocator::blockSize", [&] {
                    return std::format("a block of {}, {} to a chunk, isn't in its own", allocator.blockSize, allocator.numBlocks);
                });
            }
        }

        void localMap(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& map = self<RE::LocalMapRenderer>(a_call);
            a_tally.isA(map.accumulator.get(), { "BSShaderAccumulator" }, "LocalMapRenderer::accumulator", false);
            a_tally.isA(map.fogOfWarOverlay.get(), { "Node" }, "LocalMapRenderer::fogOfWarOverlay");
            a_tally.that(map.renderTarget >= -1 && map.renderTarget < 200 && map.renderMode >= 0 && map.renderMode < 64, "LocalMapRenderer::renderTarget", [&] {
                return std::format("target {}, mode {}", map.renderTarget, map.renderMode);
            });
        }

        void gunContext(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& context = self<RE::CombatBehaviorContextGun>(a_call);
            a_tally.isA(context.weapon.object, { "TESObjectWEAP" }, "CombatBehaviorContextGun::weapon", false);
            a_tally.isA(context.aimController.get(), { "AimController" }, "CombatBehaviorContextGun::aimController");
            a_tally.isA(context.suppressionAimController.get(), { "AimController" }, "CombatBehaviorContextGun::suppressionAimController");
            const auto* current = context.currentAimController;
            a_tally.that(!current || current == context.aimController.get() || current == context.suppressionAimController.get(), "CombatBehaviorContextGun::currentAimController");
            a_tally.that(context.equipIndex.index < 8, "CombatBehaviorContextGun::equipIndex", [&] {
                return std::to_string(context.equipIndex.index);
            });
        }

        void gunFire(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& timer = self<RE::CombatBehaviorGunFire>(a_call).waitTimer;
            static_assert(sizeof(timer) == 2 * sizeof(float));
            const auto* parts = reinterpret_cast<const float*>(&timer);
            // the lowest number is a timer that waits for nothing
            const bool isUnset = parts[1] <= std::numeric_limits<float>::lowest();
            a_tally.that(std::isfinite(parts[0]) && std::isfinite(parts[1]) && (isUnset || std::abs(parts[1]) < 1000.0F), "CombatBehaviorGunFire::waitTimer", [&] {
                return std::format("{} and {}", parts[0], parts[1]);
            });
        }

        void meleeContext(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& context = self<RE::CombatBehaviorContextMelee>(a_call);
            a_tally.that(isAmount(context.reach, 1.0e4F) && context.reach > 0.0F, "CombatBehaviorContextMelee::reach", [&] {
                return std::to_string(context.reach);
            });
            a_tally.that(context.minAttackDistance <= context.maxAttackDistance, "CombatBehaviorContextMelee::minAttackDistance", [&] {
                return std::format("{} to {}", context.minAttackDistance, context.maxAttackDistance);
            });
            a_tally.that(isAmount(context.speedMult, 100.0F), "CombatBehaviorContextMelee::speedMult");
            a_tally.isA(context.item.object, { "TESObjectWEAP" }, "CombatBehaviorContextMelee::item");
            for (const auto* attacks : { &context.attacks, &context.chargeAttacks }) {
                for (const auto& attack : *attacks) {
                    a_tally.isA(attack.attackData.get(), { "BGSAttackData" }, "CombatAttackData::attackData", false);
                    a_tally.that(isAmount(attack.attackDistance, 1.0e5F) && isAmount(attack.attackTime, 60.0F), "CombatAttackData::attackDistance", [&] {
                        return std::format("{} units in {} s", attack.attackDistance, attack.attackTime);
                    });
                    a_tally.that(std::isfinite(attack.attackVector.Length()) && std::isfinite(attack.attackTranslation.Length()), "CombatAttackData::attackVector");
                }
            }
        }

        void findObject(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& search = self<RE::CombatBehaviorFindObject>(a_call);
            a_tally.that(search.objects.size() < 1000, "CombatBehaviorFindObject::objects", [&] {
                return std::to_string(search.objects.size());
            });
            a_tally.isA(search.path.get(), { "CombatPath" }, "CombatBehaviorFindObject::path");
        }

        void physicsThreads(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& system = self<RE::bhkMultithreadedSystem>(a_call);
            a_tally.isA(system.jobThreadPool, { "ThreadPool" }, "bhkMultithreadedSystem::jobThreadPool", false);
            a_tally.that(system.jobQueue != nullptr, "bhkMultithreadedSystem::jobQueue");
        }

        void instructions(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& stream = self<RE::BSScript::UnlinkedTypes::InstructionStream>(a_call);
            a_tally.that(stream.numInstructions < 100000 && stream.numArguments < 1000000, "BSScript::UnlinkedTypes::InstructionStream::numInstructions", [&] {
                return std::format("{}, with {} arguments", stream.numInstructions, stream.numArguments);
            });
            a_tally.that(stream.numInstructions == 0 || stream.baseInstruction, "BSScript::UnlinkedTypes::InstructionStream::baseInstruction");
            a_tally.that(stream.numArguments == 0 || stream.headArguments, "BSScript::UnlinkedTypes::InstructionStream::headArguments");
            a_tally.that(stream.localVarBitCount <= 32 && stream.memberVarBitCount <= 32, "BSScript::UnlinkedTypes::InstructionStream::localVarBitCount", [&] {
                return std::format("{} and {} bits", stream.localVarBitCount, stream.memberVarBitCount);
            });
        }

        void combiner(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& meshes = self<RE::BSMeshCombiner>(a_call);
            a_tally.that(meshes.entries.size() < 100000, "BSMeshCombiner::entries");
            for (const auto& node : meshes.leafAnimNodes) {
                a_tally.isA(node.get(), { "BSLeafAnimNode" }, "BSMeshCombiner::leafAnimNodes");
            }
            a_tally.isFlag(meshes.generateExtra, "BSMeshCombiner::generateExtra");
        }

        void heightField(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& caster = self<RE::HeightFieldCaster>(a_call);
            a_tally.isA(caster.cell, { "TESObjectCELL" }, "HeightFieldCaster::cell", false);
            a_tally.isA(caster.skyCell, { "TESObjectCELL" }, "HeightFieldCaster::skyCell");
            a_tally.isA(caster.shape.get(), { "hknpSphereShape" }, "HeightFieldCaster::shape", false);
            const bool casts = isAmount(caster.radius) && caster.radius > 0.0F && isAmount(caster.castLength) && caster.castLength > 0.0F;
            a_tally.that(casts && std::isfinite(caster.maxHeight), "HeightFieldCaster::castLength", [&] {
                return std::format("radius {}, length {}, height {}", caster.radius, caster.castLength, caster.maxHeight);
            });
        }

        void graphNodes(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto flags = self<RE::BShkbUtils::GraphTraverser>(a_call).flags;
            a_tally.that(flags < 0x100, "BShkbUtils::GraphTraverser::flags", [&] {
                return std::format("{:#x}", flags);
            });
        }

        /**
         * What is left of the map once it is cleared: nothing.
         */
        void clearedForms(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& map = self<RE::BGSConstructFormsInAllFilesMap>(a_call);
            a_tally.that(map.count == 0, "BGSConstructFormsInAllFilesMap::count", [&] {
                return std::format("{} after the map was cleared", map.count);
            });
            for (const auto& forms : map.constructedForms) {
                a_tally.that(forms.empty(), "BGSConstructFormsInAllFilesMap::constructedForms", [&] {
                    return std::format("{} after the map was cleared", forms.size());
                });
            }
        }

        void formStream(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& stream = self<RE::BSStreamer::BGSFormStreamer>(a_call);
            a_tally.that(!stream.files.empty() && stream.files.size() < 256, "BSStreamer::BGSFormStreamer::files", [&] {
                return std::to_string(stream.files.size());
            });
            for (const auto* file : stream.files) {
                a_tally.that(!file || std::string_view(file->filename).contains(".es"), "BSStreamer::BGSFormStreamer::files", [] {
                    return std::string("one that is no plugin");
                });
            }
            a_tally.isFlag(stream.missingFiles, "BSStreamer::BGSFormStreamer::missingFiles");
        }

        void faceTextures(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& functor = self<RE::BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor>(a_call);
            a_tally.isA(functor.npc, { "TESNPC" }, "BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor::npc", false);
            a_tally.isFlag(functor.forceNewTextures, "BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor::forceNewTextures");
            a_tally.isFlag(functor.updateTextureFilenamesOnly, "BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor::updateTextureFilenamesOnly");
        }

        void vatsState(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& state = self<RE::VATSMenuPrivate::GameState>(a_call);
            a_tally.isFlag(state.cullBloodSplatter, "VATSMenuPrivate::GameState::cullBloodSplatter");
            a_tally.that(std::isfinite(state.actionPointRestoreMult), "VATSMenuPrivate::GameState::actionPointRestoreMult");
#ifndef ENABLE_FALLOUT_VR
            a_tally.isFlag(state.cullFirstPerson, "VATSMenuPrivate::GameState::cullFirstPerson");
            a_tally.that(isAmount(state.worldFOV, 180.0F), "VATSMenuPrivate::GameState::worldFOV", [&] {
                return std::to_string(state.worldFOV);
            });
#endif
        }

#ifndef ENABLE_FALLOUT_VR
        void vatsCamera(const re::WatchCall& a_call, Tally& a_tally)
        {
            const auto& context = self<RE::VATSCameraContext>(a_call);
            a_tally.isA(context.forceCameraPath, { "BGSCameraPath" }, "VATSCameraContext::forceCameraPath");
            a_tally.isA(context.cameraPath, { "BGSCameraPath" }, "VATSCameraContext::cameraPath");
            a_tally.isA(context.camera, { "BGSCameraShot" }, "VATSCameraContext::camera");
            a_tally.isFlag(context.cameraPathFinished, "VATSCameraContext::cameraPathFinished");
            a_tally.isFlag(context.dollyToNewPos, "VATSCameraContext::dollyToNewPos");
            a_tally.isFlag(context.playCameraZoomSounds, "VATSCameraContext::playCameraZoomSounds");
            a_tally.that(std::isfinite(context.cameraTimer) && std::isfinite(context.dollyPercentage), "VATSCameraContext::cameraTimer");
        }
#endif

        // hooked when a probe first runs: what every session does each frame
        Sites& eachFrame()
        {
            static Sites sites;
            if (sites.empty()) {
                sites.emplace_back(re::WatchSpec{ .binding = "BSJobs::JobListLocal::Wait",
                                       .function = addressOf(REL::VariantID(688563, 2268896, 0x1BD0720)),
                                       .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    &jobList);
                sites.emplace_back(re::WatchSpec{ .binding = "BSCullingGroup::Process",
                                       .function = addressOf(REL::VariantID(1147875, 2275918, 0x1D4C860)),
                                       .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    &cullingGroup);
                sites.emplace_back(re::WatchSpec{ .binding = "BSCuller::ProcessVectorFrustum",
                                       .function = addressOf(REL::VariantID(1527196, 2275911, 0x1D4B9D0)),
                                       .prologues = { "488BC44881EC88020000", "4C8BDC55498DABC8FEFFFF", "4C8BDC55498DABC8FEFFFF", "488BC44881EC88020000" } },
                    &culler,
                    500);
                sites.emplace_back(re::WatchSpec{ .binding = "PathingTaskData::GetRayCastPath",
                                       .function = addressOf(REL::VariantID(1258656, 2300917, 0x2530380)),
                                       .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    &pathTask);
                sites.emplace_back(re::WatchSpec{ .binding = "PathingTaskData::GetRayCastPathToNavmesh",
                                       .function = addressOf(REL::VariantID(778745, 2300918, 0x25306D0)),
                                       .prologues = { "48895C2408", "48895C2418", "48895C2418", "48895C2408" } },
                    &pathTask);
                sites.emplace_back(re::WatchSpec{ .binding = "NiFixedAllocator::VicinityFind",
                                       .function = addressOf(REL::VariantID(390728, 2268654, 0x1BA6950)),
                                       .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    &blocks);
                sites.emplace_back(re::WatchSpec{ .binding = "LocalMapRenderer::Render",
                                       .function = addressOf(REL::VariantID(213532, 2194685, 0x1E8980)),
                                       .prologues = { "488BC4885010", "488BC4885010", "488BC4885010", "488BC4885010" } },
                    &localMap);
            }
            return sites;
        }

        // hooked when a probe first runs: what fighting actors do
        Sites& inFight()
        {
            static Sites sites;
            if (sites.empty()) {
                sites.emplace_back(re::WatchSpec{ .binding = "CombatBehaviorContextGun::Update",
                                       .function = addressOf(REL::VariantID(5931, 2216138, 0x881690)),
                                       .prologues = { "4055535657", "4053555657", "4053555657", "4055535657" } },
                    &gunContext);
                sites.emplace_back(re::WatchSpec{ .binding = "CombatBehaviorGunFire::Update",
                                       .function = addressOf(REL::VariantID(4531, 2216167, 0x883AA0)),
                                       .prologues = { "4053574154", "405356574883EC60", "405356574883EC60", "4053574154" } },
                    &gunFire);
                sites.emplace_back(re::WatchSpec{ .binding = "CombatBehaviorContextMelee::StartAttack",
                                       .function = addressOf(REL::VariantID(1179803, 2243562, 0x11E6C00)),
                                       .prologues = { "4C89442418", "488BC44C894018", "488BC44C894018", "4C89442418" } },
                    &meleeContext);
                sites.emplace_back(re::WatchSpec{ .binding = "CombatBehaviorFindObject::Update",
                                       .function = addressOf(REL::VariantID(651895, 2240997, 0x114F500)),
                                       .prologues = { "40564883EC60", "40574883EC40", "40574883EC40", "40564883EC60" } },
                    &findObject);
            }
            return sites;
        }

        // hooked at plugin load: what start-up, loading, the face editor and VATS do
        Sites& whileLoading()
        {
            static Sites sites;
            if (sites.empty()) {
                sites.emplace_back(re::WatchSpec{ .binding = "bhkMultithreadedSystem::InitMTSystem",
                                       .function = addressOf(REL::VariantID(1189995, 2278447, 0x1E419B0)),
                                       .prologues = { "488BC45355", "48895C2410", "48895C2410", "488BC45355" } },
                    &physicsThreads);
                sites.emplace_back(re::WatchSpec{ .binding = "BSScript::UnlinkedTypes::InstructionStream::LookupVariables",
                                       .function = addressOf(REL::VariantID(443009, 2315953, 0x2759560)),
                                       .prologues = { "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318", "4C8BDC4D894318" } },
                    &instructions);
                sites.emplace_back(re::WatchSpec{ .binding = "BSMeshCombiner::DoCombine",
                                       .function = addressOf(REL::VariantID(635091, 2318105, 0x282EBE0)),
                                       .prologues = { "4889742418", "4056574154", "4056574154", "4889742418" } },
                    &combiner);
                sites.emplace_back(re::WatchSpec{ .binding = "HeightFieldCaster::operator()",
                                       .function = addressOf(REL::VariantID(1132802, 2189438, 0x665E0)),
                                       .prologues = { "4C894C2420", "4C894C2420", "4C894C2420", "4C894C2420" } },
                    &heightField);
                sites.emplace_back(re::WatchSpec{ .binding = "BShkbUtils::GraphTraverser::Next",
                                       .function = addressOf(REL::VariantID(849404, 2258082, 0x1786760)),
                                       .prologues = { "4055534154", "4055534154", "4055534154", "4055534154" } },
                    &graphNodes);
                sites.emplace_back(re::WatchSpec{ .binding = "BSFaceGenUtils::UpdateFaceCustomizationTexturesFunctor::operator()",
                                       .function = addressOf(REL::VariantID(308794, 2209592, 0x681A80)),
                                       .prologues = { "48895C2418", "48895C2420", "48895C2420", "48895C2418" } },
                    &faceTextures);
                sites.emplace_back(re::WatchSpec{ .binding = "BGSConstructFormsInAllFilesMap::Clear",
                                       .function = addressOf(REL::VariantID(215647, 2193593, 0x17F1D0)),
                                       .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    &clearedForms);
                sites.emplace_back(re::WatchSpec{ .binding = "BSStreamer::BGSFormStreamer::ReadForm",
                                       .function = addressOf(REL::VariantID(112295, 2197846, 0x2F2060)),
                                       .prologues = { "48895C2418", "48895C2418", "48895C2418", "40534883EC20" } },
                    &formStream);
                sites.emplace_back(re::WatchSpec{ .binding = "VATSMenuPrivate::GameState::ChangeState",
                                       .function = addressOf(REL::VariantID(358301, 2224736, 0xBEC9E0)),
                                       .prologues = { "48895C2420", "48895C2410", "48895C2410", "48895C2420" } },
                    &vatsState);
#ifndef ENABLE_FALLOUT_VR
                sites.emplace_back(re::WatchSpec{ .binding = "VATSCameraContext::UpdateCamera",
                                       .function = REL::RelocationID(1311933, 2237308).address(),
                                       .prologues = { "488BC4554156", "488BC44C894820", "488BC44C894820", "" } },
                    &vatsCamera);
#endif
            }
            return sites;
        }

        /**
         * What the hooks saw: a member that is wrong fails, a function the engine didn't call is noted, and nothing seen at all is a skip.
         */
        Step judge(Context& ctx, Sites& a_sites)
        {
            std::string wrong;
            std::string seen;
            for (auto& site : a_sites) {
                const std::string name(site.spec.binding);
                const auto& watch = re::installWatch(site.spec);
                if (!watch.written()) {
                    wrong += name + ": no hook, " + watch.failure() + "; ";
                    continue;
                }
                ctx.note(name, std::format("{} calls, {} read", watch.calls(), (std::min)(site.seen.load(), site.most)));
                if (site.seen == 0) {
                    continue;
                }
                const std::scoped_lock guard(site.lock);
                const auto step = site.tally.result(ctx);
                (step.outcome == Step::Outcome::Fail ? wrong : seen) += name + ": " + step.message + "; ";
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen.empty() ? Step::skip("the engine called none of them in this session") : Step::pass(seen);
        }

        Step frames(Context& ctx)
        {
            constexpr std::uint32_t WATCHED = 240;
            auto& sites = eachFrame();
            if (ctx.step() == 0) {
                for (auto& site : sites) {
                    site.install(false);
                }
            }
            return ctx.step() < WATCHED ? Step::next() : judge(ctx, sites);
        }

        struct Fight
        {
            RE::ObjectRefHandle shooter;
            RE::ObjectRefHandle settler;
            bool armed = false;
            std::uint32_t started = 0;
            float health = 0.0F;
        };

        /**
         * A raider with a pistol against a settler with bare hands, both the probe's own: the first works with the gun's context, the second
         * with the fists' and looks for a weapon.
         */
        Step fight(Context& ctx)
        {
            constexpr std::uint32_t PISTOL = 0x4822;
            constexpr std::uint32_t GIVEN_UP = 900;
            constexpr std::uint32_t AGAIN = 90;
            constexpr std::uint32_t FIGHTING = 600;
            auto& sites = inFight();
            auto& run = ctx.state<Fight>();
            const auto end = [&](Step a_step) {
                RE::PlayerCharacter::GetSingleton()->SetBaseActorValue(*RE::ActorValue::GetSingleton()->health, run.health);
                for (auto* handle : { &run.shooter, &run.settler }) {
                    if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        if (auto* actor = reference->As<RE::Actor>()) {
                            actor->StopCombat();
                        }
                    }
                    d_common::removeSettler(ctx, *handle);
                }
                return a_step;
            };
            if (ctx.step() == 0) {
                for (auto& site : sites) {
                    site.install(false);
                }
                // the raider may turn on him
                run.health = d_common::toughen(*RE::PlayerCharacter::GetSingleton());
                run.shooter = d_common::placeSettler(ctx, d_common::RAIDER);
                run.settler = d_common::placeSettler(ctx);
                return run.shooter && run.settler ? Step::next() : end(Step::fail("the raider and the settler weren't placed"));
            }
            const auto first = run.shooter.get();
            const auto second = run.settler.get();
            auto* shooter = first ? first->As<RE::Actor>() : nullptr;
            auto* target = second ? second->As<RE::Actor>() : nullptr;
            if (!shooter || !target || shooter->IsDead(true) || target->IsDead(true) || (run.started && ctx.step() - run.started > FIGHTING)) {
                return run.started ? end(judge(ctx, sites)) : end(Step::fail("the raider or the settler is gone before the fight"));
            }
            if (!shooter->Get3D() || !target->Get3D() || !shooter->currentProcess || !shooter->currentProcess->middleHigh) {
                return ctx.step() < GIVEN_UP ? Step::next() : end(Step::fail("the two never loaded"));
            }
            if (!run.armed) {
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                shooter->AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                shooter->AddObjectToContainer(gun->weaponData.ammo, nullptr, 100, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                d_common::toughen(*shooter);
                d_common::toughen(*target);
                run.armed = true;
                return Step::next();
            }
            const auto fights = [](const RE::Actor& a_actor) {
                return a_actor.combatController && a_actor.combatController->startedCombat;
            };
            if (!fights(*shooter) || !fights(*target)) {
                if (ctx.step() % AGAIN == 0) {
                    for (const auto& [one, other] : { std::pair(shooter, target), std::pair(target, shooter) }) {
                        one->ForceDetect(other, true, 30.0F);
                        one->StartCombat(other);
                    }
                }
                return ctx.step() < GIVEN_UP || run.started ? Step::next() : end(Step::fail("the two never fought"));
            }
            if (run.started == 0) {
                run.started = ctx.step();
            }
            return Step::next();
        }

        void installLoading()
        {
            for (auto& site : whileLoading()) {
                site.install(true);
            }
        }

        Step loading(Context& ctx)
        {
            return judge(ctx, whileLoading());
        }
    }

    REBENCH_PROBE("R32", "hooks-frame", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .description = "job lists, culling groups, cullers, path tasks, the small-block allocator and the local map (open the Pip-Boy's map for it), read by hooks as "
                           "the engine works with them",
        },
        frames);

    REBENCH_PROBE("R32", "hooks-fight", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1700,
            .description =
                "a raider with a pistol against a settler with bare hands, both the probe's own: the contexts of gun and fists and the search for a weapon, read by hooks",
        },
        fight);

    REBENCH_PROBE("R32", "hooks-loading", Safety::Safe,
        {
            .kind = Kind::Load,
            .description =
                "hooks from plugin load: the physics threads, script code, combined meshes, height fields, behavior graphs, a load's forms, the face editor and VATS, each judged "
                "when the session has done it",
            .atLoad = installLoading,
        },
        loading);
}
