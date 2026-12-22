// The VR: checked sweep, area ui: the input queue's adders, the menu cursor, UI messages, Scaleform's string and mutex,
// a menu of the probe's own (LoadMovieEx, SetMenuCanBeVisible), the UI's game colors, Inventory3DManager's setters, the
// Pip-Boy's open and close (function-start counters), ScopeMenu's fade end and LooksMenu's character presets. Each
// checks the call through something else: RTTI, the queue's own list, Win32, an event sink, the engine's own calls.

#include <Windows.h>

#include <thread>

#include "core/common/CommonUtils.h"
#include "core/common/FunctionStartHook.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_ui
{
    namespace
    {
        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "no object";
        }

        // ---- the input queue

        /**
         * The queue's list of queued events, head and tail, as AddEvent keeps them: OG 1011775 / VR 0x1BBA970 append
         * at the tail (head 0xEE0 on 1.10.x, 0x1480 on 1.11.x, 0x1180 on VR; each event's next at 0x18). The event
         * pools lie before the list, inside the queue.
         */
        std::size_t queueListOffset()
        {
            if (REL::Module::IsVR()) {
                return 0x1180;
            }
            return REL::Module::IsAE() ? 0x1480 : 0xEE0;
        }

        /**
         * The queued event of the class named that matches, walked from the list's head; every node must lie in the
         * queue's pools. Notes where it was found and whether it is the tail.
         */
        template <class T, class Match>
        const T* findQueued(Context& ctx, const RE::BSInputEventQueue& queue, const std::string_view rttiName, Match match)
        {
            const auto* base = reinterpret_cast<const std::byte*>(&queue);
            const auto offset = queueListOffset();
            const auto* node = *reinterpret_cast<RE::InputEvent* const*>(base + offset);
            const auto* tail = *reinterpret_cast<RE::InputEvent* const*>(base + offset + 8);
            for (std::uint32_t i = 0; node && i < 512; ++i) {
                const auto* at = reinterpret_cast<const std::byte*>(node);
                if (at < base || at >= base + offset) {
                    ctx.note(std::format("{} walk", rttiName), std::format("node {} at +{:X} lies outside the pools", i, at - base));
                    return nullptr;
                }
                if (className(node) == rttiName && match(*static_cast<const T*>(node))) {
                    ctx.note(std::format("{} found", rttiName), std::format("node {}, {}", i, node == tail ? "the tail" : "not the tail"));
                    return static_cast<const T*>(node);
                }
                node = node->next;
            }
            return nullptr;
        }

        Step checkInputQueue(Context& ctx)
        {
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            if (!queue) {
                return Step::fail("no input queue");
            }
            // a release of F13, which no control binds; a private-use character; a small mouse move; the right stick
            constexpr std::int32_t F13 = 0x64;
            constexpr float HELD = 0.375F;
            constexpr std::uint32_t CHAR = 0xE0B1;
            constexpr std::int32_t MOUSE_X = 7;
            constexpr std::int32_t MOUSE_Y = -5;
            constexpr float STICK_X = 0.125F;
            constexpr float STICK_Y = -0.25F;

            queue->AddButtonEvent(RE::INPUT_DEVICE::kKeyboard, 0, F13, 0.0F, HELD);
            const auto* button = findQueued<RE::ButtonEvent>(ctx, *queue, "ButtonEvent", [&](const RE::ButtonEvent& e) {
                return e.idCode == F13 && common::fEqual(e.heldDownSecs, HELD);
            });
            if (!button) {
                return Step::fail("AddButtonEvent queued no ButtonEvent of F13 held 0.375 s");
            }
            if (button->device.get() != RE::INPUT_DEVICE::kKeyboard || button->deviceID != 0 || !common::fEqual(button->value, 0.0F) ||
                button->eventType.get() != RE::INPUT_EVENT_TYPE::kButton) {
                return Step::fail("the queued ButtonEvent isn't the keyboard's 0 with value 0");
            }

            queue->AddCharEvent(CHAR);
            if (!findQueued<RE::CharacterEvent>(ctx, *queue, "CharacterEvent", [&](const RE::CharacterEvent& e) {
                    return e.charCode == CHAR;
                })) {
                return Step::fail("AddCharEvent queued no CharacterEvent of the probe's character");
            }

            queue->AddMouseMoveEvent(0, MOUSE_X, MOUSE_Y);
            const auto* mouse = findQueued<RE::MouseMoveEvent>(ctx, *queue, "MouseMoveEvent", [&](const RE::MouseMoveEvent& e) {
                return e.mouseInputX == MOUSE_X && e.mouseInputY == MOUSE_Y;
            });
            if (!mouse) {
                return Step::fail("AddMouseMoveEvent queued no MouseMoveEvent of (7, -5)");
            }
            if (mouse->device.get() != RE::INPUT_DEVICE::kMouse) {
                return Step::fail("the queued MouseMoveEvent isn't the mouse's");
            }

            // the device is the device manager's gamepad (VR 0x1BBA0A0 asks it), so it isn't compared
            queue->AddThumbstickEvent(0, RE::ThumbstickEvent::kRight, STICK_X, STICK_Y, RE::DIRECTION_VAL::kNone, RE::DIRECTION_VAL::kDown);
            const auto* stick = findQueued<RE::ThumbstickEvent>(ctx, *queue, "ThumbstickEvent", [&](const RE::ThumbstickEvent& e) {
                return common::fEqual(e.xValue, STICK_X) && common::fEqual(e.yValue, STICK_Y);
            });
            if (!stick) {
                return Step::fail("AddThumbstickEvent queued no ThumbstickEvent of (0.125, -0.25)");
            }
            if (stick->idCode != RE::ThumbstickEvent::kRight || stick->prevDir != RE::DIRECTION_VAL::kNone || stick->currDir != RE::DIRECTION_VAL::kDown) {
                return Step::fail("the queued ThumbstickEvent isn't the right stick turned down");
            }
            return Step::pass("each adder queued its event with the probe's values");
        }

        // ---- the menu cursor

        /**
         * The bounds SetCursorPos clamps one axis to, computed as the engine does (VR 0x219E350): the constraint
         * percentages cut into the range, in floats, truncated.
         */
        std::pair<std::int32_t, std::int32_t> cursorBounds(const std::int32_t a_min, const std::int32_t a_max, const float a_lowPct, const float a_highPct)
        {
            const auto range = static_cast<float>(a_max - a_min);
            const auto low = static_cast<std::int32_t>(range * a_lowPct + static_cast<float>(a_min));
            const auto high = static_cast<std::int32_t>(static_cast<float>(a_max) - range * a_highPct);
            return { low, high };
        }

        Step checkCursorPos(Context& ctx)
        {
            auto* cursor = RE::MenuCursor::GetSingleton();
            if (!cursor) {
                return Step::fail("no menu cursor");
            }
            const auto savedX = cursor->cursorPosX;
            const auto savedY = cursor->cursorPosY;
            const auto [lowX, highX] = cursorBounds(cursor->minCursorX, cursor->maxCursorX, cursor->leftConstraintPct, cursor->rightConstraintPct);
            const auto [lowY, highY] = cursorBounds(cursor->minCursorY, cursor->maxCursorY, cursor->topConstraintPct, cursor->bottomConstraintPct);
            ctx.note("bounds", std::format("x {}..{}, y {}..{}; at ({}, {})", lowX, highX, lowY, highY, savedX, savedY));
            if (lowX >= highX || lowY >= highY) {
                return Step::fail("the cursor's constraints leave no room");
            }
            const auto near1 = [](const std::int32_t a, const std::int32_t b) {
                return std::abs(a - b) <= 1;
            };

            const auto midX = (lowX + highX) / 2;
            const auto midY = (lowY + highY) / 2;
            cursor->SetCursorPos(midX, midY);
            const std::pair inside{ cursor->cursorPosX, cursor->cursorPosY };
            // outside the box on both axes, one each way: clamped to its edges
            cursor->SetCursorPos(lowX - 1000, highY + 1000);
            const std::pair outside{ cursor->cursorPosX, cursor->cursorPosY };
            cursor->SetCursorPos(savedX, savedY);
            ctx.note("placed", std::format("({}, {}) inside, ({}, {}) outside", inside.first, inside.second, outside.first, outside.second));
            if (inside.first != midX || inside.second != midY) {
                return Step::fail("SetCursorPos didn't place the cursor at a point inside its constraints");
            }
            if (!near1(outside.first, lowX) || !near1(outside.second, highY)) {
                return Step::fail("SetCursorPos didn't clamp a point outside the constraints to their edges");
            }
            return Step::pass();
        }

        // ---- UI messages

        Step checkBoolMessage(Context& ctx)
        {
            auto* queue = RE::UIMessageQueue::GetSingleton();
            if (!queue) {
                return Step::fail("no UI message queue");
            }
            // a name no menu has: the queue drops the message when it processes it
            const RE::BSFixedString name{ "REBenchNoMenu" };
            if (queue->HasMessage(name, RE::UI_MESSAGE_TYPE::kUpdate)) {
                return Step::fail("an update for the probe's name waits already");
            }
            RE::BSUIMessageData::SendUIBoolMessage(name, RE::UI_MESSAGE_TYPE::kUpdate, true);
            if (!queue->HasMessage(name, RE::UI_MESSAGE_TYPE::kUpdate)) {
                return Step::fail("HasMessage doesn't see the bool message");
            }
            // the message is its data (VR 0x20D99C0 makes a BSUIMessageData and sets its bool at 28)
            std::string found = "none";
            {
                RE::BSAutoLock lock{ queue->uiMessagesLock };
                for (const auto& message : queue->messages) {
                    const auto* entry = message.get();
                    if (!entry || entry->menu != name) {
                        continue;
                    }
                    const auto cls = className(entry);
                    const bool value = cls == "BSUIMessageData" && static_cast<const RE::BSUIMessageData*>(entry)->data.b;
                    found = std::format("{}, bool {}", cls, value);
                }
            }
            ctx.note("queued", found);
            return found == "BSUIMessageData, bool true" ? Step::pass() : Step::fail("the queued message isn't a BSUIMessageData carrying true");
        }

        // ---- Scaleform

        /**
         * A Scaleform string's data as the engine lays it out (DataDesc): the size, whose top bit caches "length is
         * size", a reference count, the bytes.
         */
        struct alignas(8) StringData
        {
            std::uint64_t size;
            std::int32_t refCount;
            char data[20];
        };

        static_assert(offsetof(StringData, data) == offsetof(RE::Scaleform::String::DataDesc, data));

        std::size_t lengthOf(StringData& a_data)
        {
            RE::Scaleform::String string;
            string.heapTypeBits = reinterpret_cast<std::uintptr_t>(&a_data);
            return string.GetLength();
        }

        Step checkScaleformString(Context& ctx)
        {
            constexpr auto CACHED = 0x8000000000000000ull;
            StringData ascii{ 5, 1, "bench" };
            StringData utf8{ 6, 1, "h\xC3\xA9llo" };
            // the cached flag set: the size is the answer, whatever the bytes
            StringData cached{ CACHED | 3, 1, "cached" };
            const auto asciiLength = lengthOf(ascii);
            const auto utf8Length = lengthOf(utf8);
            const auto cachedLength = lengthOf(cached);
            ctx.note("lengths",
                std::format("ascii {} (flag {}), utf-8 {} (flag {}), cached {}", asciiLength, (ascii.size & CACHED) != 0, utf8Length, (utf8.size & CACHED) != 0, cachedLength));
            if (asciiLength != 5 || utf8Length != 5 || cachedLength != 3) {
                return Step::fail("GetLength doesn't count UTF-8 characters, or ignores the cached flag");
            }
            if ((ascii.size & CACHED) == 0 || (utf8.size & CACHED) != 0) {
                return Step::fail("GetLength doesn't cache 'length is size' only where it is");
            }
            return Step::pass();
        }

        /**
         * Scaleform's MutexImpl as the engine reads it (VR DoLock 0x20C7F80, its unlock 0x20C8CE0, alike on every
         * runtime): a Win32 handle, whether it is a mutex (else a semaphore), the lock count.
         */
        struct MutexImpl
        {
            HANDLE handle;
            bool recursive;
            std::int32_t lockCount;
        };

        static_assert(offsetof(MutexImpl, lockCount) == 0xC);

        /**
         * Whether another thread can take the Win32 mutex now; it lets it go again when it could.
         */
        bool freeForAnotherThread(const HANDLE a_handle)
        {
            bool taken = false;
            std::thread other([&] {
                taken = WaitForSingleObject(a_handle, 0) == WAIT_OBJECT_0;
                if (taken) {
                    ReleaseMutex(a_handle);
                }
            });
            other.join();
            return taken;
        }

        Step checkScaleformMutex(Context& ctx)
        {
            MutexImpl impl{ CreateMutexW(nullptr, FALSE, nullptr), true, 0 };
            if (!impl.handle) {
                return Step::fail("CreateMutex failed");
            }
            // the mutex's waitable part has no handlers (10 null): the unlock then wakes nobody
            alignas(8) std::byte storage[sizeof(RE::Scaleform::Mutex)]{};
            *reinterpret_cast<MutexImpl**>(storage + offsetof(RE::Scaleform::Mutex, impl)) = &impl;
            auto* mutex = reinterpret_cast<RE::Scaleform::Mutex*>(storage);

            mutex->DoLock();
            mutex->DoLock();
            const auto twice = impl.lockCount;
            const bool freeWhileHeld = freeForAnotherThread(impl.handle);
            mutex->Unlock();
            const auto once = impl.lockCount;
            const bool freeOnceLeft = freeForAnotherThread(impl.handle);
            mutex->Unlock();
            const auto none = impl.lockCount;
            const bool freeAfter = freeForAnotherThread(impl.handle);
            CloseHandle(impl.handle);
            ctx.note("lock counts", std::format("{}, {}, {}; free to another thread: held {}, held once {}, after {}", twice, once, none, freeWhileHeld, freeOnceLeft, freeAfter));
            if (twice != 2 || once != 1 || none != 0) {
                return Step::fail("DoLock and Unlock don't count the locks");
            }
            if (freeWhileHeld || freeOnceLeft || !freeAfter) {
                return Step::fail("another thread can take the mutex while it is held, or can't after the last Unlock");
            }
            return Step::pass();
        }

        // ---- a menu of the probe's own

        /**
         * A menu that is never registered or shown, counting the engine's calls of OnMenuDisplayStateChanged.
         */
        class ProbeMenu : public RE::IMenu
        {
        public:
            void OnMenuDisplayStateChanged() override
            {
                ++displayChanges;
            }

            std::uint32_t displayChanges = 0;
        };

        /**
         * LoadMovieEx reads bFileUncacheOnMenuOpen:Interface through its own relocation: the same address must be
         * the setting the INI collection finds by that name.
         */
        std::optional<std::string> wrongUncacheSetting(Context& ctx)
        {
            const REL::Relocation<RE::Setting*> setting{ REL::VariantID(454316, 2667999, 0x38C3548) };
            auto* found = RE::GetINISetting("bFileUncacheOnMenuOpen:Interface");
            ctx.note("bFileUncacheOnMenuOpen", std::format("{} by name, {} by LoadMovieEx's ID", static_cast<void*>(found), static_cast<void*>(setting.get())));
            if (!found || found != setting.get()) {
                return std::string("LoadMovieEx's setting isn't bFileUncacheOnMenuOpen:Interface");
            }
            return std::nullopt;
        }

        Step checkProbeMenu(Context& ctx)
        {
            if (const auto wrong = wrongUncacheSetting(ctx)) {
                return Step::fail(*wrong);
            }
            auto* scaleform = RE::BSScaleformManager::GetSingleton();
            if (!scaleform) {
                return Step::fail("no Scaleform manager");
            }
            std::unique_ptr<ProbeMenu> menu{ new ProbeMenu() };
            const bool loaded = scaleform->LoadMovieEx(*menu, "Interface/FaderMenu.swf");
            // Scaleform's classes carry no RTTI in the exes: the movie is known by its definition's file
            const auto* definition = menu->uiMovie ? menu->uiMovie->GetMovieDef() : nullptr;
            const std::string url = definition && definition->GetFileURL() ? definition->GetFileURL() : "";
            ctx.note("movie", std::format("loaded {}, url {}", loaded, url));
            if (!loaded || !url.contains("FaderMenu")) {
                return Step::fail("LoadMovieEx didn't give the menu a movie of FaderMenu.swf");
            }

            // a change calls OnMenuDisplayStateChanged (slot 0A), the same value doesn't
            menu->SetMenuCanBeVisible(false);
            const auto hidden = std::pair{ menu->menuCanBeVisible, menu->displayChanges };
            menu->SetMenuCanBeVisible(false);
            const auto again = menu->displayChanges;
            menu->SetMenuCanBeVisible(true);
            const auto shown = std::pair{ menu->menuCanBeVisible, menu->displayChanges };
            ctx.note("display changes", std::format("hidden {} ({}), again {}, shown {} ({})", hidden.first, hidden.second, again, shown.first, shown.second));
            if (hidden.first || hidden.second != 1 || again != 1 || !shown.first || shown.second != 2) {
                return Step::fail("SetMenuCanBeVisible doesn't set the flag and call OnMenuDisplayStateChanged on a change only");
            }
            return Step::pass();
        }

        // ---- the UI's game colors

        /**
         * Counts the ApplyColorUpdateEvents it is sent.
         */
        class ColorSink : public RE::BSTEventSink<RE::ApplyColorUpdateEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::ApplyColorUpdateEvent&, RE::BSTEventSource<RE::ApplyColorUpdateEvent>*) override
            {
                ++events;
                return RE::BSEventNotifyControl::kContinue;
            }

            std::uint32_t events = 0;
        };

        Step checkGameColors(Context& ctx)
        {
            auto* source = RE::ApplyColorUpdateEvent::GetEventSource();
            auto* model = RE::GameUIModel::GetSingleton();
            if (!source || !model) {
                return Step::fail("no color event source or no GameUIModel");
            }
            // colors near the game's own; GameUIModel::SetGameColors puts the game's back after
            const auto color = RE::HUDMenuUtils::GetGameplayHUDColor();
            const auto background = RE::HUDMenuUtils::GetGameplayHUDBackgroundColor();
            RE::GameColorData colors{ color, color, color, color, color, background, background, background };
            ColorSink sink;
            source->RegisterSink(&sink);
            RE::BSGFxShaderFXTarget::SetGameColors(colors);
            const auto ours = sink.events;
            model->SetGameColors();
            const auto games = sink.events - ours;
            source->UnregisterSink(&sink);
            ctx.note("ApplyColorUpdateEvents", std::format("{} from the probe's call, {} from GameUIModel's", ours, games));
            return ours == 1 ? Step::pass() : Step::fail("BSGFxShaderFXTarget::SetGameColors sent no ApplyColorUpdateEvent");
        }

        // ---- Inventory3DManager

        Step checkInventory3DSetters(Context& ctx)
        {
            // a manager of the probe's own: both setters only write its members (VR 0x1307FF0, 0x1307FC0)
            alignas(16) std::byte storage[sizeof(RE::Inventory3DManager)]{};
            auto* manager = reinterpret_cast<RE::Inventory3DManager*>(storage);
            manager->SetModelScale(0.625F);
            const RE::NiPoint3 first{ 1.5F, -2.25F, 3.75F };
            manager->SetModelScreenPosition(first, true);
            const auto screen = manager->modelPositionInScreenCoords;
            const auto position = manager->modelPosition;
            manager->SetModelScreenPosition({ 4.0F, 5.0F, 6.0F }, false);
            const auto world = manager->modelPositionInScreenCoords;
            ctx.note("set", std::format("scale {}, ({}, {}, {}) screen {}, then screen {}", manager->modelScale, position.x, position.y, position.z, screen, world));
            if (!common::fEqual(manager->modelScale, 0.625F)) {
                return Step::fail("SetModelScale didn't set modelScale");
            }
            if (!common::fEqual(position.x, first.x) || !common::fEqual(position.y, first.y) || !common::fEqual(position.z, first.z) || !screen || world) {
                return Step::fail("SetModelScreenPosition didn't set the position and its screen-coordinates flag");
            }
            if (!common::fEqual(manager->modelPosition.z, 6.0F) || manager->useBoundForScale || manager->centerOnBoundCenter) {
                return Step::fail("SetModelScreenPosition touched another bit or kept the old position");
            }
            return Step::pass();
        }

        // ---- the Pip-Boy's open and close, counted at the functions' starts

        enum Watched : std::size_t
        {
            kEnableShader,
            kDisableShader,
            kCloseAnim,
            kEnd3D,
            kWatchCount
        };

        struct Watch
        {
            std::string_view binding;
            // the first whole instructions on 1.10.163, 1.10.984, 1.11.240 and VR
            std::array<std::string_view, 4> prologues;
        };

        constexpr std::array<Watch, kWatchCount> WATCHES{ {
            { "PipboyManager::EnablePipboyShader", { "48895C2408", "405356574883EC30", "405356574883EC30", "48895C2420" } },
            { "PipboyManager::DisablePipboyShader", { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
            { "PipboyManager::OnPipboyCloseAnim", { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
            { "Inventory3DManager::End3D", { "405356574883EC20", "48895C2418", "48895C2418", "405356574883EC20" } },
        } };

        /**
         * The address CL binds each watched function to: the same IDs as its header.
         */
        std::uintptr_t watchAddress(const std::size_t a_index)
        {
            switch (a_index) {
            case kEnableShader: {
                static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(157921, 2225484, 0xC34EC0) };
                return at.address();
            }
            case kDisableShader: {
                static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(662519, 2225485, 0xC35220) };
                return at.address();
            }
            case kCloseAnim: {
                static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1231000, 2225457, 0xC337A0) };
                return at.address();
            }
            default: {
                static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1512675, 2249086, 0x1307050) };
                return at.address();
            }
            }
        }

        struct WatchState
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uintptr_t> lastThis{ 0 };
            std::uintptr_t original = 0;
            bool tried = false;
            bool written = false;
            std::string failure;
        };

        std::array<WatchState, kWatchCount>& watches()
        {
            static std::array<WatchState, kWatchCount> states;
            return states;
        }

        using HookedFn = std::uintptr_t (*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);

        /**
         * The hook of WATCHES[I]: counts the call and its `this`, then calls on with every register argument (each
         * watched function takes only `this` and returns nothing).
         */
        template <std::size_t I>
        std::uintptr_t hooked(const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c, const std::uintptr_t d)
        {
            auto& state = watches()[I];
            state.calls.fetch_add(1);
            state.lastThis.store(a);
            return reinterpret_cast<HookedFn>(state.original)(a, b, c, d);
        }

        constexpr std::array<HookedFn, kWatchCount> HOOKS{ &hooked<0>, &hooked<1>, &hooked<2>, &hooked<3> };

        std::vector<std::uint8_t> fromHex(const std::string_view a_hex)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16)));
            }
            return bytes;
        }

        /**
         * Writes each watch's hook once a session, on the game thread; a hook not written keeps its failure.
         */
        void installWatches()
        {
            const std::size_t runtime = REL::Module::IsVR() ? 3 : REL::Module::IsAE() ? 2 : REL::Module::IsNG() ? 1 : 0;
            for (std::size_t i = 0; i < kWatchCount; ++i) {
                auto& state = watches()[i];
                if (state.tried) {
                    continue;
                }
                state.tried = true;
                const auto bytes = fromHex(WATCHES[i].prologues[runtime]);
                const auto hook = common::writeFunctionStartHook(watchAddress(i),
                    bytes,
                    reinterpret_cast<std::uintptr_t>(HOOKS[i]),
                    state.original,
                    WATCHES[i].binding,
                    common::HookMoment::WhileRunning);
                state.written = hook.written();
                state.failure = hook.failure();
            }
        }

        enum class CyclePhase : std::uint8_t
        {
            Start,
            Open,
            Close,
            Closedown,
            Settle,
        };

        struct CycleState
        {
            CyclePhase phase = CyclePhase::Start;
            std::uint32_t since = 0;
            std::uint32_t openedAt = 0;
            std::array<std::uint32_t, kWatchCount> atOpen{};
        };

        /**
         * What the counts say once the Pip-Boy is closed. OnPipboyCloseAnim runs from PlayPipboyCloseAnim on every
         * runtime and calls End3D on the manager's inv3DModelManager (at 40); InitPipboy calls EnablePipboyShader and
         * ClosedownPipboy DisablePipboyShader directly on VR and 1.10.163 (1.10.984 and 1.11.x inline Disable).
         */
        Step judgeCycle(Context& ctx, const CycleState& a_state)
        {
            auto* manager = RE::PipboyManager::GetSingleton();
            const auto self = reinterpret_cast<std::uintptr_t>(manager);
            const auto inventory = reinterpret_cast<std::uintptr_t>(&manager->inv3DModelManager);
            const auto& state = watches();
            for (std::size_t i = 0; i < kWatchCount; ++i) {
                ctx.note(std::string(WATCHES[i].binding),
                    std::format("{} calls ({} by the open), last this {}",
                        state[i].calls.load(),
                        a_state.atOpen[i],
                        state[i].lastThis.load() == (i == kEnd3D ? inventory : self) ? "right" : "other"));
            }
            const auto calledOn = [&](const std::size_t i, const std::uintptr_t a_this) {
                return state[i].calls.load() > 0 && state[i].lastThis.load() == a_this;
            };
            if (!calledOn(kCloseAnim, self)) {
                return Step::fail("PlayPipboyCloseAnim never reached OnPipboyCloseAnim's address on the manager");
            }
            if (!calledOn(kEnd3D, inventory)) {
                return Step::fail("OnPipboyCloseAnim never reached End3D's address on the manager's Inventory3DManager");
            }
            const bool direct = REL::Module::IsVR() || !REL::Module::IsNG();
            if (direct && (a_state.atOpen[kEnableShader] == 0 || !calledOn(kEnableShader, self))) {
                return Step::fail("opening the Pip-Boy never reached EnablePipboyShader's address");
            }
            if (direct && !calledOn(kDisableShader, self)) {
                return Step::fail("closing the Pip-Boy never reached DisablePipboyShader's address");
            }
            return Step::pass();
        }

        /**
         * Opens the Pip-Boy through its manager (PlayPipboyGenericOpenAnim without the animation: OnPipboyOpenAnim ->
         * InitPipboy, then kShow), closes it with PlayPipboyCloseAnim(true), then ends it with OnPipboyClosed where it
         * stays active (VR: S15/pause-and-resume needs an inactive Pip-Boy).
         */
        Step runPipboyCycle(Context& ctx)
        {
            constexpr std::uint32_t OPEN_FRAMES = 400;
            constexpr std::uint32_t SETTLE_FRAMES = 30;
            constexpr std::uint32_t CLOSE_FRAMES = 600;
            constexpr std::uint32_t RETRY = 60;
            auto& state = ctx.state<CycleState>();
            auto* manager = RE::PipboyManager::GetSingleton();
            const auto ui = RE::UI::GetSingleton();
            if (!manager || !ui) {
                return Step::fail("no Pip-Boy manager or UI");
            }
            const bool open = ui->GetMenuOpen("PipboyMenu");
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const CyclePhase a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
            };
            switch (state.phase) {
            case CyclePhase::Start:
                if (open || manager->QPipboyActive()) {
                    return Step::fail("the Pip-Boy is in use already");
                }
                installWatches();
                for (std::size_t i = 0; i < kWatchCount; ++i) {
                    if (!watches()[i].written) {
                        return Step::fail(std::format("{}'s counter not written: {}", WATCHES[i].binding, watches()[i].failure));
                    }
                    watches()[i].calls = 0;
                    watches()[i].lastThis = 0;
                }
                ctx.note("screen mask closed", RE::ImageSpaceEffectHDR::UsePipboyScreenMask() ? "true" : "false");
                // through the manager on every runtime: VR's kShow alone opens the menu with the manager inactive, and
                // then nothing reaches InitPipboy, PlayPipboyCloseAnim's OnPipboyCloseAnim or ClosedownPipboy
                manager->PlayPipboyGenericOpenAnim("PipboyMenu", "", true);
                enter(CyclePhase::Open);
                return Step::next();
            case CyclePhase::Open:
                if (!open) {
                    if (elapsed < OPEN_FRAMES) {
                        return Step::next();
                    }
                    enter(CyclePhase::Closedown);
                    state.openedAt = 0;
                    return Step::next();
                }
                if (state.openedAt == 0) {
                    state.openedAt = ctx.frame();
                }
                if (ctx.frame() - state.openedAt < SETTLE_FRAMES) {
                    return Step::next();
                }
                for (std::size_t i = 0; i < kWatchCount; ++i) {
                    state.atOpen[i] = watches()[i].calls.load();
                }
                ctx.note("screen mask open", RE::ImageSpaceEffectHDR::UsePipboyScreenMask() ? "true" : "false");
                ctx.note("manager active when open", manager->QPipboyActive() ? "true" : "false");
                manager->PlayPipboyCloseAnim(true);
                enter(CyclePhase::Close);
                return Step::next();
            case CyclePhase::Close:
                if (open) {
                    if (elapsed >= CLOSE_FRAMES) {
                        return Step::fail("the Pip-Boy didn't close");
                    }
                    if (elapsed % RETRY == RETRY - 1) {
                        REL::Module::IsVR() ? RE::UIMessageQueue::GetSingleton()->AddMessage("PipboyMenu", RE::UI_MESSAGE_TYPE::kHide) : manager->PlayPipboyCloseAnim(true);
                    }
                    return Step::next();
                }
                enter(CyclePhase::Closedown);
                return Step::next();
            case CyclePhase::Closedown:
                if (manager->QPipboyActive()) {
                    if (elapsed >= CLOSE_FRAMES) {
                        return Step::fail("the Pip-Boy stays active");
                    }
                    if (elapsed % RETRY == 1) {
                        manager->OnPipboyClosed();
                    }
                    return Step::next();
                }
                enter(CyclePhase::Settle);
                return Step::next();
            case CyclePhase::Settle:
                if (elapsed < RETRY) {
                    return Step::next();
                }
                if (state.openedAt == 0) {
                    return Step::fail(std::format("the Pip-Boy didn't open in {} frames", OPEN_FRAMES));
                }
                return judgeCycle(ctx, state);
            }
            return Step::fail("no such phase");
        }

        // ---- ScopeMenu's fade end

        /**
         * Shows ScopeMenu. Flat's starts invisible (its constructor, 1.11.240 0xAFC2A5) and a show without data leaves it so; a
         * show carrying 2 makes it visible at once (ProcessMessage 0xAFC870), as no fade is played. VR's is visible when shown.
         */
        std::optional<std::string> showScope(Context&)
        {
#ifdef ENABLE_FALLOUT_VR
            return re::showMenu("ScopeMenu");
#else
            RE::BSUIMessageData::SendUIUIntMessage(RE::ScopeMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, 2);
            return std::nullopt;
#endif
        }

        /**
         * With ScopeMenu shown: OnExitingFade makes it invisible (SetMenuCanBeVisible(false), VR 0xBC85FB) and lets its
         * imagespace modifier go; the scene's hide then closes it.
         */
        Step checkScopeExit(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::ScopeMenu>();
            if (!menu || className(menu.get()) != "ScopeMenu") {
                return Step::fail(std::format("the open menu is {}", className(menu.get())));
            }
            const bool before = menu->menuCanBeVisible;
            menu->OnExitingFade();
            const bool after = menu->menuCanBeVisible;
            ctx.note("can be visible", std::format("{} before, {} after; imagespace after {}", before, after, static_cast<const void*>(menu->imageSpaceModifier.get())));
            if (!before || after) {
                return Step::fail("OnExitingFade didn't make the shown menu invisible");
            }
            return menu->imageSpaceModifier ? Step::fail("OnExitingFade kept the imagespace modifier") : Step::pass();
        }

        // ---- LooksMenu's character presets

        /**
         * With the LooksMenu open on the player: CopyFromCharacterPreset copies another preset onto the edited actor
         * (VR 0xCF4200: the actor's copy from the preset NPC, then lastCharacterPreset and needsFullUpdate): the
         * player's NPC then has the preset's head parts.
         */
        Step checkCharacterPreset(Context& ctx)
        {
            auto* utils = RE::BGSChargenUtils::GetCurrent();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!utils || !utils->characterPresets || utils->characterPresets->size() < 2) {
                return Step::fail("no editor with two presets or more");
            }
            if (utils->targetActor != player) {
                return Step::fail("the editor doesn't edit the player");
            }
            const auto& presets = *utils->characterPresets;
            const auto index = static_cast<std::uint32_t>((utils->lastCharacterPreset + 1) % presets.size());
            auto* preset = presets[index];
            utils->CopyFromCharacterPreset(index);
            const auto parts = [](const RE::TESNPC* a_npc) {
                std::vector<const RE::BGSHeadPart*> list;
                if (a_npc) {
                    for (auto* part : a_npc->GetHeadParts(false)) {
                        list.push_back(part);
                    }
                }
                std::ranges::sort(list);
                return list;
            };
            const auto presetParts = parts(preset);
            const auto playerParts = parts(player->GetNPC());
            ctx.note("preset",
                std::format("{} of {}: last {}, full update {}; head parts {} preset, {} player",
                    index,
                    presets.size(),
                    utils->lastCharacterPreset,
                    utils->needsFullUpdate,
                    presetParts.size(),
                    playerParts.size()));
            if (utils->lastCharacterPreset != index || !utils->needsFullUpdate) {
                return Step::fail("CopyFromCharacterPreset didn't copy the preset (lastCharacterPreset, needsFullUpdate)");
            }
            if (!presetParts.empty() && presetParts != playerParts) {
                return Step::fail("the player's head parts aren't the preset's after the copy");
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("Sweep", "ui-input-queue", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSInputEventQueue's button, character, mouse-move and thumbstick adders queue their event: found in the queue's own list by RTTI and values",
        },
        checkInputQueue);

    REBENCH_PROBE("Sweep", "ui-cursor-pos", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "MenuCursor::SetCursorPos places the cursor inside its constraints and clamps a point outside them to their edges, as the engine computes them",
        },
        checkCursorPos);

    REBENCH_PROBE("Sweep", "ui-bool-message", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BSUIMessageData::SendUIBoolMessage queues a BSUIMessageData (RTTI) carrying the bool, which HasMessage sees",
        },
        checkBoolMessage);

    REBENCH_PROBE("Sweep", "ui-scaleform-string", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "Scaleform::String::GetLength on strings of the probe's own counts UTF-8 characters and keeps the cached flag",
        },
        checkScaleformString);

    REBENCH_PROBE("Sweep", "ui-scaleform-mutex", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "Scaleform::Mutex DoLock and Unlock on a mutex of the probe's own: the lock count, and another thread can't take the Win32 mutex while it is held",
        },
        checkScaleformMutex);

    REBENCH_PROBE("Sweep", "ui-probe-menu", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "a menu of the probe's own: LoadMovieEx gives it FaderMenu.swf's movie and reads bFileUncacheOnMenuOpen; SetMenuCanBeVisible calls "
                           "OnMenuDisplayStateChanged on a change only",
        },
        checkProbeMenu);

    REBENCH_PROBE("Sweep", "ui-game-colors", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSGFxShaderFXTarget::SetGameColors sends an ApplyColorUpdateEvent to a sink of the probe's; GameUIModel::SetGameColors puts the game's colors back",
        },
        checkGameColors);

    REBENCH_PROBE("Sweep", "ui-inventory3d-setters", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "Inventory3DManager::SetModelScale and SetModelScreenPosition on a manager of the probe's own set the scale, position and screen flag",
        },
        checkInventory3DSetters);

    REBENCH_PROBE("Sweep", "ui-pipboy-cycle", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1800,
            .description = "opens and closes the Pip-Boy with counters on EnablePipboyShader, DisablePipboyShader, OnPipboyCloseAnim and Inventory3DManager::End3D: "
                           "the engine reaches each address on the manager",
        },
        runPipboyCycle);

    REBENCH_PROBE("Sweep", "ui-scope-exit", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "shows ScopeMenu: OnExitingFade makes it invisible and lets its imagespace modifier go; then closed",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, { .menu = "ScopeMenu", .open = showScope, .check = checkScopeExit });
        });

    REBENCH_PROBE("Sweep", "ui-character-preset", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "LooksMenu on the player (slm player): CopyFromCharacterPreset copies the next preset, its head parts onto the player's NPC",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "LooksMenu",
                    .open = [](Context&) -> std::optional<std::string> {
                        RE::Console::ExecuteCommand("slm player");
                        return std::nullopt;
                    },
                    .check = checkCharacterPreset });
        });
}
