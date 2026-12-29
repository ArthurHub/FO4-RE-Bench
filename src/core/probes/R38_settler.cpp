// Probes of the questions an actor answers about himself: what each reads is set on a settler of the probe's own, asked for, and put
// back in the same frame, so both answers are seen and nobody else sees the change.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numbers>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "RE/Bethesda/ActiveEffect.h"
#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSDefaultObjectManager.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/IMovementInterface.h"
#include "RE/Bethesda/MovementAgent.h"
#include "RE/Bethesda/MovementController.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/Settings.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESPackages.h"
#include "RE/Bethesda/TESRace.h"
#include "RE/Bethesda/bhkCharacterController.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/R38_common.h"
#include "core/probes/R38_people.h"

namespace re_bench::probe::r38_settler
{
    namespace
    {
        using namespace r38;
        using d_common::placeSettler;
        using d_common::removeSettler;

        constexpr float NEAR_ENOUGH = 0.001F;

        // ------------------------------------------------------------------------------------ what the animation graph says

        /**
         * A bool of the actor's animation graph, set by its name for a scope. exists() is false for a graph without it.
         */
        class GraphBool
        {
        public:
            GraphBool(RE::Actor& a_actor, const char* a_name, const bool a_value)
                : _graph(a_actor),
                  _name(a_name),
                  _exists(_graph.GetGraphVariableImplBool(_name, _before) && _graph.SetGraphVariableBool(_name, a_value))
            {}

            GraphBool(const GraphBool&) = delete;
            GraphBool& operator=(const GraphBool&) = delete;

            ~GraphBool()
            {
                if (_exists) {
                    _graph.SetGraphVariableBool(_name, _before);
                }
            }

            [[nodiscard]] bool exists() const
            {
                return _exists;
            }

        private:
            RE::IAnimationGraphManagerHolder& _graph;
            RE::BSFixedString _name;
            bool _before = false;
            bool _exists;
        };

        /**
         * A float of the actor's animation graph, set by its name for a scope.
         */
        class GraphFloat
        {
        public:
            GraphFloat(RE::Actor& a_actor, const char* a_name, const float a_value)
                : _graph(a_actor),
                  _name(a_name),
                  _exists(_graph.GetGraphVariableImplFloat(_name, _before) && _graph.SetGraphVariableFloat(_name, a_value))
            {}

            GraphFloat(const GraphFloat&) = delete;
            GraphFloat& operator=(const GraphFloat&) = delete;

            ~GraphFloat()
            {
                if (_exists) {
                    _graph.SetGraphVariableFloat(_name, _before);
                }
            }

            [[nodiscard]] bool exists() const
            {
                return _exists;
            }

        private:
            RE::IAnimationGraphManagerHolder& _graph;
            RE::BSFixedString _name;
            float _before = 0.0F;
            bool _exists;
        };

        /**
         * The questions the engine asks the graph by a variable's number; the probe sets the variable by its name. An address that reads
         * another variable keeps its answer and fails on one side.
         */
        void judgeGraphBools(Tally& a_tally, RE::Actor& a_actor)
        {
            for (const bool isSet : { true, false }) {
                if (const GraphBool stops(a_actor, "bForceIdleStop", isSet); stops.exists()) {
                    a_tally.answer("Actor::GetRequiresIdleStop", a_actor.GetRequiresIdleStop(), isSet);
                }
                {
                    // either variable is enough: each is set alone, so a getter of only one of them fails
                    const GraphBool driven(a_actor, "bAnimationDriven", isSet);
                    const GraphBool turns(a_actor, "bAllowRotation", false);
                    if (driven.exists() && turns.exists()) {
                        a_tally.answer("Actor::IsAnimationDriven", a_actor.IsAnimationDriven(), isSet);
                    }
                }
                {
                    const GraphBool driven(a_actor, "bAnimationDriven", false);
                    const GraphBool turns(a_actor, "bAllowRotation", isSet);
                    if (driven.exists() && turns.exists()) {
                        a_tally.answer("Actor::IsAnimationDriven", a_actor.IsAnimationDriven(), isSet);
                    }
                }
                {
                    const GraphBool driven(a_actor, "bGraphDriven", isSet);
                    const GraphBool synced(a_actor, "bIsSynced", false);
                    if (driven.exists() && synced.exists()) {
                        a_tally.answer("Actor::IsGraphSetGraphDriven", a_actor.IsGraphSetGraphDriven(), isSet);
                    }
                }
                {
                    // the slot has to be the hands' one, without an attack; the actor's own flag against attacks beats a ready graph
                    const GraphBool ready(a_actor, "IsAttackReady", isSet);
                    const GraphBool disabled(a_actor, "bDisableAttackReady", false);
                    auto& bits = static_cast<RE::ActorState&>(a_actor);
                    if (ready.exists() && disabled.exists() && bits.meleeAttackState == 0) {
                        a_tally.answer("Actor::CanRangedAttack", a_actor.CanRangedAttack({ 0 }), isSet);
                        const Swapped flags(a_actor.boolFlags, decltype(a_actor.boolFlags){ RE::Actor::BOOL_FLAGS::kAttackingDisabled });
                        a_tally.answer("Actor::CanRangedAttack", a_actor.CanRangedAttack({ 0 }), false);
                    }
                }
            }
        }

