// Slice S27: the menus, HUD models and UI calls beyond S15. Each probe opens what it checks (a menu, a message, a
// mounted image) through the game's own call where it can, checks it through RTTI, a tested binding or the game's own
// state, and closes it again.

#include <array>
#include <cmath>
#include <expected>
#include <format>
#include <string_view>
#include <type_traits>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    // ---- part menus
    namespace
    {
        namespace s27_menus
        {
            namespace game = f4cf::game;

            /**
             * What is wrong with an object whose class must be the named one by RTTI, or a class whose name holds it.
             */
            std::optional<std::string> wrongClass(const std::string_view what, const void* object, const std::string_view expected)
            {
                const auto rtti = re::rttiName(object);
                if (rtti && (rtti->name == expected || rtti->name.contains(expected))) {
                    return std::nullopt;
                }
                return std::format("{} is {}, not {}", what, rtti ? rtti->name : "no object", expected);
            }

            /**
             * The open menu of the class, through UI::GetMenu by its name, checked by RTTI to be that class.
             */
            template <class T>
            std::expected<RE::Scaleform::Ptr<T>, std::string> openMenu()
            {
                const auto ui = RE::UI::GetSingleton();
                if (!ui->GetMenuOpen<T>()) {
                    return std::unexpected(std::format("{} isn't open", T::MENU_NAME));
                }
                auto menu = ui->GetMenu<T>();
                if (const auto wrong = wrongClass("the menu", menu.get(), T::MENU_NAME)) {
                    return std::unexpected(*wrong);
                }
                return menu;
            }

            /**
             * The first wrong one of several targets that must each be a BSGFxShaderFXTarget (or a class derived from it).
             */
            std::optional<std::string> wrongTargets(std::initializer_list<std::pair<const char*, const void*>> targets)
            {
                for (const auto& [name, target] : targets) {
                    if (const auto wrong = wrongClass(name, target, "BSGFxShaderFXTarget")) {
                        return wrong;
                    }
                }
                return std::nullopt;
            }

            Step checkFavorites(Context& ctx)
            {
                const auto menu = openMenu<RE::FavoritesMenu>();
                if (!menu) {
                    return Step::fail(menu.error());
                }
#if defined(ENABLE_FALLOUT_VR)
                // VR's input user base at E0: its vtable is the menu's
                if (const auto wrong = wrongClass("the BSInputEventSingleUser base", static_cast<RE::BSInputEventSingleUser*>(menu->get()), "FavoritesMenu")) {
                    return Step::fail(*wrong);
                }
#endif
                int made = 0;
                for (const auto& clip : (*menu)->entryClips) {
                    if (clip) {
                        if (const auto wrong = wrongClass("an entry clip", clip.get(), "BSGFxShaderFXTarget")) {
                            return Step::fail(*wrong);
                        }
                        ++made;
                    }
                }
                ctx.note("entry clips", std::to_string(made));
#if defined(ENABLE_FALLOUT_VR)
                // VR's menu, shown by a message without the wand's input, makes no clips: its own counters (12 from the
                // constructor) are the check of the members' place then
                ctx.note("VR counters", std::format("{} {}", (*menu)->unk164, (*menu)->unk168));
                if (made == 0) {
                    return (*menu)->unk164 == 12 && (*menu)->unk168 == 12 ? Step::pass("no entry clips on VR; the counters at 164/168 are 12")
                                                                          : Step::fail(std::format("no entry clips, and the counters are {} {}", (*menu)->unk164, (*menu)->unk168));
                }
#endif
                return made == 12 ? Step::pass() : Step::fail(std::format("{} of 12 entry clips", made));
            }

            Step checkLevelUp(Context& ctx)
            {
                const auto menu = openMenu<RE::LevelUpMenu>();
                if (!menu) {
                    return Step::fail(menu.error());
                }
                auto& level = **menu;
                if (const auto wrong = wrongClass("the PerkAdded sink", static_cast<RE::BSTEventSink<RE::PerkAdded::Event>*>(&level), "LevelUpMenu")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongTargets({ { "perkInfo", level.perkInfo.get() }, { "selectionRect", level.selectionRect.get() }, { "xpMeter", level.xpMeter.get() } })) {
                    return Step::fail(*wrong);
                }
#if defined(ENABLE_FALLOUT_VR)
                if (const auto wrong =
                        wrongTargets({ { "gridView", level.gridView.get() }, { "topScroller", level.topScroller.get() }, { "bottomScroller", level.bottomScroller.get() } })) {
                    return Step::fail(*wrong);
                }
#endif
                ctx.note("sound", std::format("{:X}", level.sound.soundID));
                return Step::pass();
            }

            Step checkFader(Context&)
            {
                const auto menu = openMenu<RE::FaderMenu>();
                if (!menu) {
                    return Step::fail(menu.error());
                }
                const auto wrong = wrongTargets({ { "fadeRect", (*menu)->fadeRect.get() }, { "spinnerIcon", (*menu)->spinnerIcon.get() } });
                return wrong ? Step::fail(*wrong) : Step::pass();
            }

            Step checkPowerArmorHUD(Context&)
            {
                const auto menu = openMenu<RE::PowerArmorHUDMenu>();
                if (!menu) {
                    return Step::fail(menu.error());
                }
                auto& hud = **menu;
                if (const auto wrong = wrongClass("the HUDModeEvent sink", static_cast<RE::BSTEventSink<RE::HUDModeEvent>*>(&hud), "PowerArmorHUDMenu")) {
                    return Step::fail(*wrong);
                }
                const auto wrong = wrongClass("compass", hud.compass.get(), "PowerArmorHUDCompass");
                return wrong ? Step::fail(*wrong) : Step::pass();
            }

            Step checkScope(Context& ctx)
            {
                const auto menu = openMenu<RE::ScopeMenu>();
                if (!menu) {
                    return Step::fail(menu.error());
                }
                auto& scope = **menu;
                if (!scope.inputLayer) {
                    return Step::fail("inputLayer is empty: the constructor makes it");
                }
                if (scope.imageSpaceModifier) {
                    if (const auto wrong = wrongClass("imageSpaceModifier", scope.imageSpaceModifier.get(), "ImageSpaceModifierInstanceForm")) {
                        return Step::fail(*wrong);
                    }
                }
                ctx.note("imagespace", scope.imageSpaceModifier ? "triggered" : "none");
                ctx.note("fade callback", scope.fadeCallback ? "made" : "none");
                return Step::pass();
            }

            /**
             * A scene that shows a menu by its name and checks it.
             */
            re::MenuScene shown(const char* name, StepFunction check)
            {
                return { .menu = name,
                    .open =
                        [name](Context&) {
                            return re::showMenu(name);
                        },
                    .check = std::move(check) };
            }

            // runMenuScene keeps its own state in the context, so each scene lives here
            const re::MenuScene favoritesScene = shown("FavoritesMenu", checkFavorites);
            const re::MenuScene levelUpScene = shown("LevelUpMenu", checkLevelUp);
            const re::MenuScene faderScene = shown("FaderMenu", checkFader);
            const re::MenuScene powerArmorScene = shown("PowerArmorHUDMenu", checkPowerArmorHUD);
            const re::MenuScene scopeScene = shown("ScopeMenu", checkScope);

        }
    }

    REBENCH_PROBE("S27", "menus-favorites", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows FavoritesMenu and closes it: its 12 entry clips are BSGFxShaderFXTargets at the runtime's place (VR: after its input user base)",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, s27_menus::favoritesScene);
        });

    REBENCH_PROBE("S27", "menus-level-up", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows LevelUpMenu and closes it: its PerkAdded sink names the menu, its targets (VR's own three too) are BSGFxShaderFXTargets",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, s27_menus::levelUpScene);
        });

    REBENCH_PROBE("S27", "menus-fader", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows FaderMenu and closes it: its fade rectangle and spinner are BSGFxShaderFXTargets",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, s27_menus::faderScene);
        });

    REBENCH_PROBE("S27", "menus-power-armor-hud", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows PowerArmorHUDMenu and closes it: its HUDModeEvent sink names the menu, its compass is a PowerArmorHUDCompass",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, s27_menus::powerArmorScene);
        });

    REBENCH_PROBE("S27", "menus-scope", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows ScopeMenu without a scoped weapon and closes it: its input layer is made, an imagespace modifier is an ImageSpaceModifierInstanceForm",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, s27_menus::scopeScene);
        });

    // ---- part menus2
    namespace
    {
        namespace s27_menus2
        {
            /**
             * Asks the game to close the Pip-Boy, as MenuScene does: flat's ignores a plain hide, its manager lowers it.
             */
            void closePipboy()
            {
#ifndef ENABLE_FALLOUT_VR
                RE::PipboyManager::GetSingleton()->PlayPipboyCloseAnim(true);
#else
                RE::UIMessageQueue::GetSingleton()->AddMessage("PipboyMenu", RE::UI_MESSAGE_TYPE::kHide);
#endif
            }

            /**
             * What is wrong with an object whose class by RTTI must be the named one.
             */
            std::optional<std::string> wrongClass(const std::string_view what, const void* object, const std::string_view expected)
            {
                const auto rtti = re::rttiName(object);
                if (rtti && rtti->name == expected) {
                    return std::nullopt;
                }
                return std::format("{} is {}, not {}", what, rtti ? rtti->name : "no object", expected);
            }

            /**
             * The open menu of a class, its class by RTTI, and the vtable of the base the header puts at E0 (a
             * subobject's vtable names the whole object's class too, so a wrong base offset reads another class or none).
             */
            template <class T, class Base = void>
            std::optional<std::string> wrongMenu(Context& ctx)
            {
                const auto menu = RE::UI::GetSingleton()->GetMenu<T>();
                if (!menu) {
                    return std::format("{} isn't open", T::MENU_NAME);
                }
                if (const auto wrong = wrongClass(T::MENU_NAME, menu.get(), T::MENU_NAME)) {
                    return wrong;
                }
                if constexpr (!std::is_void_v<Base>) {
                    const auto* base = static_cast<const Base*>(menu.get());
                    ctx.note(std::format("{} base", T::MENU_NAME), std::format("+{:X}", reinterpret_cast<std::uintptr_t>(base) - reinterpret_cast<std::uintptr_t>(menu.get())));
                    if (const auto wrong = wrongClass(std::format("{}'s event sink base", T::MENU_NAME), base, T::MENU_NAME)) {
                        return wrong;
                    }
                }
                return std::nullopt;
            }

            /**
             * Every menu of this part that happens to be open besides the probe's own: its class by RTTI.
             */
            std::optional<std::string> wrongOtherOpenMenus(Context& ctx)
            {
                using Check = std::optional<std::string> (*)(Context&);
                constexpr std::array<std::pair<std::string_view, Check>, 9> menus{ {
                    { RE::ButtonBarMenu::MENU_NAME, &wrongMenu<RE::ButtonBarMenu, RE::BSTEventSink<RE::ButtonBarMenuUpdateEvent>> },
                    { RE::VignetteMenu::MENU_NAME, &wrongMenu<RE::VignetteMenu> },
                    { RE::PromptMenu::MENU_NAME, &wrongMenu<RE::PromptMenu, RE::BSTEventSink<RE::MenuOpenCloseEvent>> },
                    { RE::VATSMenu::MENU_NAME, &wrongMenu<RE::VATSMenu, RE::BSTEventSink<RE::MenuOpenCloseEvent>> },
                    { RE::TutorialMenu::MENU_NAME, &wrongMenu<RE::TutorialMenu> },
                    { RE::MultiActivateMenu::MENU_NAME, &wrongMenu<RE::MultiActivateMenu> },
                    { RE::BookMenu::MENU_NAME, &wrongMenu<RE::BookMenu, RE::BSTEventSink<RE::BSAnimationGraphEvent>> },
                    { RE::ConsoleNativeUIMenu::MENU_NAME, &wrongMenu<RE::ConsoleNativeUIMenu> },
                    { RE::VertibirdMenu::MENU_NAME, &wrongMenu<RE::VertibirdMenu> },
                } };
                std::string seen;
                for (const auto& [name, check] : menus) {
                    if (!RE::UI::GetSingleton()->GetMenuOpen(name)) {
                        continue;
                    }
                    if (const auto wrong = check(ctx)) {
                        return wrong;
                    }
                    seen += std::format("{}{}", seen.empty() ? "" : ", ", name);
                }
                ctx.note("also open and right", seen.empty() ? "none" : seen);
                return std::nullopt;
            }
        }
    }

    REBENCH_PROBE("S27", "menus2-sleep-wait", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "opens SleepWaitMenu and closes it: its class and its BGSAppPausedEvent sink at E0 by RTTI, and the other open menus of the part",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = std::string(RE::SleepWaitMenu::MENU_NAME),
                    .open =
                        [](Context&) {
                            return re::showMenu(std::string(RE::SleepWaitMenu::MENU_NAME));
                        },
                    .check = [](Context& ctx) -> Step {
                        if (const auto wrong = s27_menus2::wrongMenu<RE::SleepWaitMenu, RE::BSTEventSink<RE::BGSAppPausedEvent>>(ctx)) {
                            return Step::fail(*wrong);
                        }
                        if (const auto wrong = s27_menus2::wrongOtherOpenMenus(ctx)) {
                            return Step::fail(*wrong);
                        }
                        return Step::pass();
                    } });
        });

    REBENCH_PROBE("S27", "menus2-boot-sequence", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 700,
            .description = "GenericMenu::ShowPipboyBootSequence opens PipboyOpeningSequenceMenu (by RTTI, a GenericMenu of F0 bytes); closed again, and the Pip-Boy the sequence "
                           "opens after it",
        },
        [](Context& ctx) {
            // the scene's outcome; then the Pip-Boy the sequence goes on to open (VR) is closed, or the game runs slow
            // and paused for every probe after (runMenuScene keeps its state in ctx.state: this one is static)
            static std::optional<Step> outcome;
            static std::uint32_t since = 0;
            if (outcome) {
                const auto ui = RE::UI::GetSingleton();
                const auto elapsed = ctx.frame() - since;
                if (ui->GetMenuOpen("PipboyMenu")) {
                    if (elapsed % 60 == 1) {
                        s27_menus2::closePipboy();
                    }
                    if (elapsed < 600) {
                        return Step::next();
                    }
                    outcome.reset();
                    return Step::fail("the Pip-Boy the boot sequence opened doesn't close");
                }
                // VR: with the menu hidden the Pip-Boy stays active (QPipboyActive), and MenuOpenHandler then drops
                // every pause press (S15/pause-and-resume). OnPipboyClosed's ClosedownPipboy (VR 0xC34B10) ends it;
                // PlayPipboyCloseAnim(true) doesn't
                if (auto* pipboy = RE::PipboyManager::GetSingleton(); pipboy && pipboy->QPipboyActive()) {
                    if (elapsed % 60 == 1) {
                        pipboy->OnPipboyClosed();
                    }
                    if (elapsed < 600) {
                        return Step::next();
                    }
                    outcome.reset();
                    return Step::fail("the Pip-Boy the boot sequence opened stays active");
                }
                if (elapsed < 120) {
                    return Step::next();
                }
                const auto result = *outcome;
                outcome.reset();
                return result;
            }
            auto step = re::runMenuScene(ctx,
                { .menu = std::string(RE::PipboyOpeningSequenceMenu::MENU_NAME),
                    .open = [](Context&) -> std::optional<std::string> {
                        RE::GenericMenu::ShowPipboyBootSequence(RE::BSFixedString("RE Bench"));
                        return std::nullopt;
                    },
                    .check = [](Context& ctx) -> Step {
                        if (const auto wrong = s27_menus2::wrongMenu<RE::PipboyOpeningSequenceMenu>(ctx)) {
                            return Step::fail(*wrong);
                        }
                        if (const auto wrong = s27_menus2::wrongOtherOpenMenus(ctx)) {
                            return Step::fail(*wrong);
                        }
                        return Step::pass();
                    } });
            if (step.outcome == Step::Outcome::Next) {
                return step;
            }
            outcome = std::move(step);
            since = ctx.frame();
            return Step::next();
        });

    // ---- part hud
    namespace
    {
        namespace s27_hud
        {
            /**
             * What is wrong with an object whose class, by RTTI, must be the named one or one whose name holds it.
             */
            std::optional<std::string> wrongClass(const std::string_view what, const void* object, const std::string_view expected)
            {
                const auto rtti = object ? re::rttiName(object) : std::nullopt;
                if (rtti && (rtti->name == expected || rtti->name.contains(expected))) {
                    return std::nullopt;
                }
                return std::format("{} is {}, not {}", what, rtti ? rtti->name : "no object", expected);
            }

            Step checkHandlers(Context& ctx)
            {
                const auto controls = RE::PlayerControls::GetSingleton();
                if (!controls || !controls->activateHandler) {
                    return Step::fail("PlayerControls has no activate handler");
                }
                const auto activate = controls->activateHandler;
                if (const auto wrong = wrongClass("PlayerControls::activateHandler", activate, "ActivateHandler")) {
                    return Step::fail(*wrong);
                }
                // its PlayerControlsData reference is set by the constructor to the controls' own
                if (&activate->data != &controls->data) {
                    return Step::fail("ActivateHandler's data isn't PlayerControls::data");
                }
                const auto menuControls = RE::MenuControls::GetSingleton();
                if (!menuControls || !menuControls->pipboyHandler) {
                    return Step::fail("MenuControls has no Pip-Boy handler");
                }
                const auto pipboy = menuControls->pipboyHandler;
                if (const auto wrong = wrongClass("MenuControls::pipboyHandler", pipboy, "PipboyHandler")) {
                    return Step::fail(*wrong);
                }
                // the member sink at 18 has its own vtable, whose RTTI names the sink
                if (const auto wrong = wrongClass("PipboyHandler+18", pipboy->unk18, "BlockPipboyOpeningEvent")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("MenuControls::menuOpenHandler", menuControls->menuOpenHandler, "MenuOpenHandler")) {
                    return Step::fail(*wrong);
                }
                ctx.note("activate handler enabled", activate->inputEventHandlingEnabled ? "yes" : "no");
                return Step::pass();
            }

            Step checkModels(Context& ctx)
            {
                const auto model = RE::HUDDataModel::GetSingleton();
                if (const auto wrong = wrongClass("HUDDataModel::GetSingleton()", model, "HUDDataModel")) {
                    return Step::fail(*wrong);
                }
#ifdef ENABLE_FALLOUT_VR
                if (const auto wrong = wrongClass("the primary rollover model", model->GetPrimaryRolloverModel(), "HUDRolloverModelPrimary")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("the secondary rollover model", model->GetSecondaryRolloverModel(), "HUDRolloverModelSecondary")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("the seated rollover model", model->GetSeatedRolloverModel(), "HUDRolloverModelSeated")) {
                    return Step::fail(*wrong);
                }
                // the primary model answers true in slot 10, the secondary false
                if (!model->GetPrimaryRolloverModel()->Unk_10() || model->GetSecondaryRolloverModel()->Unk_10()) {
                    return Step::fail("slot 10 of the rollover models doesn't answer true for the primary and false for the secondary");
                }
                if (const auto wrong = wrongClass("PrimaryMultiActivateManager", RE::PrimaryMultiActivateManager::GetSingleton(), "PrimaryMultiActivateManager")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("SecondaryMultiActivateManager", RE::SecondaryMultiActivateManager::GetSingleton(), "SecondaryMultiActivateManager")) {
                    return Step::fail(*wrong);
                }
                // the seated one is made only in seated play
                if (const auto seated = RE::SeatedMultiActivateManager::GetSingleton(); !seated) {
                    ctx.note("SeatedMultiActivateManager", "none (standing play)");
                } else if (const auto wrong = wrongClass("SeatedMultiActivateManager", seated, "SeatedMultiActivateManager")) {
                    return Step::fail(*wrong);
                }
#else
                if (const auto wrong = wrongClass("the rollover model", model->GetRolloverModel(), "HUDRolloverModel")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("MultiActivateManager::GetSingleton()", RE::MultiActivateManager::GetSingleton(), "MultiActivateManager")) {
                    return Step::fail(*wrong);
                }
#endif
                ctx.note("models", "by RTTI");
                return Step::pass();
            }

#ifndef ENABLE_FALLOUT_VR
            RE::HUDMenu* hudMenu()
            {
                const auto ui = RE::UI::GetSingleton();
                return ui && ui->GetMenuOpen<RE::HUDMenu>() ? ui->GetMenu<RE::HUDMenu>().get() : nullptr;
            }

            template <class T>
            T* findWidget(RE::HUDMenu& a_hud, const std::string_view a_class)
            {
                for (const auto& object : a_hud.hudObjects) {
                    const auto rtti = object ? re::rttiName(object.get()) : std::nullopt;
                    if (rtti && rtti->name.contains(a_class) && !rtti->name.contains(std::string(a_class) + "Data")) {
                        return static_cast<T*>(object.get());
                    }
                }
                return nullptr;
            }

            /**
             * The text a Scaleform display object shows, or nothing when it has no text member.
             */
            std::optional<std::string> textOf(const RE::Scaleform::GFx::Value& a_object)
            {
                RE::Scaleform::GFx::Value text;
                if (!a_object.IsObject() || !a_object.GetMember("text", &text) || !text.IsString()) {
                    return std::nullopt;
                }
                return std::string(text.GetString());
            }

            /**
             * Flat: the rollover widget's members by RTTI, ShowRollover and HideRollover through the widget's display
             * switch and the name's text, and OnHUDModesChanged against what the game computed from the same modes.
             */
            Step checkRollover(Context& ctx)
            {
                const auto hud = hudMenu();
                if (!hud) {
                    return Step::fail("HUDMenu isn't open");
                }
                const auto rollover = findWidget<RE::HUDRollover>(*hud, "HUDRollover");
                if (!rollover) {
                    return Step::fail("HUDMenu has no HUDRollover");
                }
                if (const auto wrong = wrongClass("HUDRollover::rolloverState", &rollover->rolloverState, "HUDRolloverStateEvent")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("HUDRollover::buttonHintBar", &rollover->buttonHintBar, "ButtonHintBar")) {
                    return Step::fail(*wrong);
                }
                if (const auto wrong = wrongClass("HUDRollover::taggedForSearchIcon", &rollover->taggedForSearchIcon, "BSGFxShaderFXTarget")) {
                    return Step::fail(*wrong);
                }
                if (!findWidget<RE::HUDAmmoCounter>(*hud, "HUDAmmoCounter") || !findWidget<RE::HUDQuickContainer>(*hud, "HUDQuickContainer")) {
                    return Step::fail("HUDMenu has no HUDAmmoCounter or no HUDQuickContainer");
                }

                // the game's own answer from the HUD's modes must come back when asked again
                std::uint32_t same = 0;
                for (const auto& object : hud->hudObjects) {
                    if (!object) {
                        continue;
                    }
                    const bool before = object->hudModes.canBeVisible;
                    object->hudModes.OnHUDModesChanged(hud->hudModes);
                    if (object->hudModes.canBeVisible != before) {
                        object->hudModes.canBeVisible = before;
                        return Step::fail(std::format("OnHUDModesChanged gave {} another answer than the game's", re::rttiName(object.get())->name));
                    }
                    ++same;
                }
                ctx.note("widgets with the same answer", std::to_string(same));

                RE::ShowRolloverParameters parameters{};
                parameters.rolloverName = "S27 rollover";
                parameters.activateButtonText = "S27";
                rollover->ShowRollover(parameters);
                const bool shown = rollover->widgetDisplayEnabled;
                const auto text = textOf(rollover->rolloverName);
                rollover->HideRollover();
                const bool hidden = !rollover->widgetDisplayEnabled;
                ctx.note("name after ShowRollover", text.value_or("(none)"));
                if (!shown || !hidden) {
                    return Step::fail(std::format("widgetDisplayEnabled: {} after ShowRollover, {} after HideRollover", shown, !hidden));
                }
                // the text field shows the name in capitals
                return text && _stricmp(text->c_str(), "S27 rollover") == 0 ? Step::pass() : Step::fail("RolloverName_tf doesn't show the name ShowRollover was given");
            }
#endif
        }
    }

    REBENCH_PROBE("S27", "hud-handlers", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ActivateHandler and PipboyHandler by RTTI from the controls, ActivateHandler's data reference, PipboyHandler's sink at 18",
        },
        [](Context& ctx) {
            return s27_hud::checkHandlers(ctx);
        });

    REBENCH_PROBE("S27", "hud-models", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "HUDDataModel's singleton and its rollover models, the multi-activate managers' singletons, by RTTI (VR: one per wand)",
        },
        [](Context& ctx) {
            return s27_hud::checkModels(ctx);
        });

    // flat only: VR's HUDMenu has no widgets (the rollovers are in the world-space menus), so VR has no such probe
