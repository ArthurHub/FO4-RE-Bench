// Round 24 (R24), part engine: movement bits, the clock, the plugin list, the archives' directory, a script stack's dump,
// what counts as an obstacle, a cube map camera, a plant, a hair mesh, spare components and the first person offset.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "RE/Bethesda/BGSHeadPart.h"
#include "RE/Bethesda/BSCubeMapCamera.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/NavMeshObstacleCoverManager.h"
#include "RE/Bethesda/SDirectory2.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r24_engine
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        RE::NiPoint3 ahead(const float a_forward)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * a_forward;
            position.y += std::cos(heading) * a_forward;
            return position;
        }

        /**
         * Places a reference the probe owns; null when the game places none.
         */
        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject& a_object)
        {
            const auto handle = game::placeInWorld(a_object, ahead(150.0F), RE::PlayerCharacter::GetSingleton()->data.angle.z);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void destroy(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference && !a_reference->IsDeleted()) {
                ctx.destroyRef(a_reference->GetFormID(), [&] {
                    game::deleteReference(*a_reference);
                });
            }
        }

        // --------------------------------------------------------------------------------- movement bits and the clock

        /**
         * The player's movement bits set, added to and cleared, then the whole word put back within the same call.
         */
        Step stateBits(Context& ctx)
        {
            RE::ActorState* state = RE::PlayerCharacter::GetSingleton();
            auto* word = reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(state) + 0x08);
            const auto saved = *word;
            constexpr std::uint32_t MASK = 0x3FFF;
            state->DoSetMoveMode(0x0141);
            const auto set = *word;
            state->DoSetMoveModeBits(0x0002);
            const auto added = *word;
            state->DoClearMoveModeBits(0x0040);
            const auto cleared = *word;
            *word = saved;
            const bool isCovered = state->IsHidingBehindCover();
            const auto stance = static_cast<std::uint32_t>(state->stance);
            ctx.note("bits", std::format("{:X}: set {:X}, added {:X}, cleared {:X}; stance {}, behind cover {}", saved, set, added, cleared, stance, isCovered));
            if ((set & MASK) != 0x0141 || (added & MASK) != 0x0143 || (cleared & MASK) != 0x0103) {
                return Step::fail("the movement bits aren't what was set, added and cleared");
            }
            if (((saved ^ set) & 0xFFFF8000) != 0 || ((saved ^ cleared) & 0xFFFF8000) != 0) {
                return Step::fail("a bit past the movement bits changed");
            }
            if (isCovered && stance < 2) {
                return Step::fail("the player is behind cover with no cover stance");
            }

            auto* timer = RE::BSTimer::GetSingleton();
            const auto counter = timer->GetMember(&RE::BSTimer::disableCounter);
            timer->Disable();
            const auto disabled = timer->GetMember(&RE::BSTimer::disableCounter);
            timer->Enable();
            const auto enabled = timer->GetMember(&RE::BSTimer::disableCounter);
            ctx.note("clock", std::format("{} -> {} -> {}", counter, disabled, enabled));
            return disabled == counter + 1 && enabled == counter ? Step::pass() : Step::fail("the clock's stop count isn't one more, then as it was");
        }

        REBENCH_PROBE("R24", "engine-state-bits", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the player's movement bits and the game clock's stop count changed and put back in one frame",
            },
            [](Context& ctx) -> Step {
                return stateBits(ctx);
            });

        // ---------------------------------------------------------------------------- the plugin list and the archives

        Step files(Context& ctx)
        {
            RE::BSTArray<RE::BSFixedString> all;
            RE::BSTArray<RE::BSFixedString> active;
            RE::PluginsFile::CollectFiles(all, false);
            RE::PluginsFile::CollectFiles(active, true);
            std::uint32_t loaded = 0;
            for (const auto& name : active) {
                if (std::string_view(name.c_str()).starts_with('*') || std::ranges::find(all, name) == all.end()) {
                    return Step::fail(std::format("the active plugin '{}' isn't in the whole list, or keeps its asterisk", name.c_str()));
                }
                loaded += RE::TESDataHandler::GetSingleton()->LookupModByName(name.c_str()) ? 1 : 0;
            }
            ctx.note("plugins", std::format("{} listed, {} active, {} of them loaded", all.size(), active.size(), loaded));
            if (active.size() > 0 && loaded == 0) {
                return Step::fail("the game loaded none of the plugins called active");
            }

            namespace Directory = RE::BSResource::SDirectory2;
            RE::BSResource::ID hud;
            hud.GenerateFromPath("Interface\\HUDMenu.swf");
            RE::BSResource::ID copy;
            copy.GenerateFromPath("REBenchR24\\HUDMenu.swf");
            bool isThere = false;
            RE::BSResource::ID next;
            bool isNext = false;
            {
                auto cursor = Directory::GetReader();
                if (!Directory::Exists(*cursor, hud)) {
                    return Step::skip("the HUD's movie isn't in an archive");
                }
                isThere = Directory::Goto(*cursor, hud);
                RE::BSTSmartPointer<RE::BSResource::Stream> stream;
                isNext = Directory::Next(*cursor, next, stream);
            }
            ctx.note("directory", std::format("goto {}, next {} dir {:08X} (its own {:08X})", isThere, isNext, next.dir, hud.dir));
            if (!isThere || !isNext) {
                return Step::fail("Goto or Next says no to a file an archive has");
            }
            // the copies stay in the game's directory until it ends: nothing asks for that folder
            Directory::ReplicateDirTo(hud, copy, false, 0);
            {
                auto cursor = Directory::GetReader();
                if (!Directory::Exists(*cursor, copy) || !Directory::Exists(*cursor, hud)) {
                    return Step::fail("the movie isn't in the new folder after ReplicateDirTo, or left its own");
                }
            }
            return Step::pass();
        }

        REBENCH_PROBE("R24", "engine-files", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "Plugins.txt read whole and active only; a walk of the archives' directory; Interface listed again under a folder of the probe's own (for the "
                               "session)",
            },
            [](Context& ctx) -> Step {
                return files(ctx);
            });

        // ------------------------------------------------------------------------------------------------ script stacks

        class LogSink final : public RE::BSTEventSink<RE::BSScript::LogEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::BSScript::LogEvent&, RE::BSTEventSource<RE::BSScript::LogEvent>*) override
            {
                ++count;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::atomic<std::uint32_t> count{ 0 };
        };

        /**
         * A stack that waits in a latent call isn't run by the script threads, so it can be read here.
         */
        Step stackDump(Context& ctx)
        {
            const auto game = RE::GameVM::GetSingleton();
            const auto vm = game ? game->GetVM() : nullptr;
            if (!vm || className(vm.get()) != "BSScript::Internal::VirtualMachine") {
                return Step::skip("the script machine isn't there");
            }
            auto& machine = static_cast<RE::BSScript::Internal::VirtualMachine&>(*vm);
            RE::BSTSmartPointer<RE::BSScript::Stack> chosen;
            {
                const RE::BSAutoLock lock{ machine.runningStacksLock };
                for (const auto& [id, stack] : machine.allRunningStacks) {
                    if (stack && stack->top && stack->state == RE::BSScript::Stack::State::kWaitingOnLatentFunction) {
                        chosen = stack;
                        break;
                    }
                }
            }
            if (!chosen) {
                return ctx.step() < 300 ? Step::next() : Step::skip("no script waits in a latent call");
            }
            LogSink sink;
            machine.errorLogger->RegisterSink(&sink);
            chosen->DumpDebugInfo(*machine.errorLogger);
            machine.errorLogger->UnregisterSink(&sink);
            ctx.note("dump", std::format("stack {}, {} frames, {} lines", chosen->stackID, chosen->frames, sink.count.load()));
            return sink.count > chosen->frames ? Step::pass() : Step::fail("the dump has no line for the stack and each of its frames");
        }

        REBENCH_PROBE("R24", "engine-stack-dump", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 310,
                .description = "a waiting script's stack written to the script log, its lines counted by a sink",
            },
            [](Context& ctx) -> Step {
                return stackDump(ctx);
            });

        // ------------------------------------------------------------------------------- obstacles, camera, hair, offset

        Step obstacles(Context& ctx)
        {
            auto* manager = RE::NavMeshObstacleCoverManager::GetSingleton();
            if (className(manager) != "NavMeshObstacleCoverManager") {
                return Step::fail("GetSingleton gives a " + className(manager));
            }
            std::uint32_t flagged = 0;
            std::uint32_t others = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMovableStatic>()) {
                const bool isObstacle = manager->IsObstacle(form);
                if (form->GetObstacle() && !isObstacle) {
                    return Step::fail(std::format("{:08X} is flagged an obstacle, IsObstacle says no", form->GetFormID()));
                }
                flagged += form->GetObstacle() ? 1 : 0;
                others += form->GetObstacle() || isObstacle ? 0 : 1;
            }
            const bool isNone = manager->GetObstacleCoverData("REBench\\NoSuchModel.nif", 0) == nullptr;
            ctx.note("movable statics", std::format("{} flagged, {} no obstacle", flagged, others));
            if (!isNone) {
                return Step::fail("a model that doesn't exist gives cover");
            }
            return flagged && others ? Step::pass() : Step::skip("the data has no movable static of one kind");
        }

        REBENCH_PROBE("R24", "engine-obstacles", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the obstacle cover manager's class, and its rule against the flag of every movable static",
            },
            [](Context& ctx) -> Step {
                return obstacles(ctx);
            });

        Step cubeMap(Context& ctx)
        {
            const RE::NiPointer<RE::NiAVObject> scene(new RE::NiNode(0));
            const auto references = scene->refCount;
            {
                const RE::NiPointer<RE::BSCubeMapCamera> camera(RE::BSCubeMapCamera::Create());
                if (className(camera.get()) != "BSCubeMapCamera") {
                    return Step::fail("Create gives a " + className(camera.get()));
                }
                camera->AddCubeMapScene(scene.get());
                ctx.note("scene", std::format("{} objects, {} -> {} references", camera->cubeMapScene.size(), references, scene->refCount));
                if (camera->cubeMapScene.size() != 1 || camera->cubeMapScene[0] != scene || scene->refCount != references + 1) {
                    return Step::fail("the camera's scene isn't the object it was given, with a reference of its own");
                }
            }
            return scene->refCount == references ? Step::pass() : Step::fail("the camera kept its scene's object when it was destroyed");
        }

        REBENCH_PROBE("R24", "engine-cube-map", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a cube map camera made, given an object to draw, and destroyed; nothing is drawn",
            },
            [](Context& ctx) -> Step {
                return cubeMap(ctx);
            });

        /**
         * The offset is zero without a drawn weapon; with one it is some units at most.
         */
        Step offset(Context& ctx)
        {
            const auto state = RE::PlayerCamera::GetSingleton()->GetState(RE::CameraStates::kFirstPerson);
            if (className(state.get()) != "FirstPersonState") {
                return Step::skip("the first person state is a " + className(state.get()));
            }
            auto& first = static_cast<RE::FirstPersonState&>(*state);
            RE::NiPoint3 got{ 9.0F, 9.0F, 9.0F };
            first.GetGeometryOffset(got);
            const bool isDrawn = RE::PlayerCharacter::GetSingleton()->GetWeaponMagicDrawn();
            ctx.note("offset", std::format("{} {} {}, weapon drawn {}", got.x, got.y, got.z, isDrawn));
            const float most = (std::max)({ std::abs(got.x), std::abs(got.y), std::abs(got.z) });
            if (!isDrawn && most > 0.0001F) {
                return Step::fail("the offset isn't zero with no weapon drawn");
            }
            return most < 200.0F ? Step::pass() : Step::fail("the offset isn't a few units");
        }

        REBENCH_PROBE("R24", "engine-geometry-offset", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the first person camera's offset for the drawn weapon",
            },
            [](Context& ctx) -> Step {
                return offset(ctx);
            });

        // --------------------------------------------------------------------- a plant, a mesh and a container of its own

        class HarvestSink final : public RE::BSTEventSink<RE::TESHarvestEvent::ItemHarvested>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESHarvestEvent::ItemHarvested&, RE::BSTEventSource<RE::TESHarvestEvent::ItemHarvested>*) override
            {
                ++count;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::uint32_t count = 0;
        };

        struct PlantRun
        {
            RE::NiPointer<RE::TESObjectREFR> plant;
            std::uint32_t phase = 0;
        };

        constexpr std::uint32_t EMPTY = 1u << 13;

        Step plant(Context& ctx)
        {
            auto& run = ctx.state<PlantRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (run.phase == 0) {
                RE::TESFlora* chosen = nullptr;
                for (auto* flora : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFlora>()) {
                    if (flora->produceItem && flora->produceItem->GetFormType() == RE::ENUM_FORM_ID::kALCH) {
                        chosen = flora;
                        break;
                    }
                }
                if (!chosen) {
                    return Step::skip("no plant gives an ingredient");
                }
                run.plant = place(ctx, *chosen);
                if (!run.plant) {
                    return Step::skip("the game placed no plant");
                }
                run.phase = 1;
                return Step::next();
            }
            if (!run.plant->Get3D()) {
                if (ctx.step() < 300) {
                    return Step::next();
                }
                destroy(ctx, run.plant);
                return Step::skip("the plant has no 3D after 300 frames");
            }
            auto* flora = run.plant->GetObjectReference()->As<RE::TESFlora>();
            auto* source = RE::TESHarvestEvent::ItemHarvested::GetEventSource();
            HarvestSink sink;
            source->RegisterSink(&sink);
            RE::TESProduceForm::SetHarvested(run.plant.get(), true);
            const bool isEmpty = (run.plant->formFlags & EMPTY) != 0;
            RE::TESProduceForm::UpdateProduce3D(*run.plant, run.plant->Get3D(), false);
            RE::TESProduceForm::SetHarvested(run.plant.get(), false);
            const bool isFull = (run.plant->formFlags & EMPTY) == 0;
            const auto events = sink.count;
            const auto before = player->GetInventoryObjectCount(flora->produceItem);
            const bool isTaken = flora->HandleActivate(run.plant.get(), player);
            const auto after = player->GetInventoryObjectCount(flora->produceItem);
            const bool isHarvested = (run.plant->formFlags & EMPTY) != 0;
            source->UnregisterSink(&sink);
            if (after > before) {
                RE::TESObjectREFR::RemoveItemData data{ flora->produceItem, static_cast<std::int32_t>(after - before) };
                player->RemoveItem(data);
            }
            destroy(ctx, run.plant);
            ctx.note("plant",
                std::format("{:08X}: empty {}, full {}, {} events, harvested {} ({}), produce {} -> {}",
                    flora->GetFormID(),
                    isEmpty,
                    isFull,
                    events,
                    isTaken,
                    isHarvested,
                    before,
                    after));
            if (!isEmpty || !isFull || events != 2) {
                return Step::fail("SetHarvested didn't mark the plant empty and full with an event each");
            }
            return isTaken && isHarvested ? Step::pass() : Step::fail("the plant wasn't harvested by HandleActivate");
        }

        REBENCH_PROBE("R24", "engine-plant", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 310,
                .description = "a plant of the probe's own marked harvested and grown, then harvested for the player; the produce is taken away again",
            },
            [](Context& ctx) -> Step {
                return plant(ctx);
            });

        /**
         * The first geometry under an object that has no segments.
         */
        RE::BSGeometry* firstGeometry(RE::NiAVObject* a_object)
        {
            if (!a_object) {
                return nullptr;
            }
            if (auto* geometry = a_object->IsGeometry()) {
                return geometry;
            }
            if (auto* node = a_object->IsNode()) {
                for (const auto& child : node->children) {
                    if (auto* found = firstGeometry(child.get())) {
                        return found;
                    }
                }
            }
            return nullptr;
        }

        struct ContainerRun
        {
            RE::NiPointer<RE::TESObjectREFR> container;
            std::uint32_t phase = 0;
            std::uint32_t tried = 0;
            std::uint32_t since = 0;
        };

        std::uint32_t itemCount(RE::TESObjectREFR& a_reference)
        {
            std::uint32_t count = 0;
            if (a_reference.inventoryList) {
                const RE::BSAutoReadLock lock{ a_reference.inventoryList->rwLock };
                for (const auto& item : a_reference.inventoryList->data) {
                    count += item.GetCount();
                }
            }
            return count;
        }

        Step container(Context& ctx)
        {
            auto& run = ctx.state<ContainerRun>();
            auto* data = RE::TESDataHandler::GetSingleton();
            if (run.phase == 0) {
                // any container with a model: its mesh stands in for a hair mesh, its inventory takes the components
                RE::TESObjectCONT* chosen = nullptr;
                std::uint32_t index = 0;
                for (auto* form : data->GetFormArray<RE::TESObjectCONT>()) {
                    const char* model = form->GetModel();
                    if (model && *model && index++ == run.tried) {
                        chosen = form;
                        break;
                    }
                }
                run.since = ctx.step();
                run.container = chosen ? place(ctx, *chosen) : nullptr;
                if (!run.container) {
                    return Step::skip("the game placed no container");
                }
                run.phase = 1;
                return Step::next();
            }
            auto* geometry = firstGeometry(run.container->Get3D());
            if (!geometry) {
                if (ctx.step() - run.since < 60) {
                    return Step::next();
                }
                // a model without a mesh (a marker, a body's): the next container
                destroy(ctx, run.container);
                run.container = nullptr;
                run.phase = 0;
                return ++run.tried < 8 ? Step::next() : Step::skip("none of 8 containers has a mesh");
            }
            RE::HeadPart::HideShowHair(geometry, 0, true);
            const bool isHidden = geometry->GetAppCulled();
            RE::HeadPart::HideShowHair(geometry, 0, false);
            const bool isShown = !geometry->GetAppCulled();

            RE::TESObjectMISC* junk = nullptr;
            std::uint32_t want = 0;
            for (auto* form : data->GetFormArray<RE::TESObjectMISC>()) {
                if (form->componentData && form->componentData->size() == 1 && (*form->componentData)[0].first->As<RE::BGSComponent>()) {
                    junk = form;
                    want = 2 * (*form->componentData)[0].second.i;
                    break;
                }
            }
            const auto before = itemCount(*run.container);
            if (junk) {
                RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>> consumed;
                consumed.push_back(RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>{ junk, 2u });
                RE::nsWorkbenchUtils::GiveSpareChangeToPlayer(nullptr, consumed, run.container.get(), false);
            }
            const auto after = itemCount(*run.container);
            destroy(ctx, run.container);
            ctx.note("mesh", std::format("hidden {}, shown {}", isHidden, isShown));
            ctx.note("spare", std::format("2 of {:08X} give {} -> {}, {} components in them", junk ? junk->GetFormID() : 0, before, after, want));
            if (!isHidden || !isShown) {
                return Step::fail("HideShowHair didn't hide and show a mesh without hair segments");
            }
            return !junk || after == before + want ? Step::pass() : Step::fail("the container didn't get the components of the two items");
        }

        REBENCH_PROBE("R24", "engine-spare-change", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a container of the probe's own: its mesh hidden and shown as a hair's, and the components of two junk items put into it",
            },
            [](Context& ctx) -> Step {
                return container(ctx);
            });

        Step workshopContainers(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* location = player->GetCurrentLocation();
            if (!location) {
                return Step::skip("the player is in no location");
            }
            const auto count = [&](const bool a_skipPlayer, bool& a_hasPlayer) {
                RE::BSScrapArray<RE::NiPointer<RE::TESObjectREFR>> containers;
                RE::Workshop::AddOtherContainers(containers, location, a_skipPlayer);
                a_hasPlayer = std::ranges::any_of(containers, [&](const auto& a_container) {
                    return a_container.get() == player;
                });
                return containers.size();
            };
            bool isWith = false;
            bool isWithout = false;
            const auto with = count(false, isWith);
            const auto without = count(true, isWithout);
            ctx.note("containers", std::format("{} with the player ({}), {} without ({})", with, isWith, without, isWithout));
            return isWith && !isWithout && with == without + 1 ? Step::pass() : Step::fail("the player isn't in the first list alone");
        }

        REBENCH_PROBE("R24", "engine-workshop-containers", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the containers a location's building may use, with and without the player; a settlement with a supply line shows more",
            },
            [](Context& ctx) -> Step {
                return workshopContainers(ctx);
            });
    }
}