        /**
         * Where he aims: his own angle less what the graph's aim variables turn it by. Heading and pitch are set to different values, so a
         * getter of the other one, one that adds instead of taking away, or the plain angle fails.
         */
        void judgeAim(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* controller = a_actor.currentProcess->middleHigh->charController.get();
            if (!controller) {
                return;
            }
            // upright: the aim of a tilted actor is worked out as a vector
            const Swapped tilt(a_actor.data.angle.x, 0.0F);
            const Swapped pitch(controller->pitchAngle, 0.0F);
            const Swapped roll(controller->rollAngle, 0.0F);
            const float facing = a_actor.data.angle.z;
            for (const auto& [heading, up] : { std::pair{ 0.31F, 0.12F }, std::pair{ -0.22F, -0.27F } }) {
                const GraphFloat aimHeading(a_actor, "AimHeadingCurrent", heading);
                const GraphFloat aimPitch(a_actor, "AimPitchCurrent", up);
                if (!aimHeading.exists() || !aimPitch.exists()) {
                    return;
                }
                const float gotHeading = a_actor.GetAimHeading();
                a_tally.check("Actor::GetAimHeading", std::abs(gotHeading - (facing - heading)) < NEAR_ENOUGH, [&] {
                    return std::format("{:.3f} for {:.3f} turned by {:.3f}", gotHeading, facing, heading);
                });
                const float gotPitch = a_actor.GetAimLooking();
                a_tally.check("Actor::GetAimLooking", std::abs(gotPitch + up) < NEAR_ENOUGH, [&] {
                    return std::format("{:.3f} for a pitch of {:.3f}", gotPitch, up);
                });
            }
        }

        // ------------------------------------------------------------------------------------ what his movement controller says

        /**
         * One interface in place of all those his movement controller has, for the probe's own thread and for a scope: its second function
         * gives a speed, its fifth a yes or no. The engine asks for an interface by its name, which is kept.
         */
        class OneInterface
        {
        public:
            explicit OneInterface(RE::Actor& a_actor)
                : _own(remember(a_actor.movementController.get()))
            {
                // both overloads look up the same way
                _own.set(LOOKUP, &give);
                _own.set(LOOKUP + 1, &give);
            }

            static void set(const float a_speed, const bool a_fixed)
            {
                state().speed = a_speed;
                state().isFixed = a_fixed;
                state().asked.clear();
            }

            [[nodiscard]] static const std::string& asked()
            {
                return state().asked;
            }

        private:
            using Lookup = void*(void*, const RE::BSFixedString&);
            static constexpr std::size_t LOOKUP = 2;
            static constexpr std::size_t SPEED = 1;
            static constexpr std::size_t FIXED = 4;

            struct State
            {
                Lookup* original = nullptr;
                std::thread::id thread;
                float speed = 0.0F;
                bool isFixed = false;
                std::string asked;
            };

            static State& state()
            {
                static State only;
                return only;
            }

            static void* remember(void* a_controller)
            {
                state().original = (*static_cast<Lookup***>(a_controller))[LOOKUP];
                state().thread = std::this_thread::get_id();
                return a_controller;
            }

            static float speed(const void*)
            {
                return state().speed;
            }

            static bool isFixed(const void*)
            {
                return state().isFixed;
            }

            static void* give(void* a_controller, const RE::BSFixedString& a_name)
            {
                if (std::this_thread::get_id() != state().thread) {
                    return state().original(a_controller, a_name);
                }
                static const std::array<std::uintptr_t, FIXED + 1> table = [] {
                    std::array<std::uintptr_t, FIXED + 1> slots{};
                    slots[SPEED] = reinterpret_cast<std::uintptr_t>(&speed);
                    slots[FIXED] = reinterpret_cast<std::uintptr_t>(&isFixed);
                    return slots;
                }();
                static const std::uintptr_t* object = table.data();
                state().asked = a_name.c_str();
                return static_cast<void*>(&object);
            }

            OwnVtable<11> _own;
        };

