// The scenes of plans/scenes.txt: set-up steps that have the engine do what no other probe has it do, or that make objects
// no other session has, and leave the scene standing for the probes after them. They prove nothing themselves.

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/game/GameUtils.h"
#include "core/game/Placing.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probe/Registry.h"
#include "core/probes/DCommon.h"
#include "core/probes/R32_common.h"
#include "core/probes/SetUpSteps.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::set_up
{
    namespace
    {
        using namespace f4cf;

        constexpr RE::TESFormID BOBBY_PIN = 0xA;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr RE::TESFormID STIMPAK = 0x23736;

        // how long a placed object may take to get its 3D and an actor its process, and a menu to open
        constexpr std::uint32_t LOAD_FRAMES = 600;
        constexpr std::uint32_t OPEN_FRAMES = 600;
        constexpr std::uint32_t OPEN_SETTLING = 90;
        constexpr std::uint32_t SCENE_FRAMES = 3000;

        // the menus the scenes open that a message closes; the fader's goes by fading in
        constexpr std::array SCENE_MENUS{ "CookingMenu", "RobotModMenu", "BookMenu", "ContainerMenu" };

        // ------------------------------------------------------------------------------------- what the scenes leave behind

        struct Made
        {
            RE::ObjectRefHandle handle;
            RE::TESFormID id = 0;
        };

        /**
         * What outlives the step that made it: a scene stands until the next one, or setup/clear, takes it down.
         */
        struct Standing
        {
            std::vector<Made> made;
            bool isFaded = false;
            bool isGodModeOurs = false;
            std::int32_t pinsGiven = 0;
        };

        Standing& standing()
        {
            static Standing s_standing;
            return s_standing;
        }

        /**
         * The reference a scene made, null once the game has deleted it: it gives handles and form IDs out again, so both must
         * still belong together.
         */
        RE::NiPointer<RE::TESObjectREFR> find(const Made& a_made)
        {
            auto reference = a_made.handle ? a_made.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            return reference && reference->GetFormID() == a_made.id && !reference->IsDeleted() ? reference : nullptr;
        }

        /**
         * A place in front of the player: a_ahead units along its heading and a_side to its right.
         */
        RE::NiPoint3 inFront(const float a_ahead, const float a_side = 0.0F, const float a_up = 0.0F)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            position.z += a_up;
            return position;
        }

        /**
         * Places an object that faces the player, and keeps it for clear(). False when the game placed none.
         */
        bool place(Context& ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
        {
            const auto handle = game::placeInWorld(a_object, a_position, RE::PlayerCharacter::GetSingleton()->data.angle.z + std::numbers::pi_v<float>);
            const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return false;
            }
            auto& made = standing().made;
            made.push_back({ handle, reference->GetFormID() });
            ctx.note(std::format("placed {}", made.size()), std::format("{:08X} of {:08X}", reference->GetFormID(), a_object.GetFormID()));
            return true;
        }

        RE::NiPointer<RE::TESObjectREFR> placed(const std::size_t a_index)
        {
            const auto& made = standing().made;
            return a_index < made.size() ? find(made[a_index]) : nullptr;
        }

        /**
         * An actor a scene made, null until it has its 3D and is in high process.
         */
        RE::Actor* readyActor(const std::size_t a_index)
        {
            const auto reference = placed(a_index);
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            return actor && actor->Get3D() && actor->currentProcess && actor->currentProcess->high ? actor : nullptr;
        }

        /**
         * Has the player in god mode while a scene stands that may turn on it; clear() ends it, but not the user's own.
         */
        void protectPlayer()
        {
            if (!RE::PlayerCharacter::GetSingleton()->IsGodMode()) {
                RE::PlayerCharacter::SetGodMode(true);
                standing().isGodModeOurs = true;
            }
        }

        /**
         * Takes the standing scene down, once its menus have closed: the picture and the god mode back, the pins the player got
         * gone, and what the scene placed deleted. True once nothing is left. It deletes only what standing() has.
         */
        bool clear(Context& ctx)
        {
            constexpr std::uint32_t ASK_FRAMES = 60;
            auto& scene = standing();
            if (scene.isFaded) {
                RE::Console::ExecuteCommand("cgf \"Game.FadeOutGame\" false true 0.0 0.3");
                scene.isFaded = false;
            }
            bool isClosed = true;
            for (const auto* menu : SCENE_MENUS) {
                if (isMenuOpen(menu)) {
                    isClosed = false;
                    if (ctx.frame() % ASK_FRAMES == 0) {
                        queueMenu(menu, RE::UI_MESSAGE_TYPE::kHide);
                    }
                }
            }
            // the robot bench's menu lets go of its bot some frames after it closed
            if (!isClosed || RE::BuildABot::QEnabled()) {
                return false;
            }
            if (scene.isGodModeOurs) {
                RE::PlayerCharacter::SetGodMode(false);
                scene.isGodModeOurs = false;
            }
            if (scene.pinsGiven > 0) {
                RE::Console::ExecuteCommand(std::format("player.removeitem {:X} {}", BOBBY_PIN, scene.pinsGiven).c_str());
                scene.pinsGiven = 0;
            }
            for (const auto& made : scene.made) {
                const auto reference = find(made);
                if (!reference) {
                    continue;
                }
                if (auto* actor = reference->As<RE::Actor>(); actor && actor->GetCombatGroup()) {
                    actor->StopCombat();
                }
                // the context of the step that made it is gone: standing() is what says that a scene did
                ctx.ownRef(made.id);
                ctx.destroyRef(made.id, [&] {
                    game::deleteReference(*reference);
                });
            }
            scene.made.clear();
            return true;
        }

        // ------------------------------------------------------------------------------------------------ the scenes' steps

        /**
         * Where a scene is: 0 while the one before it is taken down, then numbers of its own.
         */
        struct Scene
        {
            int phase = 0;
            std::uint32_t since = 0;
            std::uint32_t count = 0;

            [[nodiscard]] std::uint32_t waited(const Context& ctx) const
            {
                return ctx.frame() - since;
            }

            Step to(const Context& ctx, const int a_phase)
            {
                phase = a_phase;
                since = ctx.frame();
                return Step::next();
            }

            /**
             * Waits in this phase for a_limit frames at most.
             */
            [[nodiscard]] Step wait(const Context& ctx, const std::uint32_t a_limit, std::string a_missing) const
            {
                return waited(ctx) < a_limit ? Step::next() : Step::fail(std::move(a_missing));
            }

            /**
             * Passes once a menu is open and has had time to settle, and leaves it open.
             */
            [[nodiscard]] Step open(const Context& ctx, const char* a_menu) const
            {
                if (isMenuOpen(a_menu) && waited(ctx) >= OPEN_SETTLING) {
                    return Step::pass(std::format("{} is open", a_menu));
                }
                return wait(ctx, OPEN_FRAMES, std::format("{} didn't open", a_menu));
            }
        };

        /**
         * The first of the game's forms of a class that a_isWanted takes, null without one.
         */
        template <class T, class F>
        T* firstForm(F&& a_isWanted)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                if (form && a_isWanted(*form)) {
                    return form;
                }
            }
            return nullptr;
        }

        /**
         * A chemistry bench and its menu, a CookingMenu.
         */
        Step cooking(Context& ctx)
        {
            auto& run = ctx.state<Scene>();
            switch (run.phase) {
            case 0: {
                if (!clear(ctx)) {
                    return Step::next();
                }
                auto* bench = firstForm<RE::TESFurniture>([](const RE::TESFurniture& a_form) {
                    return a_form.wbData.type == RE::WorkbenchData::Type::kAlchemy;
                });
                return bench && place(ctx, *bench, inFront(200.0F)) ? run.to(ctx, 1) : Step::fail("no chemistry bench was placed");
            }
            case 1:
                if (const auto bench = placed(0); bench && bench->Get3D()) {
                    RE::UIUtils::ShowCraftingMenu(bench.get());
                    return run.to(ctx, 2);
                }
                return run.wait(ctx, LOAD_FRAMES, "the bench has no 3D");
            default:
                return run.open(ctx, "CookingMenu");
            }
        }

        /**
         * Automatron's robot bench, a bot at it, and the bench's menu, a RobotModMenu.
         */
        Step robot(Context& ctx)
        {
            constexpr const char* PLUGIN = "DLCRobot.esm";
            constexpr RE::TESFormID ROBOT_BENCH = 0x001F16;
            constexpr RE::TESFormID WORKBENCH_BOT = 0x011079;
            auto& run = ctx.state<Scene>();
            switch (run.phase) {
            case 0: {
                if (!clear(ctx)) {
                    return Step::next();
                }
                auto* handler = RE::TESDataHandler::GetSingleton();
                auto* bench = handler->LookupForm<RE::TESFurniture>(ROBOT_BENCH, PLUGIN);
                auto* bot = handler->LookupForm<RE::TESNPC>(WORKBENCH_BOT, PLUGIN);
                const bool isPlaced = bench && bot && place(ctx, *bench, inFront(250.0F)) && place(ctx, *bot, inFront(250.0F));
                return isPlaced ? run.to(ctx, 1) : Step::fail("the robot bench or its bot wasn't placed");
            }
            case 1: {
                const auto bench = placed(0);
                auto* bot = readyActor(1);
                if (!bench || !bench->Get3D() || !bot) {
                    return run.wait(ctx, LOAD_FRAMES, "the bench or the bot has no 3D");
                }
                // the menu takes the memory
                auto* params = new (RE::malloc(sizeof(RE::WorkbenchMenuBase::InitParams))) RE::WorkbenchMenuBase::InitParams();
                params->workbenchFurniture = standing().made[0].handle;
                params->actor.reset(bot);
                params->botCompanion = true;
                RE::BSUIMessageData::SendUIPtrMessage("RobotModMenu", RE::UI_MESSAGE_TYPE::kShow, params);
                return run.to(ctx, 2);
            }
            default:
                return run.open(ctx, "RobotModMenu");
            }
        }

        /**
         * A book and its menu, a BookMenu.
         */
        Step book(Context& ctx)
        {
            auto& run = ctx.state<Scene>();
            switch (run.phase) {
            case 0: {
                if (!clear(ctx)) {
                    return Step::next();
                }
                auto* form = firstForm<RE::TESObjectBOOK>([](RE::TESObjectBOOK& a_form) {
                    return a_form.GetModel() && *a_form.GetModel();
                });
                return form && place(ctx, *form, inFront(100.0F, 0.0F, 60.0F)) ? run.to(ctx, 1) : Step::fail("no book was placed");
            }
            case 1: {
                const auto reference = placed(0);
                const auto* shape = reference ? reference->Get3D() : nullptr;
                if (!shape) {
                    return run.wait(ctx, LOAD_FRAMES, "the book has no 3D");
                }
                const auto& at = shape->world;
                RE::BSStringT<char> text;
                text.Set("RE Bench", 0);
                RE::BookMenu::OpenBookMenu(text, nullptr, reference.get(), reference->GetObjectReference()->As<RE::TESObjectBOOK>(), at.translate, at.rotate, at.scale, true);
                return run.to(ctx, 2);
            }
            default:
                return run.open(ctx, "BookMenu");
            }
        }

        /**
         * The picture faded out by the game's own Papyrus function, and with it the FaderMenu.
         */
        Step fader(Context& ctx)
        {
            auto& run = ctx.state<Scene>();
            if (run.phase == 0) {
                if (!clear(ctx)) {
                    return Step::next();
                }
                RE::Console::ExecuteCommand("cgf \"Game.FadeOutGame\" true true 0.0 0.3 true");
                standing().isFaded = true;
                return run.to(ctx, 1);
            }
            return run.open(ctx, "FaderMenu");
        }

        /**
         * The settler of a scene that has one alone, placed once the scene before it is down. Null while he isn't ready, and
         * a_step is then what the scene answers.
         */
        RE::Actor* settlerOf(Context& ctx, Scene& a_run, Step& a_step)
        {
            a_step = Step::next();
            if (a_run.phase == 0) {
                if (clear(ctx)) {
                    auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                    a_step = base && place(ctx, *base, inFront(200.0F)) ? a_run.to(ctx, 1) : Step::fail("no settler was placed");
                }
                return nullptr;
            }
            auto* actor = readyActor(0);
            if (!actor) {
                a_step = a_run.phase == 1 ? a_run.wait(ctx, LOAD_FRAMES, "the settler has no 3D or isn't in high process") : Step::fail("the settler is gone");
            }
            return actor;
        }

        /**
         * Calls the a_index-th of the natives that papyrus() goes through. False when the VM didn't take it.
         */
        bool callNative(Context& ctx, RE::Actor& a_actor, const std::uint32_t a_index)
        {
            constexpr std::int32_t PINS = 5;
            RE::Actor* noActor = nullptr;
            RE::TESObjectREFR* noReference = nullptr;
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            switch (a_index) {
            case 0:
                return game::callPapyrusMethod(&a_actor, "IsPlayerTeammate");
            case 1:
                return game::callPapyrusMethod(&a_actor, "IsHostileToActor", static_cast<RE::Actor*>(RE::PlayerCharacter::GetSingleton()));
            case 2:
                return game::callPapyrusMethod(&a_actor, "EvaluatePackage", false);
            case 3: {
                RE::TESTopic* topic = nullptr;
                r32_common::forEachForm<RE::TESTopic>([&](RE::TESTopic& a_topic) {
                    topic = !topic || a_topic.GetFormID() < topic->GetFormID() ? &a_topic : topic;
                });
                ctx.note("topic", topic ? std::format("{:08X}", topic->GetFormID()) : "none");
                return topic && game::callPapyrusMethod(&a_actor, "Say", topic, noActor, false, noReference);
            }
            case 4: {
                auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionIdleStop);
                return action && game::callPapyrusMethod(&a_actor, "PlayIdleAction", action, noReference);
            }
            case 5:
                a_actor.AddObjectToContainer(pin, nullptr, PINS, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                a_actor.AddObjectToContainer(gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                return game::callPapyrusMethod(&a_actor, "RemoveItem", pin, PINS, true, noReference);
            case 6:
                return game::callPapyrusMethod(&a_actor, "EquipItem", gun, false, true);
            case 7:
                // no Papyrus: the engine calls what follows a change of the fatigue
                a_actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *RE::ActorValue::GetSingleton()->fatigue, -5.0F);
                return true;
            case 8:
                return game::callPapyrusMethod(&a_actor, "SendAssaultAlarm");
            default:
                return game::callPapyrusMethod(&a_actor, "StopCombatAlarm");
            }
        }

        /**
         * Natives of Papyrus that no script calls while the bench looks, called on a settler through the VM, one each half
         * second: the VM packs the arguments, so the watches see calls as a script makes them. The alarm comes last.
         */
        Step papyrus(Context& ctx)
        {
            constexpr std::uint32_t CALLS = 10;
            constexpr std::uint32_t CALL_FRAMES = 30;
            auto& run = ctx.state<Scene>();
            Step step;
            auto* actor = settlerOf(ctx, run, step);
            if (!actor) {
                return step;
            }
            if (run.phase == 1) {
                protectPlayer();
                return run.to(ctx, 2);
            }
            if (run.waited(ctx) < CALL_FRAMES) {
                return Step::next();
            }
            if (run.count == CALLS) {
                return Step::pass(std::format("{} calls", CALLS));
            }
            run.since = ctx.frame();
            const auto index = run.count++;
            return callNative(ctx, *actor, index) ? Step::next() : Step::fail(std::format("the VM didn't take call {}", index));
        }

        /**
         * What the engine's condition function of that name answers, NaN when it has none.
         */
        float askCondition(const std::string_view a_name, RE::TESObjectREFR* a_subject, void* a_first, void* a_second)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && a_name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = a_subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, a_first, a_second, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * A settler sees the player steal: a pin that is his and then his faction's, each with a warning allowed, then without
         * one, and last a pin of his faction's picked up from the ground. The crimes stay in the game's list.
         */
        Step crime(Context& ctx)
        {
            constexpr std::uint32_t SEEING_FRAMES = 180;
            constexpr std::uint32_t BETWEEN_FRAMES = 60;
            auto& run = ctx.state<Scene>();
            Step step;
            auto* actor = settlerOf(ctx, run, step);
            if (!actor) {
                return step;
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            auto* owner = actor->GetNPC();
            RE::TESFaction* faction = owner->factions.empty() ? nullptr : owner->factions.front().faction;
            if (run.phase == 1) {
                protectPlayer();
                actor->ForceDetect(player, true, 60.0F);
                const bool arePlaced = place(ctx, *pin, inFront(80.0F, 0.0F, 20.0F)) && place(ctx, *pin, inFront(80.0F, 20.0F, 20.0F));
                return arePlaced ? run.to(ctx, 2) : Step::fail("the pins weren't placed");
            }
            if (run.waited(ctx) < (run.phase == 2 ? SEEING_FRAMES : BETWEEN_FRAMES)) {
                return Step::next();
            }
            const auto steal = [&](RE::TESForm* a_owner, const bool a_allowsWarning) {
                if (const auto reference = placed(1); reference && a_owner) {
                    RE::BGSObjectInstance instance{ pin, nullptr };
                    reference->SetOwner(a_owner);
                    player->StealAlarm(reference.get(), &instance, 1, 1, a_owner, a_allowsWarning);
                }
            };
            switch (run.phase) {
            case 2:
                steal(owner, true);
                return run.to(ctx, 3);
            case 3:
                steal(faction, true);
                return run.to(ctx, 4);
            case 4:
                steal(owner, false);
                return run.to(ctx, 5);
            case 5: {
                auto* theft = reinterpret_cast<void*>(static_cast<std::uintptr_t>(RE::PackageNS::CRIME_TYPE::kSteal));
                ctx.note("GetCrime", std::format("{}", askCondition("GetCrime", player, actor, theft)));
                ctx.note("faction", faction ? std::format("{:08X}", faction->GetFormID()) : "none");
                if (const auto reference = placed(2); reference && faction) {
                    reference->SetOwner(faction);
                    player->PickUpObject(reference.get(), 1, false);
                    ++standing().pinsGiven;
                }
                return run.to(ctx, 6);
            }
            default:
                return Step::pass(faction ? "stolen from the settler and from his faction" : "stolen from the settler, who has no faction");
            }
        }

        /**
         * The container menu open to pick a settler's pocket, the chance for his first item worked out and one of it taken. He
         * may notice and turn on the player.
         */
        Step pickpocket(Context& ctx)
        {
            constexpr std::uint32_t GIVING_FRAMES = 30;
            constexpr std::uint32_t TAKING_FRAMES = 120;
            constexpr std::int32_t PINS = 5;
            auto& run = ctx.state<Scene>();
            Step step;
            auto* actor = settlerOf(ctx, run, step);
            if (!actor) {
                return step;
            }
            switch (run.phase) {
            case 1:
                protectPlayer();
                actor->AddObjectToContainer(RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN), nullptr, PINS, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                return run.to(ctx, 2);
            case 2:
                if (run.waited(ctx) < GIVING_FRAMES) {
                    return Step::next();
                }
                RE::ContainerMenu::OpenContainerMenu(*actor, RE::ContainerMenuMode::kPickpocket, false);
                return run.to(ctx, 3);
            case 3: {
                const auto menu = isMenuOpen("ContainerMenu") ? RE::UI::GetSingleton()->GetMenu<RE::ContainerMenu>() : nullptr;
                if (!menu || run.waited(ctx) < OPEN_SETTLING) {
                    return run.wait(ctx, OPEN_FRAMES, "ContainerMenu didn't open");
                }
                if (menu->containerInv.stackedEntries.empty()) {
                    return Step::fail("the menu lists none of the settler's items");
                }
                menu->UpdateItemPickpocketInfo(0, true, 1);
                menu->DoItemTransfer(0, 1, true);
                return run.to(ctx, 4);
            }
            default:
                return run.waited(ctx) < TAKING_FRAMES ? Step::next() : Step::pass("one item asked for");
            }
        }

        /**
         * Two dead settlers lose arms and legs one after the other, the first by cuts and the second by explosions. No head: a
         * race has a stump of its own for it, and the game cuts nothing.
         */
        Step gore(Context& ctx)
        {
            using LIMB = RE::BGSBodyPartDefs::LIMB_ENUM;
            constexpr std::uint32_t SETTLING_FRAMES = 60;
            constexpr std::uint32_t LIMB_FRAMES = 45;
            constexpr std::array LIMBS{ LIMB::kLeftArm1, LIMB::kRightLeg1, LIMB::kRightArm2, LIMB::kLeftLeg2 };
            constexpr std::uint32_t CORPSES = 2;
            auto& run = ctx.state<Scene>();
            if (run.phase == 0) {
                if (!clear(ctx)) {
                    return Step::next();
                }
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                const bool arePlaced = base && place(ctx, *base, inFront(250.0F, -80.0F)) && place(ctx, *base, inFront(250.0F, 80.0F));
                return arePlaced ? run.to(ctx, 1) : Step::fail("the settlers weren't placed");
            }
            if (run.phase == 1) {
                if (!readyActor(0) || !readyActor(1)) {
                    return run.wait(ctx, LOAD_FRAMES, "a settler has no 3D or isn't in high process");
                }
                return run.waited(ctx) < SETTLING_FRAMES ? Step::next() : run.to(ctx, 2);
            }
            if (run.waited(ctx) < LIMB_FRAMES) {
                return Step::next();
            }
            if (run.count == LIMBS.size() * CORPSES) {
                return Step::pass(std::format("{} limbs", run.count));
            }
            run.since = ctx.frame();
            const auto index = run.count++;
            const auto limb = LIMBS[index / CORPSES];
            const bool isExploded = index % CORPSES == 1;
            const auto reference = placed(index % CORPSES);
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->Get3D()) {
                return Step::fail("a corpse is gone");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!actor->IsDead(false)) {
                RE::ScopedHitData fatal;
                fatal->InitializeHitData(player, actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
                fatal->healthDamage = 1.0e6F;
                actor->DoHitMe(*fatal);
            }
            RE::ScopedHitData hit;
            hit->InitializeHitData(player, actor, { gun, nullptr }, RE::BGSEquipIndex{ 0 }, false);
            hit->damageLimb = limb;
            hit->flags.set(RE::HitData::Flag::kFatal);
            actor->DismemberLimbs(*hit, RE::BGSObjectInstance(gun, nullptr), RE::BGSBodyPartDefs::CAUSE_OF_DEATH::kCauseOfDeathGun, false, !isExploded, isExploded);
            const auto gone = askCondition("IsLimbGone", actor, reinterpret_cast<void*>(static_cast<std::uintptr_t>(limb)), nullptr);
            ctx.note(std::format("limb {} of {:08X}", std::to_underlying(limb), actor->GetFormID()), std::format("{}, gone {}", isExploded ? "exploded" : "cut", gone));
            return Step::next();
        }

        /**
         * The first weapon of a type that anyone can use in a fight, null without one.
         */
        RE::TESObjectWEAP* firstWeapon(const RE::WEAPON_TYPE a_type)
        {
            using FLAGS = RE::WEAPON_FLAGS;
            return firstForm<RE::TESObjectWEAP>([&](RE::TESObjectWEAP& a_form) {
                const auto& data = a_form.weaponData;
                return data.type.get() == a_type && a_form.GetModel() && *a_form.GetModel() &&
                       !data.flags.any(FLAGS::kPlayerOnly, FLAGS::kNotPlayable, FLAGS::kEmbeddedWeapon, FLAGS::kNotUsedInNormalCombat);
            });
        }

        /**
         * Arms the fight's people, of a_side to a side: one of each side with a blade, the others with guns, and grenades and
         * stimpaks for everyone. They get health for a long fight.
         */
        void arm(Context& ctx, const std::vector<RE::Actor*>& a_fighters, const std::size_t a_side)
        {
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            auto* blade = firstWeapon(RE::WEAPON_TYPE::kOneHandSword);
            auto* grenade = firstWeapon(RE::WEAPON_TYPE::kGrenade);
            auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK);
            for (std::size_t i = 0; i < a_fighters.size(); ++i) {
                const auto give = [&](RE::TESBoundObject* a_object, const std::int32_t a_count) {
                    if (a_object) {
                        a_fighters[i]->AddObjectToContainer(a_object, nullptr, a_count, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                    }
                };
                if (i % a_side == 0 && blade) {
                    give(blade, 1);
                } else {
                    give(gun, 1);
                    give(gun->weaponData.ammo, 200);
                }
                give(grenade, 5);
                give(stimpak, 5);
                d_common::toughen(*a_fighters[i]);
            }
            ctx.note("blade", blade ? std::format("{:08X}", blade->GetFormID()) : "none");
            ctx.note("grenade", grenade ? std::format("{:08X}", grenade->GetFormID()) : "none");
        }

        /**
         * Three raiders against three settlers: they shoot, throw, look for cover and lose sight of each other for as long as
         * the scene stands, with the player in god mode beside them.
         */
        Step fight(Context& ctx)
        {
            constexpr std::size_t SIDE = 3;
            constexpr std::uint32_t AGAIN_FRAMES = 60;
            constexpr std::uint32_t FIGHTING_FRAMES = 180;
            constexpr std::uint32_t BEGIN_FRAMES = 1200;
            auto& run = ctx.state<Scene>();
            if (run.phase == 0) {
                if (!clear(ctx)) {
                    return Step::next();
                }
                auto* raider = RE::TESForm::GetFormByID<RE::TESNPC>(d_common::RAIDER);
                auto* settler = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                for (std::size_t i = 0; i < SIDE * 2; ++i) {
                    auto* base = i < SIDE ? raider : settler;
                    if (!base || !place(ctx, *base, inFront(300.0F + static_cast<float>(i % SIDE) * 100.0F, i < SIDE ? -500.0F : 500.0F))) {
                        return Step::fail("a fighter wasn't placed");
                    }
                }
                protectPlayer();
                return run.to(ctx, 1);
            }
            std::vector<RE::Actor*> fighters;
            for (std::size_t i = 0; i < SIDE * 2; ++i) {
                if (auto* fighter = readyActor(i)) {
                    fighters.push_back(fighter);
                }
            }
            if (fighters.size() < SIDE * 2) {
                return run.phase == 1 ? run.wait(ctx, LOAD_FRAMES, "a fighter has no 3D or isn't in high process") : Step::fail("a fighter is gone");
            }
            if (run.phase == 1) {
                arm(ctx, fighters, SIDE);
                return run.to(ctx, 2);
            }
            std::size_t fighting = 0;
            for (std::size_t i = 0; i < fighters.size(); ++i) {
                auto* target = fighters[(i + SIDE) % fighters.size()];
                if (fighters[i]->GetCombatGroup()) {
                    ++fighting;
                } else if (ctx.frame() % AGAIN_FRAMES == 0 && !fighters[i]->IsDead(false) && !target->IsDead(false)) {
                    fighters[i]->ForceDetect(target, true, 30.0F);
                    fighters[i]->StartCombat(target);
                }
            }
            run.count = fighting >= 2 ? run.count + 1 : 0;
            return run.count < FIGHTING_FRAMES ? run.wait(ctx, BEGIN_FRAMES, "the fight didn't begin") : Step::pass(std::format("{} in combat", fighting));
        }

        // -------------------------------------------------------------------------------------------------------- the town

        bool isInDiamondCity()
        {
            constexpr RE::TESFormID DIAMOND_CITY = 0xF94;
            const auto* player = game::getLoadedPlayer();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            return cell && !cell->IsInterior() && cell->worldSpace && cell->worldSpace->GetFormID() == DIAMOND_CITY;
        }

        /**
         * Brings the player to Diamond City. With a mod that puts exterior cells into the map of editor IDs, that map can hold
         * the cell after the engine freed it, and `coc` would load it: then the step fails before it asks.
         */
        Step toDiamondCity(Context& ctx)
        {
            if (!isInDiamondCity()) {
                const auto* form = RE::TESForm::GetFormByEditorID("DiamondCityOrigin");
                const auto rtti = form ? re::rttiName(form) : std::nullopt;
                if (form && (!rtti || rtti->name != "TESObjectCELL")) {
                    return Step::fail("the map of editor IDs has DiamondCityOrigin as a freed cell");
                }
            }
            return travel(ctx, isInDiamondCity, [] {
                return std::string("coc DiamondCityOrigin");
            });
        }

        /**
         * The nearest door of the loaded cells that leads elsewhere and isn't locked, null without one.
         */
        RE::NiPointer<RE::TESObjectREFR> nearestLoadDoor(const RE::NiPoint3& a_from)
        {
            RE::NiPointer<RE::TESObjectREFR> nearest;
            float distance = 0.0F;
            RE::TES::GetSingleton()->ForEachReference([&](RE::TESObjectREFR* a_reference) {
                const auto* base = a_reference ? a_reference->GetObjectReference() : nullptr;
                if (base && base->Is(RE::ENUM_FORM_ID::kDOOR) && a_reference->Get3D() && !a_reference->IsDisabled() && a_reference->extraList) {
                    const auto* teleport = a_reference->extraList->GetByType<RE::ExtraTeleport>();
                    const auto* lock = a_reference->GetLock();
                    const bool isLocked = lock && (lock->flags & std::to_underlying(RE::REFR_LOCK::Flags::kLocked)) != 0;
                    const float away = a_reference->data.location.GetDistance(a_from);
                    if (teleport && teleport->teleportData && teleport->teleportData->linkedDoor && !isLocked && (!nearest || away < distance)) {
                        distance = away;
                        nearest.reset(a_reference);
                    }
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return nearest;
        }

        struct DoorRun
        {
            int asked = 0;
            std::uint32_t askedAt = 0;
            std::uint32_t settled = 0;
            RE::TESFormID fromCell = 0;
            const RE::TESWorldSpace* fromWorld = nullptr;
        };

        /**
         * Has the player open a door that leads elsewhere, as an activation does, and waits until the place behind it is
         * loaded. Asked twice at most.
         */
        Step goThroughDoor(Context& ctx)
        {
            constexpr int ASKS = 2;
            constexpr std::uint32_t DOOR_FRAMES = 900;
            constexpr std::uint32_t THERE_FRAMES = 300;
            auto& run = ctx.state<DoorRun>();
            auto* player = game::getLoadedPlayer();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            if (isMenuOpen("LoadingMenu") || !cell) {
                run.settled = 0;
                run.askedAt = ctx.frame();
                return Step::next();
            }
            const auto* world = cell->IsInterior() ? nullptr : cell->worldSpace;
            if (run.asked > 0 && (world != run.fromWorld || !world && cell->GetFormID() != run.fromCell)) {
                return ++run.settled < THERE_FRAMES ? Step::next() : Step::pass(std::format("in {:08X}", cell->GetFormID()));
            }
            if (run.asked > 0 && ctx.frame() - run.askedAt < DOOR_FRAMES) {
                return Step::next();
            }
            const auto door = nearestLoadDoor(player->data.location);
            if (!door || run.asked == ASKS) {
                return Step::fail(door ? "the door led nowhere" : "no unlocked door that leads elsewhere is loaded");
            }
            run.fromCell = cell->GetFormID();
            run.fromWorld = world;
            run.askedAt = ctx.frame();
            const bool isTaken = door->ActivateRef(player, nullptr, 1, false, false, false);
            ctx.note(std::format("door {}", ++run.asked), std::format("{:08X}, {}", door->GetFormID(), isTaken ? "activated" : "refused"));
            return Step::next();
        }

        Step clearScene(Context& ctx)
        {
            constexpr std::uint32_t AFTER_FRAMES = 30;
            auto& run = ctx.state<Scene>();
            if (run.phase == 0) {
                return clear(ctx) ? run.to(ctx, 1) : Step::next();
            }
            return run.waited(ctx) < AFTER_FRAMES ? Step::next() : Step::pass();
        }
    }

    REBENCH_PROBE("setup", "clear", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "takes the scene before it down: its menus closed, its actors and objects deleted, god mode and the picture back. Every scene begins with it",
        },
        clearScene);

    REBENCH_PROBE("setup", "scene-cooking", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "a chemistry bench of its own with CookingMenu open",
        },
        cooking);

    REBENCH_PROBE("setup", "scene-robot", Safety::Mutating,
        {
            .needs = { "world", "plugin:DLCRobot.esm" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "Automatron's robot bench and a bot of its own with RobotModMenu open",
        },
        robot);

    REBENCH_PROBE("setup", "scene-book", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "a book of its own with BookMenu open",
        },
        book);

    REBENCH_PROBE("setup", "scene-fader", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "the picture faded out, with FaderMenu open",
        },
        fader);

    REBENCH_PROBE("setup", "scene-papyrus", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "natives of Papyrus called on a settler of its own through the VM: a topic said, an action played, an item removed, one equipped, an assault reported",
        },
        papyrus);

    REBENCH_PROBE("setup", "scene-crime", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "pins stolen in sight of a settler of its own, with a warning and without, and one of his faction's picked up. The crimes stay in the game's list",
        },
        crime);

    REBENCH_PROBE("setup", "scene-pickpocket", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "ContainerMenu open on a settler of its own to pick his pocket, and one item taken",
        },
        pickpocket);

    REBENCH_PROBE("setup", "scene-gore", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "two dead settlers of its own that lost arms and legs, one by cuts and one by explosions",
        },
        gore);

    REBENCH_PROBE("setup", "scene-fight", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = SCENE_FRAMES,
            .setUp = true,
            .description = "three raiders and three settlers of its own in a fight that goes on, with guns, a blade, grenades and stimpaks",
        },
        fight);

    REBENCH_PROBE("setup", "diamond-city", Safety::Mutating,
        {
            .frameBudget = TRAVEL_FRAMES,
            .setUp = true,
            .description = "the player in Diamond City, among people with packages of their own",
        },
        toDiamondCity);

    REBENCH_PROBE("setup", "load-door", Safety::Mutating,
        {
            .needs = { "world" },
            .frameBudget = TRAVEL_FRAMES,
            .setUp = true,
            .description = "the player in another place, through the nearest unlocked door that leads to one",
        },
        goThroughDoor);
}