#ifndef ENABLE_FALLOUT_VR
    REBENCH_PROBE("S27", "hud-rollover", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "HUDRollover's members by RTTI, ShowRollover and HideRollover by the widget's switch and the name's text, OnHUDModesChanged against the game's answer",
        },
        [](Context& ctx) {
            return s27_hud::checkRollover(ctx);
        });
#endif

    // ---- part ui
    namespace
    {
        namespace s27_ui
        {
            /**
             * The class RTTI gives an object, or "none".
             */
            std::string className(const void* object)
            {
                const auto rtti = object ? re::rttiName(object) : std::nullopt;
                return rtti ? rtti->name : "none";
            }

            bool near(const float a, const float b)
            {
                return std::abs(a - b) < 1e-4F;
            }

            bool pauseMenuOpen()
            {
                return RE::UI::GetSingleton()->GetMenuOpen(RE::PauseMenu::MENU_NAME);
            }

            struct MessagesState
            {
                std::uint32_t phase = 0;
                std::uint32_t since = 0;
                std::string failure;
            };

            constexpr std::uint32_t OPEN_FRAMES = 200;
            constexpr std::uint32_t SETTLE_FRAMES = 30;
            constexpr std::uint32_t CLOSE_FRAMES = 400;

            /**
             * Tints the open menu's first shader target and reads the tint back from its shader colors.
             */
            std::string checkTint(Context& ctx, RE::IMenu& menu)
            {
                auto& gameMenu = static_cast<RE::GameMenuBase&>(menu);
                if (gameMenu.shaderFXObjects.empty()) {
                    return "PauseMenu has no shader targets";
                }
                auto* target = gameMenu.shaderFXObjects[0];
                ctx.note("shader target", className(target));
                if (!className(target).contains("BSGFxShaderFXTarget") && !className(target).contains("ButtonHintBar")) {
                    return "the menu's first shader target isn't a BSGFxShaderFXTarget";
                }
                target->EnableColorMultipliers(RE::NiColor{ 0.25F, 0.5F, 0.75F }, 0.6F);
                const auto& fx = target->shaderFX;
                ctx.note("tint",
                    std::format("{} {} {} x{}, states {:X}",
                        fx.colorMultipliers.r,
                        fx.colorMultipliers.g,
                        fx.colorMultipliers.b,
                        fx.colorBrightness,
                        std::to_underlying(fx.enabledStates.get())));
                const bool on = fx.enabledStates.all(RE::UIShaderColors::Flags::kColorMultiplier);
                const bool color = near(fx.colorMultipliers.r, 0.25F) && near(fx.colorMultipliers.g, 0.5F) && near(fx.colorMultipliers.b, 0.75F);
                return on && color && near(fx.colorBrightness, 0.6F) ? std::string{} : "EnableColorMultipliers didn't set the target's color multipliers";
            }
        }
    }

    REBENCH_PROBE("S27", "ui-messages", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "opens PauseMenu by a uint message and UI::ProcessMessages, tints a shader target, closes it by a message carrying "
                           "its own data; GetMenuOpen and RTTI check each step",
        },
        [](Context& ctx) -> Step {
            using namespace s27_ui;
            auto& state = ctx.state<MessagesState>();
            const auto ui = RE::UI::GetSingleton();
            switch (state.phase) {
            case 0: {
                if (pauseMenuOpen()) {
                    return Step::fail("PauseMenu is open already");
                }
                if (const auto blur = RE::UIBlurManager::GetSingleton()) {
                    ctx.note("blur requests before", std::to_string(blur->blurCount));
                }
                RE::BSUIMessageData::SendUIUIntMessage(RE::PauseMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, 0);
                ui->ProcessMessages();
                ctx.note("open right after ProcessMessages", pauseMenuOpen() ? "yes" : "no");
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1:
                if (!pauseMenuOpen()) {
                    return ctx.frame() - state.since > OPEN_FRAMES ? Step::fail("the uint message didn't open PauseMenu") : Step::next();
                }
                if (ctx.frame() - state.since < SETTLE_FRAMES) {
                    return Step::next();
                }
                {
                    const auto menu = ui->GetMenu(RE::PauseMenu::MENU_NAME);
                    ctx.note("menu", className(menu.get()));
                    if (!className(menu.get()).contains("PauseMenu")) {
                        state.failure = "the open menu isn't a PauseMenu";
                    } else {
                        state.failure = checkTint(ctx, *menu);
                    }
                    if (const auto blur = RE::UIBlurManager::GetSingleton()) {
                        ctx.note("blur requests while open", std::to_string(blur->blurCount));
                    }
                    // the close: a message carrying its own data, which the queue takes over
                    auto* data = new RE::BSUIMessageData();
                    *reinterpret_cast<std::uintptr_t*>(data) = RE::VTABLE::BSUIMessageData[0].address();
                    RE::msvc::unique_ptr<RE::IUIMessageData> owned{ data };
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PauseMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, owned);
                    if (owned) {
                        state.failure = "AddMessage left the data with the caller";
                    }
                    ui->ProcessMessages();
                    state.phase = 2;
                    state.since = ctx.frame();
                    return Step::next();
                }
            default:
                if (pauseMenuOpen()) {
                    return ctx.frame() - state.since > CLOSE_FRAMES ? Step::fail("the message with data didn't close PauseMenu") : Step::next();
                }
                return state.failure.empty() ? Step::pass() : Step::fail(state.failure);
            }
        });

    REBENCH_PROBE("S27", "ui-image-loader", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSScaleformImageLoader by RTTI: mounts and unmounts the renderer's white texture, counted in its own table",
        },
        [](Context& ctx) -> Step {
            using namespace s27_ui;
            const auto manager = RE::BSScaleformManager::GetSingleton();
            auto* loader = manager ? manager->imageLoader.get() : nullptr;
            ctx.note("loader", className(loader));
            if (className(loader) != "BSScaleformImageLoader") {
                return Step::fail("BSScaleformManager's imageLoader isn't a BSScaleformImageLoader");
            }
            ctx.note("state type", std::to_string(std::to_underlying(loader->GetStateType())));
            ctx.note("texture manager", className(loader->textureManager.get()));
            if (!className(loader->textureManager.get()).contains("TextureManager")) {
                return Step::fail("the image creator's textureManager isn't a texture manager");
            }
            const auto* graphics = RE::BSGraphics::State::GetSingleton();
            RE::NiPointer<RE::NiTexture> texture{ graphics ? graphics->defaultTextureWhite.get() : nullptr };
            if (!texture) {
                return Step::fail("the renderer has no white texture");
            }
            RE::BSScaleformExternalTexture external{};
            external.gamebryoTexture = texture;
            const auto before = loader->mountedImages.size();
            const bool mounted = loader->MountImage(external);
            const auto during = loader->mountedImages.size();
            loader->UnmountImage(external);
            const auto after = loader->mountedImages.size();
            ctx.note("mounted images", std::format("{} -> {} -> {} for \"{}\" (MountImage {})", before, during, after, texture->name.c_str(), mounted));
            if (!mounted) {
                return Step::fail("MountImage refused a texture with a name");
            }
            if (during == before) {
                return Step::fail("MountImage didn't add the texture to the loader's table (or it was there already)");
            }
            return after == before ? Step::pass() : Step::fail("UnmountImage didn't take the texture out of the loader's table");
        });

    REBENCH_PROBE("S27", "ui-singletons", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "UIBlurManager and its blur modifier by RTTI; which GFx state each StateType number gives on the game's loader",
        },
        [](Context& ctx) -> Step {
            using namespace s27_ui;
            const auto blur = RE::UIBlurManager::GetSingleton();
            ctx.note("blur manager", std::format("{}, modifier {}, requests {}", className(blur), className(blur ? blur->blurModifier : nullptr), blur ? blur->blurCount : 0));
            if (className(blur) != "UIBlurManager") {
                return Step::fail("the blur manager's singleton isn't a UIBlurManager");
            }
            if (className(blur->blurModifier) != "TESImageSpaceModifier") {
                return Step::fail("the blur modifier isn't a TESImageSpaceModifier");
            }
            // the game's numbering of GFx states, for StateType (FO4-CommonLib's differs past kURLBuilder)
            const auto manager = RE::BSScaleformManager::GetSingleton();
            auto* loader = manager ? manager->loader : nullptr;
            if (!loader) {
                return Step::fail("BSScaleformManager has no loader");
            }
            std::string types;
            std::int32_t imageCreator = -1;
            for (std::int32_t type = 1; type < 48; ++type) {
                auto* state = loader->GetStateAddRef(static_cast<RE::Scaleform::GFx::State::StateType>(type));
                if (!state) {
                    continue;
                }
                const auto name = className(state);
                types += std::format("{}={} ", type, name);
                if (name == "BSScaleformImageLoader") {
                    imageCreator = type;
                }
                state->Release();
            }
            ctx.note("states", types);
            return imageCreator == 14 ? Step::pass() : Step::fail(std::format("the image loader is state {}, not 14", imageCreator));
        });
}