        /**
         * Whether he moves and runs is asked of the speed his controller wants, not of his position: just under and just over each limit.
         * The run's limit lies between his walk and his run, forward, where a game setting puts it.
         */
        void judgeMovement(Tally& a_tally, RE::Actor& a_actor, Context& ctx)
        {
            if (!a_actor.movementController) {
                return;
            }
            constexpr std::size_t FORWARD = 2;
            constexpr std::size_t WALK = 1;
            constexpr std::size_t RUN = 2;
            RE::Movement::MaxSpeeds most{};
            const bool hasSpeeds = static_cast<const RE::IMovementState&>(a_actor).DoGetCurrentMaxSpeeds(most);
            const float walk = most.speeds[FORWARD][WALK];
            const float full = most.speeds[FORWARD][RUN];
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* jog = settings ? settings->GetSetting("fJogInterpolationBetweenWalkAndRun") : nullptr;
            const float share = jog ? (jog->GetFloat() + 1.0F) * 0.5F : 0.0F;
            const float limit = walk * (1.0F - share) + full * share;
            const OneInterface controller(a_actor);
            for (const auto& [speed, wanted] : { std::pair{ 0.0F, false }, std::pair{ 4.9F, false }, std::pair{ 5.1F, true } }) {
                OneInterface::set(speed, false);
                a_tally.answer("Actor::GetMoving", a_actor.GetMoving(), wanted, [&] {
                    return std::format("at a speed of {}", speed);
                });
            }
            ctx.note("the speed's interface", OneInterface::asked());
            if (hasSpeeds && jog && full > walk) {
                for (const auto& [speed, wanted] : { std::pair{ limit * 0.98F, false }, std::pair{ limit * 1.02F, true } }) {
                    OneInterface::set(speed, false);
                    a_tally.answer("Actor::IsRunning", a_actor.IsRunning(), wanted, [&] {
                        return std::format("at a speed of {}, with {} at a walk, {} at a run and a limit of {}", speed, walk, full, limit);
                    });
                }
            }

            // a fixed heading takes both: the actor's flag or a knock, and a controller that holds him to it
            constexpr std::uint32_t HEADING_FIXED = 1U << 4;
            auto& flags = a_actor.niFlags.flags;
            auto& bits = static_cast<RE::ActorState&>(a_actor);
            const auto knockBefore = bits.knockState;
            for (const bool isHeld : { true, false }) {
                OneInterface::set(0.0F, isHeld);
                bits.knockState = 0;
                {
                    const Swapped free(flags, flags & ~HEADING_FIXED);
                    a_tally.answer("Actor::GetHeadingFixed", a_actor.GetHeadingFixed(), false);
                    bits.knockState = static_cast<std::uint32_t>(RE::KNOCK_STATE_ENUM::kExplode);
                    a_tally.answer("Actor::GetHeadingFixed", a_actor.GetHeadingFixed(), isHeld);
                    bits.knockState = 0;
                }
                const Swapped fixed(flags, flags | HEADING_FIXED);
                a_tally.answer("Actor::GetHeadingFixed", a_actor.GetHeadingFixed(), isHeld);
            }
            bits.knockState = knockBefore;
            ctx.note("the heading's interface", OneInterface::asked());
        }

        // ------------------------------------------------------------------------------------ what his own state says

        /**
         * The state bits a question depends on, set one at a time on an actor that stands about. What an untouched actor answers is asked
         * first; a question whose plain answer isn't the free one is left unjudged, not failed: a settler may sit down.
         */
        void judgeState(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& bits = static_cast<RE::ActorState&>(a_actor);
            auto& flags = a_actor.niFlags.flags;
            constexpr std::uint32_t IMMOBILE = 1U << 31;
            constexpr auto DOWN = static_cast<std::uint32_t>(RE::KNOCK_STATE_ENUM::kExplode);
            constexpr auto RESTRAINED = static_cast<std::uint32_t>(RE::LIFE_STATE::kRestrained);
            constexpr auto UNCONSCIOUS = static_cast<std::uint32_t>(RE::LIFE_STATE::kUnconscious);

            const auto withKnock = [&](const std::uint32_t a_state, const auto& a_ask) {
                const auto before = bits.knockState;
                bits.knockState = a_state;
                a_ask();
                bits.knockState = before;
            };
            const auto withLife = [&](const std::uint32_t a_state, const auto& a_ask) {
                const auto before = bits.lifeState;
                bits.lifeState = a_state;
                a_ask();
                bits.lifeState = before;
            };

            // free to walk: neither knocked down, restrained, unconscious nor held by the flag
            if (a_actor.CanMove()) {
                a_tally.answer("Actor::CanMove", true, true);
                const auto askNo = [&] {
                    a_tally.answer("Actor::CanMove", a_actor.CanMove(), false);
                };
                withKnock(DOWN, askNo);
                withLife(RESTRAINED, askNo);
                withLife(UNCONSCIOUS, askNo);
                const Swapped held(flags, flags | IMMOBILE);
                askNo();
            }
        }

