// The D markers of the UI: the UI's and Scaleform renderer's frame steps and the movies' render-tree calls, watched as
// the engine makes them while the probe opens, changes and closes a menu; the loading menu's steps during a cell change;
// a menu's code object released on a menu the probe opened; VR's own holders of HUDRollover and HUDModes; VR's seated
// models made as seated play makes them; an input event sent to a menu.

#include <thread>

#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"
#include "core/re/MenuScene.h"

namespace re_bench::probe::d_ui
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        bool isOpenMenu(const std::uint64_t a_menu)
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && std::ranges::any_of(ui->menuStack, [&](const auto& a_open) {
                return reinterpret_cast<std::uint64_t>(a_open.get()) == a_menu;
            });
        }

        bool isOpenMovie(const std::uint64_t a_movie)
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && std::ranges::any_of(ui->menuStack, [&](const auto& a_open) {
                return a_open && reinterpret_cast<std::uint64_t>(a_open->uiMovie.get()) == a_movie;
            });
        }

        const auto ANY = [](const re::WatchCall&) {
            return std::optional<std::string>{};
        };

        /**
         * Waits a_frames after the watches were cleared, for the engine to call them.
         */
        bool settling(Context& ctx, const std::vector<re::Watch*>& a_watches, const std::uint32_t a_frames)
        {
            if (ctx.step() == 0) {
                for (auto* watch : a_watches) {
                    watch->clear();
                }
                return true;
            }
            return ctx.frame() < a_frames;
        }

        // ---- D/watch-ui: the UI's frame steps and IMenu::DisplayMenu

        Step watchUiStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ UI__AdvanceMenus(), UI__BeginRender(), UI__CopyQuadsToCustomRenderer(), UI__ImageSpace_RenderMenus(), IMenu__DisplayMenu() };
            const auto watches = installAll(ctx, specs);
            if (settling(ctx, watches, 60)) {
                return Step::next();
            }
            auto* ui = RE::UI::GetSingleton();
            const auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argIs(0, ui, "the UI")),
                judge(ctx, specs[1], *watches[1], argIs(0, ui, "the UI")),
                // the custom renderers' passes run only while a menu copies quads to one (the Pip-Boy's, a terminal's)
                watches[2]->calls() ? judge(ctx, specs[2], *watches[2], argIs(0, ui, "the UI")) : std::nullopt,
                watches[3]->calls() ? judge(ctx, specs[3], *watches[3], argIs(0, ui, "the UI")) : std::nullopt,
                judge(ctx,
                    specs[4],
                    *watches[4],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        return isOpenMenu(a_call.args[0]) ? std::nullopt : std::optional<std::string>("called on no open menu");
                    }),
            });
            if (!why && watches[0]->calls() < 50) {
                return Step::fail("AdvanceMenus didn't run about once a frame");
            }
            ctx.note("custom renderer steps", std::format("CopyQuadsToCustomRenderer {} calls, ImageSpace_RenderMenus {}", watches[2]->calls(), watches[3]->calls()));
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/watch-scaleform: BSScaleformRenderer's frame steps

        Step watchScaleformStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ BSScaleformRenderer__BeginFrame(),
                BSScaleformRenderer__BeginScene(),
                BSScaleformRenderer__DisplayMovie(),
                BSScaleformRenderer__EndScene(),
                BSScaleformRenderer__EndFrame(),
                BSScaleformRenderer__SetCurrentRenderTarget() };
            const auto watches = installAll(ctx, specs);
            if (settling(ctx, watches, 60)) {
                return Step::next();
            }
            auto* renderer = RE::BSScaleformManager::GetSingleton()->renderer;
            const auto onRenderer = argIs(0, renderer, "BSScaleformManager's renderer");
            auto why = firstOf({
                judge(ctx, specs[0], *watches[0], onRenderer),
                judge(ctx, specs[1], *watches[1], onRenderer),
                judge(ctx,
                    specs[2],
                    *watches[2],
                    [&](const re::WatchCall& a_call) {
                        // DisplayMovie(handle&, bool draw): a movie's display handle, and a bool
                        return firstOf({ onRenderer(a_call),
                            a_call.args[1] ? std::nullopt : std::optional<std::string>("no display handle"),
                            (a_call.args[2] & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("a draw flag that isn't a bool") });
                    }),
                judge(ctx, specs[3], *watches[3], onRenderer),
                judge(ctx, specs[4], *watches[4], onRenderer),
                judge(ctx, specs[5], *watches[5], onRenderer),
            });
            // the order within a frame: BeginFrame, then a scene with its movies, then EndFrame
            if (!why) {
                const auto last = [&](const std::size_t a_index) {
                    const auto calls = watches[a_index]->recent();
                    return calls.empty() ? 0ull : calls.back().frame;
                };
                if (last(0) != last(4)) {
                    why = "BeginFrame and EndFrame didn't come in the same frame";
                }
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/scaleform-tree: the render tree, the contexts' notifies and the waits, while a menu shows, changes and
        //      closes (its movie's context shuts down: Event::Wait, and WaitCondition::Wait at its call in Event::Wait)

        re::WatchSpec waitConditionAtEventWait()
        {
            static const REL::Relocation<std::uintptr_t> eventWait{ REL::RelocationID(771663, 2284633) };
            static const REL::Relocation<std::uintptr_t> waitCondition{ REL::RelocationID(451792, 2284705) };
            return { .binding = "Scaleform::WaitCondition::Wait", .function = waitCondition.address(), .site = eventWait.address() + 0x39 };
        }

        re::WatchSpec eventWait()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(771663, 2284633) };
            // 1.10.163 0x203E320, 1.10.984 0x19617E0, 1.11.240 0x1A7CAB0, VR 0x20C6CF0: the same first instructions
            return { .binding = "Scaleform::Event::Wait", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        std::vector<re::WatchSpec> treeSpecs()
        {
            return { Scaleform__Render__TreeNode__SetVisible(),
                Scaleform__Render__TreeNode__SetMatrix(),
                Scaleform__Render__TreeNode__IsBatchingDisabled(),
                Scaleform__Render__TreeContainer__Insert(),
                Scaleform__Render__TreeContainer__Remove(),
                Scaleform__Render__TreeRoot__SetViewport(),
                Scaleform__Render__ContextImpl__RenderNotify__EndFrameContextNotify(),
                Scaleform__Render__ContextImpl__Context__RemoveCaptureNotify(),
                eventWait(),
                waitConditionAtEventWait() };
        }

        /**
         * In the open PauseMenu: its root clip hidden, moved and shown again through GFx::Value (tested), which the
         * movie's next advances turn into SetVisible and SetMatrix on the clip's render node.
         */
        Step changeMenu(Context&)
        {
            auto menu = RE::UI::GetSingleton()->GetMenu("PauseMenu");
            if (!menu || !menu->uiMovie) {
                return Step::fail("PauseMenu has no movie");
            }
            RE::Scaleform::GFx::Value root;
            if (!menu->uiMovie->GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return Step::fail("PauseMenu's movie has no root clip");
            }
            RE::Scaleform::GFx::Value value;
            root.SetMember("visible", RE::Scaleform::GFx::Value(false));
            root.GetMember("x", &value);
            const double x = value.IsNumber() ? value.GetNumber() : 0.0;
            root.SetMember("x", RE::Scaleform::GFx::Value(x + 1.0));
            menu->uiMovie->Advance(0.0F);
            root.SetMember("x", RE::Scaleform::GFx::Value(x));
            root.SetMember("visible", RE::Scaleform::GFx::Value(true));
            menu->uiMovie->Advance(0.0F);
            return Step::pass();
        }

        Step scaleformTreeStep(Context& ctx)
        {
            const auto specs = treeSpecs();
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                // the event's state as Wait returns: the event can be gone with its context afterwards
                keepText(*watches[8], [](const re::WatchCall& a_call) {
                    const auto* event = reinterpret_cast<const RE::Scaleform::Event*>(a_call.args[0]);
                    return std::string(event && event->state ? "set" : "unset");
                });
            }
            const auto scene = re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = changeMenu });
            if (scene.outcome != Step::Outcome::Pass) {
                return scene;
            }
            const auto why = firstOf({
                judgeSeen(ctx,
                    specs[0],
                    *watches[0],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        return (a_call.args[1] & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("a visibility that isn't a bool");
                    }),
                judgeSeen(ctx, specs[1], *watches[1], ANY),
                judgeSeen(ctx,
                    specs[2],
                    *watches[2],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        return (a_call.result & 0xFF) <= 1 ? std::nullopt : std::optional<std::string>("an answer that isn't a bool");
                    }),
                judgeSeen(ctx, specs[3], *watches[3], ANY),
                judgeSeen(ctx, specs[4], *watches[4], ANY),
                judgeSeen(ctx, specs[5], *watches[5], ANY),
                judgeSeen(ctx, specs[6], *watches[6], ANY),
                judgeSeen(ctx, specs[7], *watches[7], ANY),
                judgeSeen(ctx,
                    specs[8],
                    *watches[8],
                    [](const re::WatchCall& a_call) -> std::optional<std::string> {
                        // an Event's state is set when Wait returns true (Event: state at 20)
                        return (a_call.result & 0xFF) == 0 || keptText(a_call) == "set" ? std::nullopt : std::optional<std::string>("returned true with the event not set");
                    }),
            });
            // WaitCondition::Wait runs only when the event wasn't set yet: noted
            ctx.note("Scaleform::WaitCondition::Wait", std::format("{} calls ({})", watches[9]->calls(), watches[9]->written() ? "hooked" : watches[9]->failure()));
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/menu-code-object: ReleaseMenuCodeObject as the PauseMenu the probe opened is torn down (a call on the
        //      live menu crashed VR: the menu goes on using its code object)

        std::uint64_t g_codeObjectMenu = 0;

        Step watchCodeObject(Context&)
        {
            auto menu = RE::UI::GetSingleton()->GetMenu("PauseMenu");
            if (!menu || !menu->menuObj.IsObject()) {
                return Step::fail("PauseMenu has no code object");
            }
            auto& watch = re::installWatch(IMenu__ReleaseMenuCodeObject());
            watch.clear();
            g_codeObjectMenu = reinterpret_cast<std::uint64_t>(menu.get());
            return Step::pass();
        }

        Step menuCodeObjectStep(Context& ctx)
        {
            struct State
            {
                bool closed = false;
                std::uint32_t closedAt = 0;
            };

            // runMenuScene keeps its own scene in ctx.state: this probe's is a static, reset at step 0
            static State state;
            if (ctx.step() == 0) {
                state = {};
            }
            if (!state.closed) {
                const auto scene = re::runMenuScene(ctx,
                    { .menu = "PauseMenu",
                        .open =
                            [](Context&) {
                                return re::showMenu("PauseMenu");
                            },
                        .check = watchCodeObject });
                if (scene.outcome != Step::Outcome::Pass) {
                    return scene;
                }
                state.closed = true;
                state.closedAt = ctx.frame();
                return Step::next();
            }
            auto& watch = re::installWatch(IMenu__ReleaseMenuCodeObject());
            if (watch.calls() == 0 && ctx.frame() - state.closedAt < 300) {
                return Step::next();
            }
            const auto calls = watch.recent();
            ctx.note("calls", std::format("{}", watch.calls()));
            if (!watch.written()) {
                return Step::fail("no hook: " + watch.failure());
            }
            if (watch.calls() == 0) {
                return Step::skip("not reached in this session: the PauseMenu's teardown made no ReleaseMenuCodeObject call in 300 frames");
            }
            return std::ranges::any_of(calls,
                       [](const re::WatchCall& a_call) {
                           return a_call.args[0] == g_codeObjectMenu;
                       })
                       ? Step::pass()
                       : Step::fail("the PauseMenu's teardown didn't call ReleaseMenuCodeObject on it");
        }

        // ---- D/loading-menu: PopulateLoadScreens during a cell change (byName)

        Step loadingMenuStep(Context& ctx)
        {
            const auto spec = LoadingMenu__PopulateLoadScreens();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                RE::Console::ExecuteCommand("coc qasmoke");
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            if ((watch.calls() == 0 || (ui && ui->GetMenuOpen("LoadingMenu"))) && ctx.frame() < 3000) {
                return Step::next();
            }
            const auto why = judge(ctx, spec, watch, argClass(0, "LoadingMenu"));
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/loading-menu-test (Crashy): StartTestingLoadMenu, ended by a key a timer thread queues

        /**
         * StartTestingLoadMenu's loop flag (OG 429047 / NG and AE 2701584, VR through the OG ID): the function sets it,
         * then runs a Main frame and sleeps 50 ms while it is set (VR 0x1314AE0, AE 0x10676F0). LoadingMenu's button
         * handler clears it on the release of keyboard code 9 or gamepad 0x2000 (VR 0x131474E).
         */
        std::uint8_t* testLoopFlag()
        {
            static const REL::Relocation<std::uint8_t*> flag{ REL::RelocationID(429047, 2701584) };
            return flag.get();
        }

        Step loadingMenuTestStep(Context& ctx)
        {
            // a timer thread sees the flag the binding set, and clears it 3 s on, as the menu's key would
            std::atomic<int> seen{ -1 };
            std::thread timer([&seen] {
                std::this_thread::sleep_for(std::chrono::seconds(3));
                auto* flag = testLoopFlag();
                seen = *flag;
                *flag = 0;
            });
            RE::LoadingMenu::StartTestingLoadMenu();
            timer.join();
            ctx.note("flag", std::format("{} while the binding ran", seen.load()));
            return seen == 1 ? Step::pass("the binding set its loop flag and returned once it was cleared") : Step::fail("the loop flag wasn't set while StartTestingLoadMenu ran");
        }

        // ---- D/vr-wand-rollover (VR): HUDRollover's functions on VR's HUDPrimaryWandRollover

#ifdef ENABLE_FALLOUT_VR
        /**
         * The HUDPrimaryWandRollover the world-space menu WSInteractRolloverPrimary holds (VR 0xC76D50 allocates it and
         * keeps the pointer): found by scanning the menu's first 0x800 bytes for a pointer whose RTTI names it.
         */
        RE::HUDRollover* wandRollover(Context& ctx)
        {
            const auto* ui = RE::UI::GetSingleton();
            for (const auto& menu : ui->menuStack) {
                if (!menu || className(menu.get()) != "WSInteractRolloverPrimary") {
                    continue;
                }
                const auto* words = reinterpret_cast<const std::uintptr_t*>(menu.get());
                for (std::size_t i = 1; i < 0x100; ++i) {
                    const auto* candidate = reinterpret_cast<const void*>(words[i]);
                    if (candidate && reinterpret_cast<std::uintptr_t>(candidate) > 0x10000 && className(candidate) == "HUDPrimaryWandRollover") {
                        ctx.note("found", std::format("WSInteractRolloverPrimary + {:#x}", i * 8));
                        return static_cast<RE::HUDRollover*>(const_cast<void*>(candidate));
                    }
                }
            }
            return nullptr;
        }

        std::optional<std::string> textOf(const RE::Scaleform::GFx::Value& a_object)
        {
            RE::Scaleform::GFx::Value text;
            if (!a_object.IsObject() || !a_object.GetMember("text", &text) || !text.IsString()) {
                return std::nullopt;
            }
            return std::string(text.GetString());
        }
#endif

        Step wandRolloverStep([[maybe_unused]] Context& ctx)
        {
#ifdef ENABLE_FALLOUT_VR
            auto* rollover = wandRollover(ctx);
            if (!rollover) {
                return Step::fail("no WSInteractRolloverPrimary menu with a HUDPrimaryWandRollover");
            }
            RE::ShowRolloverParameters parameters{};
            parameters.rolloverName = "D rollover";
            parameters.activateButtonText = "D";
            rollover->ShowRollover(parameters);
            const bool shown = rollover->widgetDisplayEnabled;
            const auto name = textOf(rollover->rolloverName);
            rollover->ShowActivateButton("D activate");
            rollover->ShowPlayHolotapeButton("D play");
            rollover->HideRollover();
            const bool hidden = !rollover->widgetDisplayEnabled;
            ctx.note("name", name.value_or("(none)"));
            if (!shown || !hidden) {
                return Step::fail(std::format("widgetDisplayEnabled: {} after ShowRollover, {} after HideRollover", shown, !hidden));
            }
            return name && _stricmp(name->c_str(), "D rollover") == 0 ? Step::pass() : Step::fail("RolloverName_tf doesn't show the name ShowRollover was given");
#else
            return Step::fail("VR only");
#endif
        }

        // ---- D/vr-seated (VR): the seated models made in their static storage, as seated play's init does

        Step seatedStep([[maybe_unused]] Context& ctx)
        {
#ifdef ENABLE_FALLOUT_VR
            using Maker = void (*)();

            struct Made
            {
                const char* name;
                std::uintptr_t maker;
                // the global the maker fills (the binding's own address: VR 0x5AC72C8 / 0x5ACBE58 / 0x5ACBE90)
                std::uintptr_t global;
                std::function<const void*()> singleton;
            };

            const std::array<Made, 3> made{ {
                { "SeatedMultiActivateManager",
                    0xD9BBB0,
                    0x5AC72C8,
                    [] {
                        return static_cast<const void*>(RE::SeatedMultiActivateManager::GetSingleton());
                    } },
                { "WSHMDHUDStatusSeatedModel",
                    0xD9C090,
                    0x5ACBE58,
                    [] {
                        return static_cast<const void*>(RE::WSHMDHUDStatusSeatedModel::GetSingleton());
                    } },
                { "WSInteractRolloverSeatedModel",
                    0xD9C0F0,
                    0x5ACBE90,
                    [] {
                        return static_cast<const void*>(RE::WSInteractRolloverSeatedModel::GetSingleton());
                    } },
            } };
            for (const auto& item : made) {
                const auto* before = item.singleton();
                if (!before) {
                    // 0xD9BBB0 / 0xD9C090 / 0xD9C0F0: "if the global is null, construct in the static storage and store it"
                    reinterpret_cast<Maker>(REL::Module::get().base() + item.maker)();
                }
                const auto* now = item.singleton();
                const auto madeClass = className(now);
                // put the global back: seated play's singletons in a standing session change the game's own checks
                // (the full run after this probe lost its world at S12/furniture)
                if (!before) {
                    *reinterpret_cast<const void**>(REL::Module::get().base() + item.global) = nullptr;
                }
                ctx.note(item.name, std::format("{} -> {}", before ? "there" : "none", madeClass));
                if (!now || madeClass != item.name) {
                    return Step::fail(std::format("{}::GetSingleton gives a {} after its maker ran", item.name, madeClass));
                }
            }
            return Step::pass();
#else
            return Step::fail("VR only");
#endif
        }

        // ---- D/hud-modes: OnHUDModesChanged as the engine calls it, asked again on the same modes in the call

        thread_local bool g_again = false;
        std::atomic<std::uint32_t> g_agreed{ 0 };
        std::atomic<std::uint32_t> g_disagreed{ 0 };

        Step hudModesStep(Context& ctx)
        {
            const auto spec = HUDModes__OnHUDModesChanged();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                g_agreed = 0;
                g_disagreed = 0;
                watch.setAfter([](const re::WatchCall& a_call) {
                    if (g_again) {
                        return;
                    }
                    auto* modes = reinterpret_cast<RE::HUDModes*>(a_call.args[0]);
                    const auto* current = reinterpret_cast<const RE::BSTArray<RE::HUDModeType>*>(a_call.args[1]);
                    const bool engine = modes->canBeVisible;
                    g_again = true;
                    modes->OnHUDModesChanged(*current);
                    g_again = false;
                    (modes->canBeVisible == engine ? g_agreed : g_disagreed)++;
                    modes->canBeVisible = engine;
                });
            }
            const auto scene = re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check =
                        [](Context&) {
                            return Step::pass();
                        } });
            if (scene.outcome != Step::Outcome::Pass) {
                return scene;
            }
            watch.setAfter({});
            ctx.note("asked again", std::format("{} agreed, {} not", g_agreed.load(), g_disagreed.load()));
            if (watch.calls() == 0) {
                return Step::fail("the menu's open and close changed no HUD modes");
            }
            return g_disagreed == 0 ? Step::pass() : Step::fail("OnHUDModesChanged on the engine's own modes gave another answer than the engine's call");
        }

        // ---- D/ui-scaleform-event: SendUIScaleformEvent as the engine sends a key to an open menu

        Step checkEvent(Context&)
        {
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            // Down (DIK 0xD0) pressed and released: the menu's movie gets key events through SendUIScaleformEvent
            queue->AddButtonEvent(RE::INPUT_DEVICE::kKeyboard, 0, 0xD0, 1.0F, 0.0F);
            return Step::pass();
        }

        Step uiEventStep(Context& ctx)
        {
            const auto spec = BSUIScaleformData__SendUIScaleformEvent();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                // the menu name and the event, read while the call runs (the name may be a temporary)
                keepText(watch, [](const re::WatchCall& a_call) -> std::string {
                    const auto* name = reinterpret_cast<const RE::BSFixedString*>(a_call.args[0]);
                    const auto* event = reinterpret_cast<const RE::Scaleform::GFx::Event*>(a_call.args[1]);
                    if (!name || !event) {
                        return "";
                    }
                    const auto type = event->type.get();
                    const bool key = type == RE::Scaleform::GFx::Event::EventType::kKeyDown || type == RE::Scaleform::GFx::Event::EventType::kKeyUp;
                    return std::format("{} type {}{}",
                        name->c_str(),
                        std::to_underlying(type),
                        key ? std::format(" key {}", static_cast<const RE::Scaleform::GFx::KeyEvent*>(event)->keyCode) : std::string());
                });
            }
            const auto scene = re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkEvent });
            if (scene.outcome != Step::Outcome::Pass) {
                return scene;
            }
            const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                const auto text = keptText(a_call);
                if (text.empty()) {
                    return "no menu name or no event";
                }
                ctx.note("event", text);
                return std::nullopt;
            });
            return why ? Step::fail(*why) : Step::pass();
        }
    }

    REBENCH_PROBE("D", "watch-ui", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "UI::AdvanceMenus / BeginRender (and the custom renderers' CopyQuads / ImageSpace_RenderMenus) on the UI, IMenu::DisplayMenu on open menus, watched" },
        watchUiStep);

    REBENCH_PROBE("D", "watch-scaleform", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "BSScaleformRenderer's BeginFrame / BeginScene / DisplayMovie (an open menu's movie) / EndScene / EndFrame / SetCurrentRenderTarget, watched" },
        watchScaleformStep);

    REBENCH_PROBE("D", "scaleform-tree", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description =
                "PauseMenu opened, its root clip hidden, moved and shown, closed: the render tree's setters, the contexts' notifies and the waits as the engine calls them",
            // some of these starts have no int3 padding before them, so their hooks go in only at game load
            .atLoad =
                [] {
                    installAtLoad(treeSpecs());
                } },
        scaleformTreeStep);

    REBENCH_PROBE("D", "menu-code-object", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "ReleaseMenuCodeObject, watched, as the PauseMenu the probe opened is closed and torn down: called on that menu" },
        menuCodeObjectStep);

    REBENCH_PROBE("D", "loading-menu", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 3200,
            .byName = true,
            .description = "LEAVES THE CELL: coc qasmoke; LoadingMenu::PopulateLoadScreens is called on the LoadingMenu" },
        loadingMenuStep);

    REBENCH_PROBE("D", "loading-menu-test", Safety::Crashy,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "CRASHY: LoadingMenu::StartTestingLoadMenu, ended by Escape a timer thread queues 3 s on" },
        loadingMenuTestStep);

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("D", "vr-wand-rollover", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "VR: HUDRollover's Show/Hide/ShowActivateButton/ShowPlayHolotapeButton on the HUDPrimaryWandRollover of WSInteractRolloverPrimary" },
        wandRolloverStep);

    REBENCH_PROBE("D", "vr-seated", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "VR: the three seated singletons made by their makers in static storage (as seated play's init does): GetSingleton gives them, by RTTI" },
        seatedStep);
#endif

    REBENCH_PROBE("D", "hud-modes", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "OnHUDModesChanged as the engine calls it while PauseMenu opens and closes, asked again in the call on the same modes: the same answer" },
        hudModesStep);

    // VR's PauseMenu gets the wands' events, not the key: with both off the engine never makes the call
    REBENCH_PROBE("D", "ui-scaleform-event", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world", "wands" },
            .frameBudget = 1500,
            .description = "SendUIScaleformEvent as the engine sends the open PauseMenu an event (flat: the key Down; VR: the wands'): a menu name and an event" },
        uiEventStep);
}
