// Slice S17b: libxse's last rows. Each probe checks what it calls through something else: the game's own tables and
// names, RTTI, the counter or event the call leaves, the menu it opens.

#include <bit>
#include <cmath>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * The class RTTI gives an object, or "?" when there is none.
         */
        std::string className(const void* a_object)
        {
            const auto rtti = re::rttiName(a_object);
            return rtti ? rtti->name : "?";
        }

        /**
         * Takes the button a message box's button press gives; the probe closes the box itself.
         */
        class ButtonCallback final : public RE::IMessageBoxCallback
        {
        public:
            void operator()(std::uint8_t a_button) override
            {
                pressed = a_button;
            }

            std::int32_t pressed = -1;
        };
    }

    // MenuCursor::RegisterCursor adds a user of the cursor, UnregisterCursor takes it away: the game's count of users,
    // registeredCursors, goes up by one and back. 1.10.984's old ID was the helper RegisterCursor jumps to, which counts nothing.
    REBENCH_PROBE("S17b", "menu-cursor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "MenuCursor::RegisterCursor and UnregisterCursor move the game's count of the cursor's users up by one and back",
        },
        [](Context& ctx) -> Step {
            auto* cursor = RE::MenuCursor::GetSingleton();
            if (!cursor) {
                return Step::fail("no MenuCursor");
            }
            if (const auto name = className(cursor); name != "MenuCursor") {
                return Step::fail(std::format("the singleton is a {}", name));
            }
            const auto before = cursor->registeredCursors;
            cursor->RegisterCursor();
            const auto registered = cursor->registeredCursors;
            cursor->UnregisterCursor();
            const auto after = cursor->registeredCursors;
            ctx.note("users", std::format("{}, registered {}, unregistered {}", before, registered, after));
            if (registered != before + 1 || after != before) {
                return Step::fail("the count of the cursor's users didn't go up by one and back");
            }
            return Step::pass();
        });

    // BSInputEventQueue::AddCursorMoveEvent takes a free CursorMoveEvent of the queue's three (at B18, 1.11.x at 10B8)
    // and fills it: the probe finds it there by RTTI and its position, with the mouse as its device. On VR the device
    // is the function's fifth argument; without it the event's device is whatever the stack held.
    REBENCH_PROBE("S17b", "cursor-move-event", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSInputEventQueue::AddCursorMoveEvent queues a CursorMoveEvent with the probe's position, from the mouse",
        },
        [](Context& ctx) -> Step {
            constexpr std::int32_t X = 1234;
            constexpr std::int32_t Y = 567;
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            if (!queue) {
                return Step::fail("no input queue");
            }
            queue->AddCursorMoveEvent(0, X, Y);
            const auto* pool = reinterpret_cast<const std::byte*>(queue) + (REL::Module::IsAE() ? 0x10B8 : 0xB18);
            for (std::uint32_t i = 0; i < 3; ++i) {
                const auto* event = reinterpret_cast<const RE::CursorMoveEvent*>(pool + i * sizeof(RE::CursorMoveEvent));
                const auto name = className(event);
                ctx.note(std::format("slot {}", i),
                    std::format("{}, ({}, {}), device {}, time code {}", name, event->cursorPosX, event->cursorPosY, std::to_underlying(event->device.get()), event->timeCode));
                if (name != "CursorMoveEvent" || event->cursorPosX != X || event->cursorPosY != Y) {
                    continue;
                }
                if (event->device.get() != RE::INPUT_DEVICE::kMouse || event->deviceID != 0) {
                    return Step::fail("the queued event's device isn't the mouse's 0");
                }
                return Step::pass();
            }
            return Step::fail("no CursorMoveEvent of the queue holds the probe's position");
        });

    // MessageMenuManager::Create shows a box with the probe's text and two buttons. On 1.11.x its last argument is the
    // button the cancel key presses: the box keeps it at 68, and the game's own flag at 6C says there is one.
    REBENCH_PROBE("S17b", "message-box-create", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "MessageMenuManager::Create shows a box with the probe's text and two buttons, and on 1.11.x the cancel button; the probe closes it",
        },
        [](Context& ctx) -> Step {
            constexpr auto TEXT = "RE Bench: created message";
            struct State
            {
                std::uint32_t phase = 0;
                std::string wrong;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::MessageBoxMenu>();
            switch (state.phase) {
            case 0: {
                if (isOpen) {
                    return Step::fail("a message box is already open");
                }
                RE::BSTSmartPointer<RE::IMessageBoxCallback> callback{ new ButtonCallback() };
                RE::MessageMenuManager::GetSingleton()->Create("RE Bench", TEXT, callback.get(), RE::WARNING_TYPES::kDefault, "One", "Two", nullptr, nullptr, false, 1);
                state.phase = 1;
                return Step::next();
            }
            case 1: {
                if (!isOpen) {
                    return ctx.frame() < 300 ? Step::next() : Step::fail("the box didn't open");
                }
                const auto* message = ui->GetMenu<RE::MessageBoxMenu>()->GetCurrentMessage();
                if (!message || std::string_view(message->bodyText.c_str()) != TEXT || message->buttonText.size() != 2) {
                    state.wrong = "the box isn't the created one, with two buttons";
                } else {
                    const auto cancel = message->GetCancelButtonIndex();
                    const bool hasCancel = REL::Module::IsAE() && REL::RelocateMember<const bool>(message, 0x6C);
                    ctx.note("cancel button", std::format("{}, the game's flag {}", cancel, hasCancel));
                    if (REL::Module::IsAE() ? (cancel != 1 || !hasCancel) : cancel != -1) {
                        state.wrong = "the cancel button isn't the one given";
                    }
                }
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                state.phase = 2;
                return Step::next();
            }
            default:
                if (isOpen) {
                    return Step::next();
                }
                return state.wrong.empty() ? Step::pass() : Step::fail(state.wrong);
            }
        });

    // The default objects by GetDefaultObjectIndex: the game's own table names each entry, and the object the manager
    // holds there has the table's form type. 1.10.984 and later insert "Installed Content" at 230, as VR inserts its
    // Vive wand there, so every object from 230 on is one index later than 1.10.163's.
    REBENCH_PROBE("S17b", "default-objects", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BGSDefaultObjectManager's objects by GetDefaultObjectIndex: the game's table names each, and each has the table's form type",
        },
        [](Context& ctx) -> Step {
            using DO = RE::DEFAULT_OBJECT;
            struct Expected
            {
                DO object;
                std::string_view name;
                bool vr;
                bool ng; // 1.10.984 and later
                bool f4; // 1.10.163
            };
            static constexpr Expected EXPECTED[]{
                { DO::kHelpManualXBox, "Help Manual XBox", true, true, true },
                { DO::kKeywordTypeAmmo, "Keyword - Type Ammo", true, true, true },
                { DO::kKeywordTypeMisc, "Keyword - Type Misc", true, true, true },
                { DO::kClothesitemkeyword, "Clothes item keyword", true, true, true },
                { DO::kHelpManualVRViveWand, "Help Manual VR - Vive Wand", true, false, false },
                { DO::kTutorialSwimming, "Tutorial - Swimming", true, false, false },
                { DO::kInstalledContent, "Installed Content", false, true, false },
                { DO::kKeywordBypassDestroyedExplosionTest, "Keyword - Bypass Destroyed Explosion Test", false, true, false },
            };
            const auto table = RE::GetDefaultObjectData();
            const auto* manager = RE::BGSDefaultObjectManager::GetSingleton();
            ctx.note("count", std::to_string(table.size()));
            std::uint32_t checked = 0;
            for (const auto& expected : EXPECTED) {
                const bool has = REL::Module::IsVR() ? expected.vr : (REL::Module::IsNG() ? expected.ng : expected.f4);
                const auto index = RE::GetDefaultObjectIndex(expected.object);
                if (!has) {
                    if (index != -1) {
                        return Step::fail(std::format("{} has index {} on a runtime without it", expected.name, index));
                    }
                    continue;
                }
                if (index < 0 || static_cast<std::size_t>(index) >= table.size()) {
                    return Step::fail(std::format("{} has no index", expected.name));
                }
                const auto& entry = table[index];
                const std::string_view name = entry.name ? entry.name : "";
                const auto* form = manager->GetDefaultObject(expected.object);
                ctx.note(std::string(expected.name),
                    std::format("index {}, the table's {}, form {:08X} type {}", index, name, form ? form->GetFormID() : 0, form ? std::to_underlying(form->GetFormType()) : 0));
                if (name != expected.name) {
                    return Step::fail(std::format("index {} is the table's {}, not {}", index, name, expected.name));
                }
                if (form && form->GetFormType() != entry.type.get()) {
                    return Step::fail(std::format("{}'s object isn't of the table's form type", expected.name));
                }
                ++checked;
            }

            // Every enumerator: the object the manager holds has the form type the game's table gives its index, and
            // the init array holds only bools. One slot off, the types stop matching past 230, and an init array read
            // 0x10 early holds the bytes of the last two object pointers.
            if (table.size() != RE::GetDefaultObjectCount()) {
                return Step::fail("the table's size isn't GetDefaultObjectCount");
            }
            const auto* init = manager->GetObjectInitArray();
            std::uint32_t notBool = 0;
            for (std::size_t i = 0; i < table.size(); ++i) {
                if (std::bit_cast<std::uint8_t>(init[i]) > 1) {
                    ++notBool;
                }
            }
            std::uint32_t forms = 0;
            std::uint32_t formsFrom230 = 0;
            std::string wrong;
            const auto last = std::to_underlying(DO::kKeywordBypassDestroyedExplosionTest);
            for (std::underlying_type_t<DO> value = 0; value <= last; ++value) {
                const auto object = static_cast<DO>(value);
                const auto index = RE::GetDefaultObjectIndex(object);
                if (index < 0) {
                    continue;
                }
                const auto* form = manager->GetDefaultObject(object);
                if (!form) {
                    continue;
                }
                ++forms;
                if (index >= 230) {
                    ++formsFrom230;
                }
                if (form->GetFormType() != table[index].type.get() && wrong.empty()) {
                    wrong = std::format("{} (index {}, {}) holds a form of type {}, the table's is {}",
                        value,
                        index,
                        table[index].name ? table[index].name : "",
                        std::to_underlying(form->GetFormType()),
                        std::to_underlying(table[index].type.get()));
                }
            }
            ctx.note("all", std::format("{} objects set, {} from index 230 on; init entries that aren't bools: {}", forms, formsFrom230, notBool));
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (notBool != 0 || formsFrom230 < 20) {
                return Step::fail("the init array isn't the manager's, or few objects past 230 are set");
            }
            return Step::pass(std::format("{} default objects by name, {} by form type", checked, forms));
        });

    // BSGraphics::State's TAA members through GetMember: 1.10.984 and later have them 4 bytes further on. The state is
    // 0 or 1, the counter of what disables it small, and the textures after them read right on every runtime.
    REBENCH_PROBE("S17b", "graphics-taa", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "BSGraphics::State::GetMember gives TAA's state (0 or 1) and its disable counter, and the default black texture after them",
        },
        [](Context& ctx) -> Step {
            using State = RE::BSGraphics::State;
            const auto* state = State::GetSingleton();
            const auto taa = std::to_underlying(state->GetMember(&State::taaState).get());
            const auto counter = state->GetMember(&State::taaDisableCounter);
            const auto trijuice = state->GetMember(&State::trijuiceState);
            ctx.note("taa", std::format("state {}, disable counter {}, trijuice {}", taa, counter, trijuice));
            ctx.note("1.10.163's place", std::format("{}, {}, {}", std::to_underlying(state->taaState.get()), state->taaDisableCounter, state->trijuiceState));
            if (taa > 1 || counter > 1000) {
                return Step::fail("no TAA state and counter a game has");
            }
            const auto black = className(state->defaultTextureBlack.get());
            if (black != "NiTexture" && !black.contains("Texture")) {
                return Step::fail(std::format("the default black texture is a {}", black));
            }
            return Step::pass();
        });

    // CombatFormulas::CalcWeaponDamage of the 10mm pistol's own data: some damage, and its last argument, the range's
    // share, scales it. FO4-CommonLib had bound its 1.10.984 ID to the aim model's wobble, which takes an actor.
    REBENCH_PROBE("S17b", "weapon-damage", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "CombatFormulas::CalcWeaponDamage of the 10mm pistol gives some damage, which the range's share scales",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t PISTOL = 0x4822;
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!pistol) {
                return Step::fail("no 10mm pistol");
            }
            const auto* data = &pistol->weaponData;
            const auto* ammo = data->ammo;
            const float full = RE::CombatFormulas::CalcWeaponDamage(nullptr, data, ammo, 1.0f, 1.0f);
            const float half = RE::CombatFormulas::CalcWeaponDamage(nullptr, data, ammo, 1.0f, 0.5f);
            ctx.note("damage", std::format("{} at full range share, {} at half; the record's {}", full, half, data->attackDamage));
            if (!std::isfinite(full) || !(full > 0.0f) || full > 10000.0f) {
                return Step::fail("no damage a pistol does");
            }
            if (std::abs(half - full * 0.5f) > full * 0.001f) {
                return Step::fail("the range's share doesn't scale the damage");
            }
            return Step::pass();
        });

    // The dialogue camera: PlayerCamera's state for conversations is a DialogueCameraState by RTTI, the class
    // GetState<DialogueCameraState>() takes it as.
    REBENCH_PROBE("S17b", "dialogue-camera", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "PlayerCamera's dialogue state is a DialogueCameraState by RTTI",
        },
        [](Context& ctx) -> Step {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto dialogue = camera->GetState<RE::DialogueCameraState>();
            const auto name = className(dialogue.get());
            ctx.note("state", name);
            if (name != "DialogueCameraState") {
                return Step::fail(std::format("the dialogue state is a {}", name));
            }
            return Step::pass();
        });

    // BGSTerminal::Show on a terminal the probe places in front of the player opens the terminal's menu; the probe
    // closes it. As the static function FO4-CommonLib had, the reference went in as the terminal.
    REBENCH_PROBE("S17b", "terminal-show", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "BGSTerminal::Show opens TerminalMenu for a terminal the probe places; the probe closes it",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                std::uint32_t phase = 0;
                std::uint32_t since = 0;
                bool opened = false;
                RE::ObjectRefHandle terminal;
            };
            auto& state = ctx.state<State>();
            const auto ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen(RE::TerminalMenu::MENU_NAME);
            switch (state.phase) {
            case 0: {
                auto& terminals = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSTerminal>();
                if (terminals.empty() || isOpen) {
                    return Step::fail("no terminal form, or a terminal menu is open already");
                }
                auto* base = terminals.front();
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 150.0f;
                position.y += std::cos(player.data.angle.z) * 150.0f;
                state.terminal = f4cf::game::placeInWorld(*base, position, player.data.angle.z);
                const auto reference = state.terminal.get();
                if (!reference) {
                    return Step::fail("the terminal wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                ctx.note("terminal", std::format("{:08X}, its reference {:08X}", base->GetFormID(), reference->GetFormID()));
                base->Show(reference.get());
                state.since = ctx.frame();
                state.phase = 1;
                return Step::next();
            }
            case 1:
                if (!isOpen) {
                    return ctx.frame() - state.since < 300 ? Step::next() : Step::fail("TerminalMenu didn't open");
                }
                state.opened = true;
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::TerminalMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                state.since = ctx.frame();
                state.phase = 2;
                return Step::next();
            default:
                if (isOpen) {
                    if ((ctx.frame() - state.since) % 60 == 59) {
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::TerminalMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    }
                    return ctx.frame() - state.since < 300 ? Step::next() : Step::fail("TerminalMenu didn't close");
                }
                if (const auto reference = state.terminal.get()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return Step::pass();
            }
        });
}