        /**
         * Which keywords the engine asked the settler for, and what it is told: his keyword interface is the probe's for a moment.
         */
        struct Keywords
        {
            static inline std::vector<const RE::BGSKeyword*> asked;
            static inline std::size_t heldAt = 0;

            static bool hasKeyword(const RE::IKeywordFormBase*, const RE::BGSKeyword* a_keyword, const RE::TBO_InstanceData*)
            {
                asked.push_back(a_keyword);
                return asked.size() == heldAt;
            }

            static void answer(const std::size_t a_heldAt)
            {
                asked.clear();
                heldAt = a_heldAt;
            }
        };

        /**
         * The two questions that are keywords underneath. Swimming at the surface asks for the horse's and then the dog's and wants either;
         * warping asks for one and is turned off by it: the count, the keywords and the direction tell them from each other.
         */
        void judgeKeywords(Tally& a_tally, RE::Actor& a_actor)
        {
            constexpr std::size_t HAS_KEYWORD = 1;
            const auto* horse = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject(RE::DEFAULT_OBJECT::kKeywordHorse);
            const auto isDog = [](const RE::BGSKeyword* a_keyword) {
                return a_keyword && _stricmp(a_keyword->GetFormEditorID(), "ActorTypeDog") == 0;
            };
            OwnVtable<3> own(static_cast<RE::IKeywordFormBase*>(&a_actor));
            own.set(HAS_KEYWORD, &Keywords::hasKeyword);
            for (const std::size_t heldAt : { std::size_t{ 0 }, std::size_t{ 1 }, std::size_t{ 2 } }) {
                Keywords::answer(heldAt);
                a_tally.answer("Actor::ShouldSwimAtSurface", a_actor.ShouldSwimAtSurface(), heldAt != 0);
                const auto& asked = Keywords::asked;
                const std::size_t wanted = heldAt == 1 ? 1 : 2;
                a_tally.check("Actor::ShouldSwimAtSurface", asked.size() == wanted && asked[0] == horse && (wanted == 1 || isDog(asked[1])), [&] {
                    return std::format("asked for {} keywords, the first {}the horse's", asked.size(), !asked.empty() && asked[0] == horse ? "" : "not ");
                });
            }
            for (const std::size_t heldAt : { std::size_t{ 0 }, std::size_t{ 1 } }) {
                Keywords::answer(heldAt);
                a_tally.answer("Actor::CanWarpOnPathFailure", a_actor.CanWarpOnPathFailure(), heldAt == 0);
                a_tally.check("Actor::CanWarpOnPathFailure", Keywords::asked.size() == 1, [&] {
                    return std::format("asked for {} keywords", Keywords::asked.size());
                });
            }
        }

        // ------------------------------------------------------------------------------------ what his process and controller hold

