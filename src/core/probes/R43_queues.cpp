// What the engine does later or on another thread with what it is given: a file task's end, graphics resources to release, a hit for an own settler.

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>

#include <REX/W32/D3D11.h>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BSD3DResourceCreator.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/IOTask.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TaskQueueInterface.h"

#include "core/probes/R38_people.h"
#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the end of a file task

        std::uint32_t g_processed = 0;

        void ownNothing(void*)
        {}

        void ownPostProcess(void*)
        {
            ++g_processed;
        }

        /**
         * A task of the bench's own, which does nothing but count its PostProcess: the queue takes a reference of it, and the main thread's update
         * gives it back after that one call.
         */
        void judgePostProcess(Checks& a_tally)
        {
            constexpr std::size_t POST_PROCESS = 6;
            static std::array<std::uintptr_t, 10> vtable{};
            vtable.fill(reinterpret_cast<std::uintptr_t>(&ownNothing));
            vtable[POST_PROCESS] = reinterpret_cast<std::uintptr_t>(&ownPostProcess);
            static Blank<RE::IOTask> memory;
            auto& task = *memory;
            const auto* functions = vtable.data();
            at<const std::uintptr_t*>(&task, 0) = functions;
            task.refCount = 1;
            task.state = static_cast<std::int32_t>(RE::BS_TASK_STATE::kFinishing);
            g_processed = 0;

            auto* manager = RE::IOManager::GetSingleton();
            manager->AddPostProcessTask(&task);
            const std::uint32_t queued = task.refCount;
            const auto early = g_processed;
            // one update takes tasks until its time is up, so what waits before the own one may take a few
            for (std::uint32_t i = 0; i < 50 && g_processed == 0; ++i) {
                static_cast<void>(manager->UpdateQueue());
            }
            const std::uint32_t left = task.refCount;
            a_tally.check("IOManager::AddPostProcessTask", queued == 2 && early == 0 && g_processed == 1, [&] {
                return std::format("the queue holds {} references, and PostProcess ran {} and {} times", queued - 1, early, g_processed);
            });
            a_tally.check("IOManager::UpdateQueue", g_processed == 1 && left == 1 && task.state == static_cast<std::int32_t>(RE::BS_TASK_STATE::kCompleted), [&] {
                return std::format("PostProcess ran {} times, {} references are left and the state is {}", g_processed, left, task.state);
            });
        }

        Step fileTask(Context& ctx)
        {
            Checks tally;
            judgePostProcess(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "file-task", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "AddPostProcessTask keeps an own task, and UpdateQueue calls its PostProcess once and lets it go",
            },
            fileTask);

        // ---- graphics resources

        using Buffer = RE::BSGraphics::Buffer;
        using Texture = RE::BSGraphics::Texture;

        /**
         * How many references a graphics object has.
         */
        template <class T>
        std::uint32_t references(T* a_object)
        {
            a_object->AddRef();
            return a_object->Release();
        }

        struct Resources
        {
            Phase phase;
            Buffer* buffer = nullptr;
            Texture* texture = nullptr;
            REX::W32::ID3D11Buffer* ownBuffer = nullptr;
            REX::W32::ID3D11Texture2D* ownTexture = nullptr;
            std::uint32_t before[2]{};
            bool shared = false;
        };

        /**
         * A vertex buffer and a texture of the bench's own, each with one more reference on its graphics object: once they were given to be
         * released, that reference is the only one left. A thread's flag keeps the buffer out of the large ones that many share, whose object
         * stays.
         */
        Step releases(Context& ctx)
        {
            enum : std::uint32_t
            {
                Made,
                Given,
            };

            constexpr std::uint32_t LONGEST = 120;
            auto& state = ctx.state<Resources>();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            auto* creator = data ? data->resourceCreator : nullptr;
            if (!creator) {
                return Step::fail("there is no resource creator");
            }
            if (state.phase.at == Made) {
                if (!state.buffer) {
                    std::array<float, 9> vertices{ 0.0F, 0.0F, 0.0F, 1.0F, 0.0F, 0.0F, 0.0F, 1.0F, 0.0F };
                    std::uint32_t size = sizeof(vertices);
                    {
                        static const REL::Relocation<std::uint32_t*> threadIndex{ REL::RelocationID(842564, 2787938) };
                        const auto* const threads = reinterpret_cast<std::byte* const*>(__readgsqword(0x58));
                        const Swapped alone(at<bool>(threads[*threadIndex], REL::Module::IsVR() ? 0x1524 : 0x1534), true);
                        state.buffer = renderer->CreateVertexBuffer(size, vertices.data(), 12, 0);
                    }
                    std::array<std::uint32_t, 64> texels{};
                    constexpr auto RGBA8 = static_cast<RE::BSGraphics::Format>(REX::W32::DXGI_FORMAT_R8G8B8A8_UNORM);
                    state.texture = renderer->CreateTextureFromBuffer(8, 8, reinterpret_cast<char*>(texels.data()), false, false, RE::BSGraphics::Usage::kDefault, RGBA8, false);
                    return state.buffer && state.texture ? Step::next() : Step::fail("the buffer or the texture can't be made");
                }
                if (!state.buffer->buffer || !state.texture->texture) {
                    return state.phase.waited(ctx) < LONGEST ? Step::next() : Step::fail("the buffer or the texture has no graphics object");
                }
                state.ownBuffer = state.buffer->buffer;
                state.ownTexture = state.texture->texture;
                state.ownBuffer->AddRef();
                state.ownTexture->AddRef();
                state.before[0] = references(state.ownBuffer);
                state.before[1] = references(state.ownTexture);
                state.shared = state.buffer->heapAllocated;
                creator->AddBufferToRelease(state.buffer);
                creator->AddTextureToRelease(state.texture);
                return state.phase.to(ctx, Given);
            }
            const auto buffer = references(state.ownBuffer);
            const auto texture = references(state.ownTexture);
            if (((buffer > 1 && !state.shared) || texture > 1) && state.phase.waited(ctx) < LONGEST) {
                return Step::next();
            }
            state.ownBuffer->Release();
            state.ownTexture->Release();
            Checks tally;
            if (state.shared) {
                tally.leave({ "BSD3DResourceCreator::AddBufferToRelease" }, "the buffer is a part of a shared one");
            } else {
                tally.check("BSD3DResourceCreator::AddBufferToRelease", state.before[0] >= 2 && buffer == 1, [&] {
                    return std::format("the buffer's object goes from {} references to {}", state.before[0], buffer);
                });
            }
            tally.check("BSD3DResourceCreator::AddTextureToRelease", state.before[1] >= 2 && texture == 1, [&] {
                return std::format("the texture's object goes from {} references to {}", state.before[1], texture);
            });
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "resource-release", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 400,
                .description = "an own vertex buffer and an own texture given to AddBufferToRelease and AddTextureToRelease lose the engine's references on their graphics objects",
            },
            releases);

        // ---- a hit

        // a packed task as the queue keeps it: what to do, and the arguments
        struct PackedTask
        {
            std::uint32_t type = 0;
            std::array<std::uint64_t, 15> arguments{};
        };

        static_assert(sizeof(PackedTask) == 0x80);

        constexpr std::uint32_t HIT_ME = 14;

        struct Hits
        {
            Phase phase;
            RE::ObjectRefHandle handle;
            float before = 0.0F;
        };

        /**
         * A hit on the heap of the game, which the task deletes, made as the engine makes its copies.
         */
        RE::HitData* makeHit(RE::Actor& a_target, const float a_damage)
        {
            using func_t = RE::HitData* (*)(void*);
            static const REL::Relocation<func_t> construct{ REL::RelocationID(335592, 2236839) };
            auto* hit = construct(RE::malloc(sizeof(RE::HitData)));
            hit->InitializeHitData(RE::PlayerCharacter::GetSingleton(), &a_target, a_damage);
            return hit;
        }

        /**
         * What an attacker's skill does to a hit's damage, with no target and no weapon: the damage times his attackDamageMult and the hit's own
         * bonus. An own settler is the attacker, as he has no perks.
         */
        void judgeDamage(Checks& a_tally, RE::Actor& a_attacker)
        {
            auto* mult = RE::ActorValue::GetSingleton()->attackDamageMult;
            const float before = a_attacker.GetActorValue(*mult);
            for (const float skill : { 1.0F, 2.5F, 0.5F }) {
                a_attacker.SetActorValue(*mult, skill);
                RE::ScopedHitData hit;
                hit->InitializeHitData(&a_attacker, nullptr, 10.0F);
                hit->healthDamage = 100.0F;
                hit->physicalDamage = 40.0F;
                hit->bonusHealthDamageMult = 1.5F;
                hit->flags = static_cast<RE::HitData::Flag>(0);
                hit->AdjustAttackDamage();
                const float wanted = skill * 1.5F;
                a_tally.check("HitData::AdjustAttackDamage", isNear(hit->healthDamage, 100.0F * wanted, 0.05F) && isNear(hit->physicalDamage, 40.0F * wanted, 0.05F), [&] {
                    return std::format("100 and 40 become {} and {} at a skill of {}, not {} and {}",
                        hit->healthDamage,
                        hit->physicalDamage,
                        skill,
                        100.0F * wanted,
                        40.0F * wanted);
                });
            }
            a_attacker.SetActorValue(*mult, before);
        }

        Step ownHits(Context& ctx)
        {
            enum : std::uint32_t
            {
                Place,
                Wait,
                Queued,
                Unpacked,
            };

            constexpr std::uint32_t LONGEST = 300;
            auto& state = ctx.state<Hits>();
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, state.handle);
                return a_step;
            };
            if (state.phase.at == Place) {
                state.handle = placeSettler(ctx);
                return state.handle ? state.phase.to(ctx, Wait) : Step::fail("no settler placed");
            }
            const auto actor = r38::loadedActor(state.handle);
            auto* health = RE::ActorValue::GetSingleton()->health;
            if (!actor) {
                return state.phase.at == Wait && state.phase.waited(ctx) < LONGEST ? Step::next() : finish(Step::fail("the settler isn't loaded"));
            }
            const float now = actor->GetActorValue(*health);
            if (state.phase.at == Wait) {
                Checks damage;
                judgeDamage(damage, *actor);
                if (damage.isWrong()) {
                    return finish(damage.result(ctx));
                }
                static_cast<void>(damage.result(ctx));
                state.before = now;
                RE::ScopedHitData hit;
                hit->InitializeHitData(RE::PlayerCharacter::GetSingleton(), actor.get(), 10.0F);
                RE::TaskQueueInterface::GetSingleton()->QueueActorHitMe(actor.get(), *hit);
                return state.phase.to(ctx, Queued);
            }
            if (now >= state.before - 0.5F) {
                return state.phase.waited(ctx) < LONGEST ? Step::next() : finish(Step::fail(std::format("the settler's health stays {} after hit {}", now, state.phase.at - Wait)));
            }
            if (state.phase.at == Queued) {
                ctx.note("TaskQueueInterface::QueueActorHitMe", std::format("1 ok: the health went from {} to {}", state.before, now));
                state.before = now;
                PackedTask task{ .type = HIT_ME, .arguments = {} };
                task.arguments[0] = actor->GetActorHandle().native_handle();
                task.arguments[1] = reinterpret_cast<std::uintptr_t>(makeHit(*actor, 10.0F));
                RE::TaskQueueInterface::TaskUnpackFunc(reinterpret_cast<RE::BSPackedTask&>(task));
                return state.phase.to(ctx, Unpacked);
            }
            ctx.note("TaskQueueInterface::TaskUnpackFunc", std::format("1 ok: the health went from {} to {}", state.before, now));
            return finish(Step::pass("a hit's damage follows its attacker's skill, and a queued and an unpacked hit both hurt the settler"));
        }

        REBENCH_PROBE("R43", "own-hits", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1200,
                .description = "AdjustAttackDamage takes an own settler's attackDamageMult into an own hit, and QueueActorHitMe and TaskUnpackFunc land a hit on him",
            },
            ownHits);
    }
}
