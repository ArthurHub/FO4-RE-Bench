// Scenes of the bench's own, whose only actor is a thing of the bench's: who may play in them, how a random one is queued, how their talk
// ends, and how an actor gets his package again. The thing's virtual functions tell what a scene does to it.

#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSSceneAction.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/TESForms.h"

#include "core/probes/R38_alias.h"
#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        using SceneBit = RE::BGSScene::BOOL_BITS;

        // the slots of TESObjectREFR that a scene calls
        constexpr std::size_t GET_SCENE = 0x5C;
        constexpr std::size_t SET_SCENE = 0x5D;
        constexpr std::size_t STOP_DIALOGUE = 0x61;
        constexpr std::size_t REFERENCE_SLOTS = 0xC6;

        /**
         * One call that the thing got: which slot, and with what.
         */
        struct Call
        {
            std::size_t slot = 0;
            std::uint64_t argument = 0;

            bool operator==(const Call&) const = default;
        };

        std::vector<Call> calls;
        const RE::BGSScene* currentScene = nullptr;

        const RE::BGSScene* answerScene(const void*)
        {
            return currentScene;
        }

        void recordScene(const void*, const RE::BGSScene* a_scene)
        {
            calls.push_back({ SET_SCENE, reinterpret_cast<std::uint64_t>(a_scene) });
        }

        void recordStop(const void*, const bool a_flag)
        {
            calls.push_back({ STOP_DIALOGUE, a_flag ? 1ULL : 0ULL });
        }

        constexpr std::uint32_t bit(const SceneBit a_bit)
        {
            return static_cast<std::uint32_t>(a_bit);
        }

        /**
         * A scene of zeros with a quest and one actor or none. The game never learns of it.
         */
        class OwnScene
        {
        public:
            OwnScene(RE::TESQuest* a_quest, const std::uint32_t a_alias, const std::uint32_t a_actors)
                : _alias(a_alias)
            {
                // a number no form has: the end of a scene's talk is told to the radio by it
                constexpr std::uint32_t NO_FORM = 0xFF7FFFFE;
                _scene->formID = NO_FORM;
                _scene->parentQuest = a_quest;
                for (void* list : { static_cast<void*>(&_scene->actors), static_cast<void*>(&_scene->actorFlags), static_cast<void*>(&_scene->actorProgressionFlags) }) {
                    at<std::uint32_t*>(list, 0) = list == &_scene->actors ? &_alias : &_none;
                    at<std::uint32_t>(list, SIZE_AT) = a_actors;
                }
            }

            OwnScene(const OwnScene&) = delete;
            OwnScene& operator=(const OwnScene&) = delete;

            RE::BGSScene* operator->()
            {
                return &*_scene;
            }

            RE::BGSScene* get()
            {
                return &*_scene;
            }

            [[nodiscard]] std::uint32_t& bits()
            {
                return reinterpret_cast<std::uint32_t&>(_scene->niFlags);
            }

            void setFlags(const std::uint32_t a_flags)
            {
                constexpr std::size_t FLAGS_AT = 0xB8;
                at<std::uint32_t>(&*_scene, FLAGS_AT) = a_flags;
            }

            void setAction(RE::BGSSceneAction** a_action)
            {
                at<RE::BGSSceneAction**>(&_scene->actions, 0) = a_action;
                at<std::uint32_t>(&_scene->actions, SIZE_AT) = 1;
            }

        private:
            static constexpr std::size_t SIZE_AT = 0x10;

            Blank<RE::BGSScene> _scene;
            std::uint32_t _alias;
            std::uint32_t _none = 0;
        };

        /**
         * What the game knows of random scenes: whether one runs, and how long until another may start.
         */
        struct RandomScenes
        {
            static bool& isRunning()
            {
                static const REL::Relocation<bool*> running{ REL::RelocationID(947457, 2692090, 947457, 4799382) };
                return *running;
            }

            static float& wait()
            {
                static const REL::Relocation<float*> timer{ REL::RelocationID(266110, 2692091, 266110, 4799383) };
                return *timer;
            }
        };

        /**
         * The talk of the scene's actor ends when he plays in it and it runs.
         */
        void judgeEnd(Checks& a_tally, const r38::AliasSwap& a_alias)
        {
            constexpr auto BINDING = "BGSScene::EndAllSceneDialogue";
            OwnScene scene(a_alias.quest(), a_alias.alias(), 1);
            OwnScene other(a_alias.quest(), a_alias.alias(), 1);
            const auto ask = [&](const bool a_isActive, OwnScene& a_current, const bool a_stops) {
                scene.bits() = a_isActive ? bit(SceneBit::kActive) : 0;
                currentScene = a_current.get();
                calls.clear();
                scene->EndAllSceneDialogue();
                const auto seen = std::exchange(calls, {});
                a_tally.answer(BINDING, seen == std::vector<Call>{ { STOP_DIALOGUE, 0 } }, a_stops, [&] {
                    return std::format("{} calls on the actor", seen.size());
                });
            };
            ask(true, scene, true);
            ask(true, other, false);
            ask(false, scene, false);
        }

        /**
         * A random scene without two people to talk is queued, and the wait for the next one goes on; another scene is left alone.
         */
        void judgeRandom(Checks& a_tally, const r38::AliasSwap& a_alias)
        {
            constexpr auto BINDING = "BGSScene::SetSceneRandomDialoguePack";
            constexpr float WAIT = 50.0F;
            constexpr float ONE_FRAME = 1.0F;
            OwnScene scene(a_alias.quest(), a_alias.alias(), 1);
            const auto ask = [&](const std::uint32_t a_bits, const bool a_isRunning, const std::uint32_t a_wanted) {
                const Swapped<bool> running(RandomScenes::isRunning(), a_isRunning);
                const Swapped<float> wait(RandomScenes::wait(), WAIT);
                scene.bits() = a_bits;
                scene->SetSceneRandomDialoguePack();
                const float left = RandomScenes::wait();
                const bool stays = a_isRunning || a_bits == 0;
                a_tally.check(BINDING, scene.bits() == a_wanted, [&] {
                    return std::format("the scene's state goes from {:#x} to {:#x}, not {:#x}", a_bits, scene.bits(), a_wanted);
                });
                a_tally.check(BINDING, stays ? isNear(left, WAIT, 1e-4F) : left <= WAIT && left > WAIT - ONE_FRAME, [&] {
                    return std::format("the wait goes from {} to {}", WAIT, left);
                });
            };
            constexpr auto RANDOM = bit(SceneBit::kRandom);
            ask(0, false, 0);
            ask(RANDOM, false, RANDOM | bit(SceneBit::kQueueActive));
            ask(RANDOM, true, RANDOM | bit(SceneBit::kQueueActive));
        }

        /**
         * Who may play in a scene: nobody that another scene holds, unless that one can be broken off. A random scene waits for the last.
         */
        void judgeActors(Checks& a_tally, const r38::AliasSwap& a_alias)
        {
            constexpr auto BINDING = "BGSScene::CanActorsRunScene";
            constexpr std::uint32_t INTERRUPTIBLE = 1 << 4;
            OwnScene scene(a_alias.quest(), a_alias.alias(), 1);
            OwnScene empty(a_alias.quest(), a_alias.alias(), 0);
            OwnScene other(a_alias.quest(), a_alias.alias(), 0);
            const auto ask = [&](OwnScene& a_scene, OwnScene* a_current, const bool a_may, const char* a_what) {
                a_scene.bits() = bit(SceneBit::kActive);
                currentScene = a_current ? a_current->get() : nullptr;
                calls.clear();
                a_tally.answer(BINDING, a_scene->CanActorsRunScene(), a_may, [&] {
                    return std::string(a_what);
                });
                return std::exchange(calls, {});
            };
            const std::vector<Call> takenOut{ { SET_SCENE, 0 } };
            ask(empty, nullptr, true, "a scene without actors");
            ask(scene, nullptr, true, "an actor in no scene");
            ask(scene, &scene, true, "an actor who is in it already");
            other.bits() = 0;
            a_tally.check(BINDING, ask(scene, &other, true, "an actor of a scene that is over") == takenOut, "he isn't taken out of a scene that is over");
            other.bits() = bit(SceneBit::kActive);
            a_tally.check(BINDING, ask(scene, &other, false, "an actor of another scene").empty(), "he is taken out of a scene he has to stay in");
            other.setFlags(INTERRUPTIBLE);
            a_tally.check(BINDING,
                ask(scene, &other, true, "an actor of a scene that can be broken off") == takenOut && (other.bits() & bit(SceneBit::kQueueActive)) != 0,
                "the other scene isn't told");

            const auto* shortest = RE::GameSettingCollection::GetSingleton()->GetSetting("fRandomSceneAgainMinTime");
            const auto* longest = RE::GameSettingCollection::GetSingleton()->GetSetting("fRandomSceneAgainMaxTime");
            const auto askRandom = [&](const bool a_isRunning, const float a_wait, const bool a_may) {
                const Swapped<bool> running(RandomScenes::isRunning(), a_isRunning);
                const Swapped<float> wait(RandomScenes::wait(), a_wait);
                empty.bits() = bit(SceneBit::kActive) | bit(SceneBit::kRandom);
                a_tally.answer(BINDING, empty->CanActorsRunScene(), a_may, [&] {
                    return std::format("a random scene, one runs: {}, the wait is {}", a_isRunning, a_wait);
                });
                const float next = RandomScenes::wait();
                a_tally.check(BINDING, !a_may || (RandomScenes::isRunning() && shortest && longest && next >= shortest->GetFloat() && next <= longest->GetFloat()), [&] {
                    return std::format("the next random scene waits {}", next);
                });
            };
            askRandom(false, -1.0F, true);
            askRandom(false, 100.0F, false);
            askRandom(true, -1.0F, false);
            currentScene = nullptr;
        }

        /**
         * An action that gives its actor packages, with none in it. It records when it has to do without one.
         */
        class OwnAction
        {
        public:
            explicit OwnAction(const std::uint32_t a_alias)
            {
                constexpr std::size_t TYPE_SLOT = 0x08;
                constexpr std::size_t NO_PACKAGE_SLOT = 0x13;
                _table[TYPE_SLOT] = reinterpret_cast<std::uintptr_t>(&type);
                _table[NO_PACKAGE_SLOT] = reinterpret_cast<std::uintptr_t>(&withoutPackage);
                at<const void*>(_bytes.data(), 0) = _table.data();
                get()->actorID = a_alias;
            }

            OwnAction(const OwnAction&) = delete;
            OwnAction& operator=(const OwnAction&) = delete;

            RE::BGSSceneAction* get()
            {
                return reinterpret_cast<RE::BGSSceneAction*>(_bytes.data());
            }

            void setRunning(const bool a_isRunning)
            {
                at<std::uint8_t>(_bytes.data(), 0x14) = a_isRunning ? 1 : 0;
            }

            static inline std::uint32_t kind = 0;
            static inline std::vector<const void*> asked;

        private:
            static std::uint32_t type(const void*)
            {
                return kind;
            }

            static void withoutPackage(const void*, const void* a_scene)
            {
                asked.push_back(a_scene);
            }

            alignas(16) std::array<std::byte, 0x60> _bytes{};
            std::array<std::uintptr_t, 0x20> _table{};
        };

        /**
         * The action the scene finds for an actor: his own, running, and one with packages.
         */
        void judgePackage(Checks& a_tally, const r38::AliasSwap& a_alias)
        {
            constexpr auto BINDING = "BGSScene::CheckforScenePackage";
            using Type = RE::BGSSceneAction::SCENE_ACTION_TYPE;
            auto* player = RE::PlayerCharacter::GetSingleton();
            OwnScene scene(a_alias.quest(), a_alias.alias(), 1);
            OwnAction action(a_alias.alias());
            auto* list = action.get();
            scene.setAction(&list);
            const auto ask = [&](const Type a_type, const bool a_isRunning, const bool a_isAsked) {
                OwnAction::kind = static_cast<std::uint32_t>(a_type);
                OwnAction::asked.clear();
                action.setRunning(a_isRunning);
                scene->CheckforScenePackage(player);
                const auto asked = std::exchange(OwnAction::asked, {});
                a_tally.answer(BINDING, asked == std::vector<const void*>{ scene.get() }, a_isAsked, [&] {
                    return std::format("type {}, running {}: asked {} times", OwnAction::kind, a_isRunning, asked.size());
                });
            };
            ask(Type::kPackage, true, true);
            ask(Type::kPackage, false, false);
            ask(Type::kTimer, true, false);
        }

        Step ownScene(Context& ctx)
        {
            auto* thing = findForm<RE::TESObjectMISC>([](const RE::TESObjectMISC& a_misc) {
                return *a_misc.GetModel() != '\0';
            });
            Things things;
            const auto handle = things.place(ctx, thing, ahead(120.0F));
            const auto item = handle ? handle.get() : Reference();
            if (!item) {
                return Step::fail("the thing wasn't placed");
            }
            Checks tally;
            {
                const r38::AliasSwap alias(handle);
                if (alias.quest()) {
                    OwnVtable<REFERENCE_SLOTS> slots(item.get());
                    slots.set(GET_SCENE, &answerScene);
                    slots.set(SET_SCENE, &recordScene);
                    slots.set(STOP_DIALOGUE, &recordStop);
                    judgeEnd(tally, alias);
                    judgeRandom(tally, alias);
                    judgeActors(tally, alias);
                } else {
                    tally.leave({ "BGSScene::EndAllSceneDialogue", "BGSScene::SetSceneRandomDialoguePack", "BGSScene::CanActorsRunScene" },
                        "no running quest has an alias to lend");
                }
            }
            {
                const r38::AliasSwap alias(RE::PlayerCharacter::GetSingleton()->GetHandle());
                if (alias.quest()) {
                    judgePackage(tally, alias);
                } else {
                    tally.leave({ "BGSScene::CheckforScenePackage" }, "no running quest has an alias to lend");
                }
            }
            things.removeAll(ctx);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R46", "own-scene", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .description = "Who may play in a scene of the bench's own, how a random one is queued, how its talk ends, and which action hands an actor his package again" },
            ownScene);
    }
}