        /**
         * Values put where the process and the controller keep them. Each is one no neighbour has, so a getter of another member fails.
         */
        void judgeProcess(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& process = *a_actor.currentProcess;
            // the pitch he looks with: his controller's and his own angle together. A flier has none, which is the other branch
            if (auto* controller = process.middleHigh->charController.get()) {
                auto& bits = static_cast<RE::ActorState&>(a_actor);
                const auto flyBefore = bits.flyState;
                bits.flyState = 0;
                const Swapped pitch(controller->pitchAngle, 0.35F);
                const Swapped angle(a_actor.data.angle.x, 0.05F);
                const float walking = a_actor.GetLooking();
                a_tally.check("Actor::GetLooking", std::abs(walking - 0.40F) < NEAR_ENOUGH, [&] {
                    return std::format("{:.3f} for 0.35 on the controller and 0.05 on the actor", walking);
                });
                bits.flyState = 1;
                const float flying = a_actor.GetLooking();
                a_tally.check("Actor::GetLooking", std::abs(flying - 0.05F) < NEAR_ENOUGH, [&] {
                    return std::format("{:.3f} for a flier at 0.05", flying);
                });
                bits.flyState = flyBefore;
            }

            // the radius: the cached one while its flag is set, else half the larger side of his bound by his scale, 16 at least, which is
            // cached again
            if (auto* cached = process.cachedValues) {
                constexpr std::uint32_t HAS_RADIUS = 1;
                const float radiusBefore = cached->cachedRadius;
                const auto flagsBefore = cached->flags;
                cached->cachedRadius = 77.5F;
                cached->flags |= HAS_RADIUS;
                a_tally.check("Actor::GetRadius", common::fEqual(a_actor.GetRadius(), 77.5F));
                cached->flags &= ~HAS_RADIUS;
                const auto low = a_actor.GetBoundMin();
                const auto high = a_actor.GetBoundMax();
                const float side = (std::max)({ high.x, -low.x, high.y, -low.y }) * 2.0F;
                const float wanted = (std::max)(16.0F, side * a_actor.GetScale() * 0.5F);
                const float radius = a_actor.GetRadius();
                a_tally.check("Actor::GetRadius", std::abs(radius - wanted) < 0.1F && (cached->flags & HAS_RADIUS) != 0, [&] {
                    return std::format("{:.2f} for a bound that gives {:.2f}", radius, wanted);
                });
                cached->cachedRadius = radiusBefore;
                cached->flags = flagsBefore;
            }

            // the lip animation: the loaded file's, null while it isn't loaded and without one. The file is memory of the probe's own
            if (process.high) {
                constexpr std::size_t STATE = 0x0C / sizeof(std::uint32_t);
                constexpr std::size_t ANIMATION = 0x20 / sizeof(std::uint32_t);
                constexpr std::uint32_t LOADED = 0x30000000;
                alignas(16) std::array<std::uint32_t, 16> file{};
                const void* animation = &file;
                std::memcpy(&file[ANIMATION], &animation, sizeof(animation));
                void*& slot = process.high->lipSynchAnim;
                {
                    const Swapped held(slot, static_cast<void*>(nullptr));
                    a_tally.pointer("AIProcess::GetLipAnim", process.GetLipAnim(), static_cast<const void*>(nullptr));
                }
                const Swapped held(slot, static_cast<void*>(file.data()));
                a_tally.pointer("AIProcess::GetLipAnim", process.GetLipAnim(), static_cast<const void*>(nullptr));
                file[STATE] = LOADED;
                a_tally.pointer("AIProcess::GetLipAnim", process.GetLipAnim(), animation);
            }

            // warping when a path fails in dialogue: the warp agent of his movement controller is told
            if (auto* controller = a_actor.movementController.get()) {
                auto* warp = controller->GetInterface("IMovementSetWarp");
                if (auto* agent = warp ? static_cast<RE::MovementPlannerAgentWarp*>(static_cast<RE::IMovementSetWarp*>(warp)) : nullptr) {
                    const Swapped force(agent->forceWarpBehavior, agent->forceWarpBehavior);
                    const Swapped disable(agent->disableWarping, agent->disableWarping);
                    for (const bool isAllowed : { true, false }) {
                        agent->forceWarpBehavior = !isAllowed;
                        a_actor.SetAllowWarpOnFailureInDialogue(isAllowed);
                        a_tally.answer("Actor::SetAllowWarpOnFailureInDialogue", agent->forceWarpBehavior, isAllowed);
                    }
                }
            }
        }

        /**
         * The shield is what lies in the biped slot his race names: an armor put there is it, a weapon or nothing isn't. An address that reads
         * a fixed slot, or gives whatever is there, fails.
         */
        void judgeShield(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* biped = a_actor.biped.get();
            const auto& armors = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>();
            const auto& weapons = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>();
            auto* armor = armors.empty() ? nullptr : armors.front();
            auto* weapon = weapons.empty() ? nullptr : weapons.front();
            if (!biped || !a_actor.race || !armor || !weapon) {
                return;
            }
            // two empty slots, so the actor loses nothing for the moment
            std::vector<std::int32_t> empty;
            for (std::int32_t i = 0; i < std::to_underlying(RE::BIPED_OBJECT::kTotal) && empty.size() < 2; ++i) {
                if (!biped->object[i].parent.object) {
                    empty.push_back(i);
                }
            }
            if (empty.size() < 2) {
                return;
            }
            auto& named = a_actor.race->data.shieldObject;
            const Swapped slot(named, std::remove_reference_t<decltype(named)>{ static_cast<RE::BIPED_OBJECT>(empty[1]) });
            // the body's slot is the race's too, and has to be told from the shield's
            auto& body = a_actor.race->data.bodyObject;
            const Swapped bodySlot(body, std::remove_reference_t<decltype(body)>{ static_cast<RE::BIPED_OBJECT>(empty[0]) });
            const auto ask = [&](const std::int32_t a_slot, RE::TESForm* a_object) {
                const Swapped held(biped->object[a_slot].parent.object, a_object);
                const RE::TESForm* wanted = a_object->GetFormType() == RE::ENUM_FORM_ID::kARMO ? a_object : nullptr;
                const bool isShield = a_slot == empty[1];
                a_tally.pointer("Actor::GetCurrentShield", static_cast<const RE::TESForm*>(a_actor.GetCurrentShield().object), isShield ? wanted : nullptr);
                const auto* at = wanted ? &biped->object[a_slot] : nullptr;
                a_tally.pointer("BipedAnim::GetShieldObject", biped->GetShieldObject(), isShield ? at : nullptr);
                a_tally.pointer("BipedAnim::GetBodyObject", biped->GetBodyObject(), isShield ? nullptr : at);
            };
            ask(empty[1], armor);
            ask(empty[0], armor);
            ask(empty[1], weapon);
        }

        /**
         * What he does by the package he runs: the package's own bits and the procedure it is at are changed for the moment.
         */
        void judgeRunning(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& process = *a_actor.currentProcess;
            auto& current = process.currentPackage;
            auto* package = current.package;
            if (!package || process.GetPackageThatIsRunning() != package || a_actor.boolFlags.any(RE::Actor::BOOL_FLAGS::kIsCommandedActor)) {
                return;
            }

            // what the package has him do of his own accord when it is interrupted, a bit each: he skips what its bit is off for. Only the bit
            // asked for differs from the rest, so an address that asks for another fails. The eighth asks for more than its bit
            for (const std::uint32_t behavior : { 0U, 1U, 2U, 3U, 4U, 5U, 6U }) {
                const auto bit = static_cast<std::uint16_t>(1U << behavior);
                {
                    const Swapped only(current.modifiedInterruptFlag, bit);
                    a_tally.answer("Actor::ShouldSkipFallOutBehavior", a_actor.ShouldSkipFallOutBehavior(behavior), false);
                }
                const Swapped others(current.modifiedInterruptFlag, static_cast<std::uint16_t>(~bit));
                a_tally.answer("Actor::ShouldSkipFallOutBehavior", a_actor.ShouldSkipFallOutBehavior(behavior), true);
            }

            // he waits while the procedure his package is at is the waiting one, or by a flag of the package. The procedure is looked for in the
            // game's own lists
            constexpr auto WAIT = static_cast<std::int32_t>(RE::PACKAGE_PROCEDURE::kWait);
            constexpr std::uint32_t MAY_WAIT = 1U << 16;
            const auto* lists = RE::TESPackage::GetProcedureLists();
            const Swapped flags(package->data.packFlags, package->data.packFlags & ~MAY_WAIT);
            std::uint32_t waits = 0;
            std::uint32_t works = 0;
            for (std::size_t type = 0; type < RE::TESPackage::PROCEDURE_LIST_COUNT; ++type) {
                using Procedure = std::remove_reference_t<decltype(package->procedureType)>;
                const Swapped procedure(package->procedureType, Procedure{ static_cast<RE::PACKAGE_PROCEDURE_TYPE>(type) });
                const Swapped index(current.currentProcedureIndex, 0);
                const bool isWait = lists[type] && lists[type][0] == WAIT;
                if (!lists[type] || (isWait ? waits : works) >= 5) {
                    continue;
                }
                ++(isWait ? waits : works);
                a_tally.answer("Actor::IsWaiting", a_actor.IsWaiting(), isWait, [&] {
                    return std::format("procedures {}", type);
                });
                if (!isWait) {
                    const Swapped may(package->data.packFlags, package->data.packFlags | MAY_WAIT);
                    a_tally.answer("Actor::IsWaiting", a_actor.IsWaiting(), true);
                }
            }
        }

        /**
         * He can run, but not while he swims in power armor: either alone doesn't stop him.
         */
        void judgeRun(Tally& a_tally, RE::Actor& a_actor)
        {
            constexpr std::uint32_t SWIMS = 0x400;
            auto& bits = static_cast<RE::ActorState&>(a_actor);
            auto* list = a_actor.extraList.get();
            if (!list || list->HasType(RE::EXTRA_DATA_TYPE::kPowerArmor) || !a_actor.CanRun()) {
                return;
            }
            const auto before = bits.moveMode;
            bits.moveMode = before | SWIMS;
            a_tally.answer("Actor::CanRun", a_actor.CanRun(), true);
            // the extra is only asked for, so one with nothing in it will do
            list->AddExtra(new RE::BSExtraData(RE::EXTRA_DATA_TYPE::kPowerArmor));
            a_tally.answer("Actor::CanRun", a_actor.CanRun(), false);
            bits.moveMode = before & ~SWIMS;
            a_tally.answer("Actor::CanRun", a_actor.CanRun(), true);
            bits.moveMode = before;
            (void)list->RemoveExtra(RE::EXTRA_DATA_TYPE::kPowerArmor);
        }

        /**
         * A quest's lines may be let go unless somebody is saying one: the settler says one of a quest nobody else speaks for.
         */
        void judgeInfos(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& high = *a_actor.currentProcess->high;
            std::vector<RE::TESQuest*> quests;
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (quest && quests.size() < 2 && quest->IsSafeToFreeInfos()) {
                    quests.push_back(quest);
                }
            }
            if (quests.size() < 2) {
                return;
            }
            const std::string binding = "TESQuest::IsSafeToFreeInfos";
            Blank<RE::TESTopicInfo> info;
            Blank<RE::DialogueItem> line;
            line->info = &*info;
            line->quest = quests[0];
            // a line without a topic is thrown away as it is asked for
            Blank<RE::TESTopic> topic;
            line->topic = &*topic;
            const Swapped greeting(high.greetTopic, &*line);
            a_tally.answer(binding, quests[0]->IsSafeToFreeInfos(), false);
            a_tally.answer(binding, quests[1]->IsSafeToFreeInfos(), true);
        }

        /**
         * A second passes for his magic: a running effect is a second older after it, or as old as before where it doesn't count its time; by
         * no other amount. An effect that ends in that second or is switched off is left out.
         */
        void judgeMagic(Tally& a_tally, RE::Actor& a_actor)
        {
            const auto ages = [&] {
                std::vector<std::pair<const RE::ActiveEffect*, float>> all;
                if (auto* list = a_actor.GetActiveEffectList()) {
                    for (const auto& effect : list->data) {
                        if (effect && effect->flags.none(RE::ActiveEffect::Flags::kInactive, RE::ActiveEffect::Flags::kDispelled)) {
                            all.emplace_back(effect.get(), effect->elapsedSeconds);
                        }
                    }
                }
                return all;
            };
            const auto before = ages();
            if (before.empty()) {
                return;
            }
            a_actor.UpdateMagic(1.0F);
            bool isAged = false;
            std::vector<std::pair<float, float>> odd;
            for (const auto& [effect, age] : ages()) {
                const auto same = std::ranges::find(before, effect, &std::pair<const RE::ActiveEffect*, float>::first);
                if (same == before.end()) {
                    continue;
                }
                const float passed = age - same->second;
                isAged = isAged || std::abs(passed - 1.0F) < 0.05F;
                if (std::abs(passed - 1.0F) >= 0.05F && std::abs(passed) >= 0.001F) {
                    odd.emplace_back(same->second, age);
                }
            }
            if (isAged || !odd.empty()) {
                a_tally.check("Actor::UpdateMagic", odd.empty(), [&] {
                    return std::format("an effect of {:.2f} s is {:.2f} s old a second later", odd.front().first, odd.front().second);
                });
            }
        }

        // ------------------------------------------------------------------------------------ who else there is

        /**
         * A handle whose object is gone, put on the list of low actors: it has to be off it afterwards and every live one still there. Their order
         * changes when another handle was stale: the last one takes the place of one that goes.
         * An address that empties the list, or one that only looks, fails.
         */
        void judgeStaleHandles(Tally& a_tally, const RE::Actor& a_actor)
        {
            auto* lists = RE::ProcessLists::GetSingleton();
            const auto live = [&] {
                std::vector<std::uint32_t> all;
                for (const auto& handle : lists->lowActorHandles) {
                    if (handle && handle.get()) {
                        all.push_back(handle.native_handle());
                    }
                }
                std::ranges::sort(all);
                return all;
            };
            // the settler's own handle with the next number of its place: what a handle to an object before him looks like
            constexpr std::uint32_t AGE = 1U << 21;
            const RE::ActorHandle stale(RE::ActorHandle(const_cast<RE::Actor*>(&a_actor)).native_handle() ^ AGE);
            if (stale.get()) {
                return;
            }
            const auto before = live();
            lists->lowActorHandles.push_back(stale);
            lists->RemoveStaleHandles();
            const auto after = live();
            a_tally.check("ProcessLists::RemoveStaleHandles", before == after && lists->lowActorHandles.size() == after.size(), [&] {
                return std::format("{} live handles before; after it {} in a list of {}", before.size(), after.size(), lists->lowActorHandles.size());
            });
        }

        /**
         * The member of a faction among the game's unique people: the first by their records' order whose actor is in it, or nobody. Every
         * faction one of them is in is asked for, and as many that none of them is in.
         */
        void judgeFactionOwner(Tally& a_tally)
        {
            std::vector<RE::Actor*> people;
            for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (npc && npc->IsUnique()) {
                    if (auto* actor = RE::TESNPC::GetUniqueActor(npc)) {
                        people.push_back(actor);
                    }
                }
            }
            constexpr std::uint32_t EACH = 20;
            std::uint32_t owned = 0;
            std::uint32_t empty = 0;
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (!faction || (owned >= EACH && empty >= EACH)) {
                    continue;
                }
                const auto member = std::ranges::find_if(people, [&](const RE::Actor* a_person) {
                    return a_person->IsInFaction(faction);
                });
                auto& count = member != people.end() ? owned : empty;
                if (count++ < EACH) {
                    a_tally.pointer("Actor::FindActorOwner", RE::Actor::FindActorOwner(faction), member != people.end() ? *member : static_cast<RE::Actor*>(nullptr), [&] {
                        return std::format("for faction {:08X}", faction->GetFormID());
                    });
                }
            }
        }

        /**
         * The bone a point is nearest to, by a line straight up beside the settler that meets none of him: a node of his with the point moved to
         * its place, however far the point is.
         */
        void judgeClosestBone(Tally& a_tally, RE::Actor& a_actor)
        {
            const std::string binding = "Actor::GetClosestBone";
            const RE::NiPoint3 up(0.0F, 0.0F, 1.0F);
            const auto* root = a_actor.Get3D();
            const auto isUnderRoot = [root](const RE::NiAVObject* a_node) {
                for (; a_node; a_node = a_node->parent) {
                    if (a_node == root) {
                        return true;
                    }
                }
                return false;
            };
            for (const float distance : { 120.0F, 30000.0F }) {
                const RE::NiPoint3 beside = a_actor.data.location + RE::NiPoint3(distance, 0.0F, 70.0F);
                auto point = beside;
                const auto* closest = a_actor.GetClosestBone(point, up);
                a_tally.check(binding, closest && isUnderRoot(closest) && point.GetDistance(closest->world.translate) < 0.1F && point.GetDistance(beside) > 1.0F, [&] {
                    return std::format("the point {} beside him went to ({:.0f}, {:.0f}, {:.0f}), and the node {} his",
                        distance,
                        point.x,
                        point.y,
                        point.z,
                        isUnderRoot(closest) ? "is" : "isn't");
                });
            }
        }

        // ------------------------------------------------------------------------------------ packages

        /**
         * A package of the probe's own with nothing but a type, which is all this reads.
         */
        void judgePackages(Tally& a_tally)
        {
            // the types from combat on put another package aside, except getting up from a chair and one more; the everyday ones don't
            constexpr std::int8_t FIRST = 0x14;
            constexpr std::int8_t LAST = 0x26;
            constexpr std::array<std::int8_t, 2> NOT = { 0x1A, 0x1E };
            Blank<RE::TESPackage> package;
            for (std::int8_t type = 0; type < static_cast<std::int8_t>(RE::TESPackage::PROCEDURE_LIST_COUNT); ++type) {
                package->data.packType = type;
                const bool wanted = type >= FIRST && type <= LAST && std::ranges::find(NOT, type) == NOT.end();
                a_tally.answer("TESPackage::IsInterruptPackage", package->IsInterruptPackage(), wanted, [&] {
                    return std::format("type {}", type);
                });
            }
        }

        // ------------------------------------------------------------------------------------ the scene

        struct SettlerRun
        {
            Phase phase;
            RE::ObjectRefHandle handle;
        };

        Step settler(Context& ctx)
        {
            auto& run = ctx.state<SettlerRun>();
            if (run.phase.at == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? run.phase.to(ctx, 1) : Step::fail("no settler was placed");
            }
            const auto end = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto actor = loadedActor(run.handle);
            // his graph is up a moment after his 3D
            if (!actor || !actor->currentProcess->high || run.phase.waited(ctx) < 60) {
                return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
            }
            Tally tally;
            judgeGraphBools(tally, *actor);
            judgeAim(tally, *actor);
            judgeState(tally, *actor);
            judgeMovement(tally, *actor, ctx);
            judgeKeywords(tally, *actor);
            judgeProcess(tally, *actor);
            judgeShield(tally, *actor);
            judgeRunning(tally, *actor);
            judgeRun(tally, *actor);
            judgeInfos(tally, *actor);
            judgeMagic(tally, *actor);
            judgeStaleHandles(tally, *actor);
            judgeClosestBone(tally, *actor);
            judgeFactionOwner(tally);
            judgePackages(tally);
            return end(tally.result(ctx));
        }

        REBENCH_PROBE("R38", "settler-answers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "a settler of the probe's own: graph variables, state bits, keywords and process data set and asked for in one frame, each with both answers",
            },
            [](Context& ctx) -> Step {
                return settler(ctx);
            });
    }
}
