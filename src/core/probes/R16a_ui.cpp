// Round 16a (r16a), ui: the UI bindings still `checked`: Scaleform's AS2 strings and display objects, UI::ProcessMessages'
// menu stack lock and the event queue call F4SE patches, the console's pick, the barter, workbench, holotape and
// level-up paths, the HUD's quick container, the Pip-Boy's item rows, and LostDevice / System::Destroy in sandboxes.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <vector>

#include "core/game/GameUtils.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"
#include "core/re/RayTarget.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_ui
{
    namespace
    {
        using namespace d_common;
        using RE::Scaleform::GFx::Value;

        /**
         * Where a reference placed in front of the player goes: a_distance units along its heading, on its floor.
         */
        RE::NiPoint3 inFront(const float a_distance)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto position = player->data.location;
            position.x += std::sin(player->data.angle.z) * a_distance;
            position.y += std::cos(player->data.angle.z) * a_distance;
            return position;
        }

        /**
         * Deletes a reference the probe placed, and forgets its handle.
         */
        void deleteOwn(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        /**
         * The module code at a_target belongs to, following up to four jump stubs (E9 rel32, FF 25 [rip]); "the exe" for
         * the game's own code, empty when it ends in memory no module owns.
         */
        std::string moduleAt(std::uintptr_t a_target)
        {
            for (int hop = 0; hop < 5 && a_target; ++hop) {
                HMODULE module = nullptr;
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(a_target), &module) &&
                    module) {
                    if (reinterpret_cast<std::uintptr_t>(module) == REL::Module::get().base()) {
                        return "the exe";
                    }
                    char name[MAX_PATH]{};
                    GetModuleFileNameA(module, name, MAX_PATH);
                    const std::string path(name);
                    return path.substr(path.find_last_of("\\/") + 1);
                }
                MEMORY_BASIC_INFORMATION info{};
                if (!VirtualQuery(reinterpret_cast<const void*>(a_target), &info, sizeof(info)) || info.State != MEM_COMMIT) {
                    return {};
                }
                const auto* stub = reinterpret_cast<const std::uint8_t*>(a_target);
                std::int32_t rel = 0;
                if (stub[0] == 0xE9) {
                    std::memcpy(&rel, stub + 1, sizeof(rel));
                    a_target = a_target + 5 + rel;
                } else if (stub[0] == 0xFF && stub[1] == 0x25) {
                    std::memcpy(&rel, stub + 2, sizeof(rel));
                    std::memcpy(&a_target, reinterpret_cast<const void*>(a_target + 6 + rel), sizeof(a_target));
                } else {
                    return {};
                }
            }
            return {};
        }

        /**
         * Where the E8 call at a_site goes now; 0 when there is no call there.
         */
        std::uintptr_t callTarget(const std::uintptr_t a_site)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site);
            if (!a_site || code[0] != 0xE8) {
                return 0;
            }
            std::int32_t rel = 0;
            std::memcpy(&rel, code + 1, sizeof(rel));
            return a_site + 5 + rel;
        }

        /**
         * A watch on a bound function's start (a RelocationID or a VariantID), with its first whole instructions per
         * runtime (og, ng, ae, vr).
         */
        template <class ID>
        re::WatchSpec startSpec(std::string_view a_binding, const ID a_id, std::array<std::string_view, 4> a_prologues)
        {
            const REL::Relocation<std::uintptr_t> at{ a_id };
            return { .binding = a_binding, .function = at.address(), .prologues = a_prologues };
        }

        template <class T>
        RE::Scaleform::Ptr<T> openMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<T>() ? ui->GetMenu<T>() : nullptr;
        }

        /**
         * Asks the game to hide a menu every 60 frames while it is open; true once it is closed.
         */
        bool closed(const std::string_view a_menu, const std::uint32_t a_elapsed)
        {
            const RE::BSFixedString name{ a_menu };
            if (!RE::UI::GetSingleton()->GetMenuOpen(name)) {
                return true;
            }
            if (a_elapsed % 60 == 0) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(name, RE::UI_MESSAGE_TYPE::kHide);
            }
            return false;
        }
    }

    // ------------------------------------------------------------------------------------------------------------------
    // ui-gfx-strings: Scaleform's AS2 string functions on a movie's string manager, and GetDisplayObject on a display list

    namespace
    {
        /**
         * A menu on the stack with a movie, HUDMenu first: the stack copied under the engine's menu stack lock.
         */
        RE::Scaleform::Ptr<RE::IMenu> menuWithMovie()
        {
            auto* ui = RE::UI::GetSingleton();
            if (auto hud = ui->GetMenu(RE::BSFixedString("HUDMenu")); hud && hud->uiMovie && hud->OnStack()) {
                return hud;
            }
            std::vector<RE::Scaleform::Ptr<RE::IMenu>> stack;
            {
                const RE::BSAutoReadLock lock{ RE::UI::GetMenuStackRWLock() };
                for (const auto& menu : ui->GetMember(&RE::UI::menuStack)) {
                    stack.push_back(menu);
                }
            }
            for (auto& menu : stack | std::views::reverse) {
                if (menu && menu->uiMovie) {
                    return menu;
                }
            }
            return nullptr;
        }

        std::string nodeText(const RE::Scaleform::GFx::ASStringNode* a_node)
        {
            return a_node && a_node->data ? std::string(a_node->data, a_node->size) : std::string("(none)");
        }

        /**
         * CreateStringNode(text, length) against the manager's interning (the one-argument CreateStringNode gives the same
         * node for the same text), GetLength / GetCharAt against the text's UTF-8 characters, SubstringNode against the
         * node of the substring and the manager's own empty node (VR 0x2236D10: start == end gives manager + 0x40).
         */
        void checkStrings(Context& ctx, RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            using namespace RE::Scaleform::GFx;
            auto* root = a_movie.asMovieRoot.get();
            auto* manager = root ? root->GetStringManager() : nullptr;
            if (!manager) {
                a_wrong.emplace_back("the movie has no string manager");
                return;
            }
            // the movie's own AS3 string "abc": a managed value holding the node, alive until this function returns
            Value own;
            root->CreateString(&own, "abc");

            auto* abc = manager->CreateStringNode("abcdef", 3);
            auto* interned = manager->CreateStringNode("abc");
            ctx.note("CreateStringNode(\"abcdef\", 3)", std::format("{} ({} bytes), the same node as \"abc\": {}", nodeText(abc), abc ? abc->size : 0, abc == interned));
            if (!abc || abc->manager != manager || abc->size != 3 || nodeText(abc) != "abc" || abc->data[3] != '\0') {
                a_wrong.emplace_back("CreateStringNode(\"abcdef\", 3) isn't a node of \"abc\" of the manager");
                return;
            }
            if (abc != interned) {
                a_wrong.emplace_back("CreateStringNode(\"abcdef\", 3) isn't the manager's node of \"abc\" (no interning)");
            }
            if (own.IsString()) {
                ctx.note("the movie's own \"abc\"", own.GetString() == abc->data ? "the same node" : "another node");
            }

            ASConstString text{};
            text.node = abc;
            const auto length = text.GetLength();
            const std::array chars{ text.GetCharAt(0), text.GetCharAt(1), text.GetCharAt(2) };
            ctx.note("GetLength / GetCharAt(0..2)", std::format("{} / {:#x} {:#x} {:#x}", length, chars[0], chars[1], chars[2]));
            if (length != 3 || chars[0] != 'a' || chars[1] != 'b' || chars[2] != 'c') {
                a_wrong.emplace_back("GetLength / GetCharAt don't read \"abc\"");
            }
            auto* bc = text.SubstringNode(1, 3);
            auto* empty = text.SubstringNode(1, 1);
            const auto* ownEmpty = reinterpret_cast<const ASStringNode*>(reinterpret_cast<const std::byte*>(manager) + 0x40);
            ctx.note("SubstringNode(1, 3) / (1, 1)", std::format("{} / {} bytes, the manager's empty node: {}", nodeText(bc), empty ? empty->size : 0, empty == ownEmpty));
            if (!bc || bc != manager->CreateStringNode("bc") || nodeText(bc) != "bc") {
                a_wrong.emplace_back("SubstringNode(1, 3) of \"abc\" isn't the node of \"bc\"");
            }
            if (empty != ownEmpty || empty->size != 0) {
                a_wrong.emplace_back("SubstringNode(1, 1) isn't the manager's empty node");
            }

            // two bytes of UTF-8 for one character: lengths and indices count characters, not bytes
            static constexpr char UTF8[] = "a\xC3\xA9z";
            auto* accented = manager->CreateStringNode(UTF8, 3);
            ASConstString wide{};
            wide.node = accented;
            const auto wideLength = accented ? wide.GetLength() : 0;
            const auto e = accented ? wide.GetCharAt(1) : 0;
            auto* tail = accented ? wide.SubstringNode(1, 2) : nullptr;
            ctx.note("\"a\\xC3\\xA9\": size / GetLength / GetCharAt(1) / SubstringNode(1, 2) size",
                std::format("{} / {} / {:#x} / {}", accented ? accented->size : 0, wideLength, e, tail ? tail->size : 0));
            if (!accented || accented->size != 3 || wideLength != 2 || e != 0xE9 || !tail || tail->size != 2 || std::memcmp(tail->data, "\xC3\xA9", 2) != 0) {
                a_wrong.emplace_back("GetLength / GetCharAt / SubstringNode don't count a two-byte UTF-8 character as one");
            }
        }

        /**
         * The number of children an AS3 display object container has, 0 for anything else.
         */
        std::int32_t childCount(const Value& a_object)
        {
            Value count;
            if (!a_object.IsDisplayObject() || !a_object.GetMember("numChildren", &count)) {
                return 0;
            }
            return count.IsNumber() ? static_cast<std::int32_t>(count.GetNumber())
                   : count.IsInt()  ? count.GetInt()
                   : count.IsUInt() ? static_cast<std::int32_t>(count.GetUInt())
                                    : 0;
        }

        /**
         * GetDisplayObject of a root, a child and a grandchild of a movie's display list: three different GFx objects, the
         * child holding the root's and the grandchild the child's where the engine's parent walk reads the parent.
         * Scaleform's classes have no RTTI in the game, so the tree is the independent check.
         */
        void checkDisplayObjects(Context& ctx, RE::Scaleform::GFx::Movie& a_movie, std::vector<std::string>& a_wrong)
        {
            Value root;
            if (!a_movie.GetVariable(&root, "root") || !root.IsDisplayObject()) {
                a_wrong.emplace_back("the movie has no root display object");
                return;
            }
            Value child;
            Value grandchild;
            bool found = false;
            for (std::int32_t i = 0; i < childCount(root) && !found; ++i) {
                Value candidate;
                const Value index(static_cast<double>(i));
                if (!root.Invoke("getChildAt", &candidate, &index, 1) || !candidate.IsDisplayObject()) {
                    continue;
                }
                for (std::int32_t j = 0; j < childCount(candidate) && !found; ++j) {
                    Value inner;
                    const Value innerIndex(static_cast<double>(j));
                    if (candidate.Invoke("getChildAt", &inner, &innerIndex, 1) && inner.IsDisplayObject()) {
                        child = candidate;
                        grandchild = inner;
                        found = true;
                    }
                }
            }
            if (!found) {
                a_wrong.emplace_back("the movie's root has no grandchild display object");
                return;
            }
            const RE::BSGFxDisplayObject rootObject(root);
            const RE::BSGFxDisplayObject childObject(child);
            const RE::BSGFxDisplayObject grandchildObject(grandchild);
            const auto* r = reinterpret_cast<const std::byte*>(rootObject.GetDisplayObject());
            const auto* c = reinterpret_cast<const std::byte*>(childObject.GetDisplayObject());
            const auto* g = reinterpret_cast<const std::byte*>(grandchildObject.GetDisplayObject());
            ctx.note("display objects root / child / grandchild",
                std::format("{:p} / {:p} / {:p}", static_cast<const void*>(r), static_cast<const void*>(c), static_cast<const void*>(g)));
            if (!r || !c || !g || r == c || c == g || r == g) {
                a_wrong.emplace_back("GetDisplayObject gave no object, or the same one for two display objects");
                return;
            }
            // the engine's own parent walk over these objects (BSGFxShaderFXTarget::ShouldProvideQuads, OG 1567406, all four
            // runtimes) reads the parent at +0x38
            constexpr std::size_t PARENT = 0x38;
            const void* childParent = nullptr;
            const void* grandchildParent = nullptr;
            std::memcpy(&childParent, c + PARENT, sizeof(childParent));
            std::memcpy(&grandchildParent, g + PARENT, sizeof(grandchildParent));
            ctx.note("parents at +0x38 of child / grandchild", std::format("{:p} / {:p}", childParent, grandchildParent));
            if (childParent != r || grandchildParent != c) {
                a_wrong.emplace_back("the objects GetDisplayObject gave don't hold their parents' objects where the engine's parent walk reads them");
            }
        }

        Step gfxStrings(Context& ctx)
        {
            const auto menu = menuWithMovie();
            if (!menu) {
                return Step::fail("no menu on the stack has a movie");
            }
            ctx.note("menu", className(menu.get()));
            std::vector<std::string> wrong;
            checkStrings(ctx, *menu->uiMovie, wrong);
            checkDisplayObjects(ctx, *menu->uiMovie, wrong);
            if (!wrong.empty()) {
                std::string all;
                for (const auto& line : wrong) {
                    all += (all.empty() ? "" : "; ") + line;
                }
                return Step::fail(all);
            }
            return Step::pass("the AS2 string functions intern, count and cut UTF-8 as the manager does; GetDisplayObject gives the display list's objects");
        }
    }

    REBENCH_PROBE("R16a", "ui-gfx-strings", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "on an open menu's movie: ASStringManager::CreateStringNode(text, length) against the manager's interning, ASConstString::GetLength / "
                           "GetCharAt / SubstringNode against ASCII and two-byte UTF-8 text and the manager's empty node; BSGFxDisplayObject::GetDisplayObject "
                           "of a root, child and grandchild against the parent pointer the engine's own parent walk reads (+0x38)",
        },
        gfxStrings);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-process-messages: UI::ProcessMessages' menu stack lock and its event queue call, which F4SE redirects

    namespace
    {
        /**
         * ProcessMessages' first call, LockForWrite of the menu stack lock: +0x62 on the flat games, +0x64 on VR.
         */
        re::WatchSpec stackLockSpec()
        {
            const auto start = RE::HookSites::UIProcessEventQueue.function.address();
            const REL::Relocation<std::uintptr_t> lockForWrite{ REL::RelocationID(336186, 2267898) };
            return { .binding = "UI::GetMenuStackRWLock", .function = lockForWrite.address(), .site = start ? start + (REL::Module::IsVR() ? 0x64 : 0x62) : 0 };
        }

        re::WatchSpec queueSiteSpec()
        {
            const auto& site = RE::HookSites::UIProcessEventQueue;
            return { .binding = "HookSites::UIProcessEventQueue", .function = site.callee(), .site = site.address() };
        }

        re::WatchSpec queueCalleeSpec()
        {
            return { .binding = "ProcessEventQueue_Internal",
                .function = RE::HookSites::UIProcessEventQueue.callee(),
                .prologues = { "33C04889410C", "33C04889410C", "33C04889410C", "33C04889410C" } };
        }

        /**
         * The queue the engine passes at the site: the `mov rcx, [rip + disp]` right before the call, read off the code.
         */
        std::uint64_t queueAtSite(const std::uintptr_t a_site)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site - 7);
            if (!a_site || code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x0D) {
                return 0;
            }
            std::int32_t disp = 0;
            std::memcpy(&disp, code + 3, sizeof(disp));
            return *reinterpret_cast<const std::uint64_t*>(a_site + disp);
        }

        struct ProcessMessagesRun
        {
            std::uint32_t thread = 0;
            std::uint64_t queue = 0;
            bool untouched = false;
            std::string redirectedTo;
            std::vector<re::WatchSpec> specs;
            std::vector<re::Watch*> watches;
        };

        Step processMessages(Context& ctx)
        {
            auto& run = ctx.state<ProcessMessagesRun>();
            if (ctx.step() == 0) {
                const auto& site = RE::HookSites::UIProcessEventQueue;
                run.thread = GetCurrentThreadId();
                run.queue = queueAtSite(site.address());
                // before the bench's watch goes on the site: the game's call, or another plugin's (F4SE's UI task hook)
                run.untouched = site.Verify();
                run.redirectedTo = run.untouched ? "the callee" : moduleAt(callTarget(site.address()));
                ctx.note("the event queue call before the watch",
                    run.untouched ? "calls the callee" : "redirected to " + (run.redirectedTo.empty() ? "memory no module owns" : run.redirectedTo));
                ctx.note("the queue the site loads", std::format("{:#x}", run.queue));
                if (!run.queue) {
                    return Step::fail("no `mov rcx, [queue]` before the event queue call: the site isn't where CL says");
                }
                run.specs = { stackLockSpec(), queueSiteSpec(), queueCalleeSpec() };
                run.watches = installAll(ctx, run.specs);
                for (auto* watch : run.watches) {
                    watch->clear();
                }
                return Step::next();
            }
            if (ctx.step() < 60) {
                return Step::next();
            }
            const auto* lock = &RE::UI::GetMenuStackRWLock();
            // the thread is noted, not judged: VR's main menu runs ProcessMessages on a thread other than the bench's frame
            for (std::size_t i = 0; i < 2; ++i) {
                const auto calls = run.watches[i]->recent();
                const auto own = std::ranges::count_if(calls, [&](const re::WatchCall& a_call) {
                    return a_call.thread == run.thread;
                });
                ctx.note(std::string(run.specs[i].binding) + " on the bench's frame thread", std::format("{} of {} calls", own, calls.size()));
            }
            const auto lockCheck = argIs(0, lock, "UI::GetMenuStackRWLock()");
            const auto queueCheck = argIs(0, reinterpret_cast<const void*>(run.queue), "the queue the site loads");
            if (const auto why = firstOf({
                    judge(ctx, run.specs[0], *run.watches[0], lockCheck),
                    judge(ctx, run.specs[1], *run.watches[1], queueCheck),
                    judge(ctx, run.specs[2], *run.watches[2], queueCheck),
                })) {
                return Step::fail(*why);
            }
            // each frame's site call reaches the bound callee with the same queue (through F4SE's hook where it has one)
            const auto calleeCalls = run.watches[2]->recent();
            for (const auto& call : run.watches[1]->recent()) {
                if (std::ranges::none_of(calleeCalls, [&](const re::WatchCall& a_callee) {
                        return a_callee.frame == call.frame;
                    })) {
                    return Step::fail(std::format("the site's call in frame {} never reached ProcessEventQueue_Internal", call.frame));
                }
            }
            const auto chained = re::chainedTarget(run.specs[1].site);
            ctx.note("the site's watch calls on to", chained == run.specs[1].function ? "the callee" : moduleAt(chained));
            return Step::pass("ProcessMessages locks UI::GetMenuStackRWLock for write; its event queue call reaches ProcessEventQueue_Internal with the queue it loads");
        }
    }

    REBENCH_PROBE("R16a", "ui-process-messages", Safety::Safe,
        {
            .kind = Kind::Hook,
            .frameBudget = 80,
            .description = "watches UI::ProcessMessages' LockForWrite call (its argument is UI::GetMenuStackRWLock), HookSites::UIProcessEventQueue (chained "
                           "onto F4SE's UI task hook where it is there; its argument is the queue the code loads) and ProcessEventQueue_Internal's start "
                           "(reached in the same frames with the same queue); the calls' thread noted",
        },
        processMessages);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-console-pick: CalculateConsolePickRefs picks at the screen centre while the console is closed (OG 46678)

    namespace
    {
        /**
         * A container of the game's data, for a cell with none to copy: its bounds' middle at a_point, heading 0.
         */
        RE::ObjectRefHandle placeAnyContainerAt(const RE::NiPoint3& a_point)
        {
            for (auto* container : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectCONT>()) {
                if (!container) {
                    continue;
                }
                const auto& bounds = container->boundData;
                if (bounds.boundMax.x - bounds.boundMin.x < 20 || bounds.boundMax.z - bounds.boundMin.z < 20) {
                    continue;
                }
                const RE::NiPoint3 middle{ (bounds.boundMin.x + bounds.boundMax.x) / 2.0f,
                    (bounds.boundMin.y + bounds.boundMax.y) / 2.0f,
                    (bounds.boundMin.z + bounds.boundMax.z) / 2.0f };
                return f4cf::game::placeInWorld(*container, a_point - middle, 0.0f);
            }
            return {};
        }

        struct PickRun
        {
            RE::ObjectRefHandle placed;
            std::uint32_t since = 0;
            std::uint32_t calls = 0;
        };

        Step consolePick(Context& ctx)
        {
            auto& run = ctx.state<PickRun>();
            if (ctx.step() == 0) {
                if (RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(RE::Console::MENU_NAME))) {
                    return Step::fail("the console is open: the pick would follow its cursor");
                }
                auto* camera = RE::Main::WorldRootCamera();
                if (!camera) {
                    return Step::fail("no world camera");
                }
                // on the world camera's own ray (row 0 of its rotation, as S19's view-caster-pick), 150 units out
                const auto& world = camera->world;
                const RE::NiPoint3 along{ world.rotate.entry[0][0], world.rotate.entry[0][1], world.rotate.entry[0][2] };
                const auto point = world.translate + along * 150.0f;
                run.placed = re::placeContainerAt(point);
                if (!run.placed) {
                    run.placed = placeAnyContainerAt(point);
                }
                const auto reference = run.placed ? run.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no container was placed");
                }
                ctx.ownRef(reference->GetFormID());
                ctx.note("container", std::format("{:08X} at {:.0f} {:.0f} {:.0f}", reference->GetFormID(), point.x, point.y, point.z));
                run.since = ctx.frame();
                return Step::next();
            }
            const auto reference = run.placed ? run.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the container is gone");
            }
            if (!reference->Get3D() || ctx.frame() - run.since < 10) {
                if (ctx.frame() - run.since < 300) {
                    return Step::next();
                }
                deleteOwn(ctx, run.placed);
                return Step::fail("the container's 3D never loaded");
            }
            RE::Console::CalculateConsolePickRefs();
            ++run.calls;
            const auto& picks = RE::Console::GetPickRefs();
            const bool picked = std::ranges::find(picks, run.placed) != picks.end();
            if (!picked && run.calls < 120) {
                return Step::next();
            }
            std::string listed;
            for (const auto& handle : picks) {
                const auto pick = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                listed += pick ? std::format("{:08X} ", pick->GetFormID()) : "none ";
            }
            ctx.note("picks", std::format("{} after {} calls: {}", picks.size(), run.calls, listed));
            const auto index = RE::Console::GetCurrentPickIndex();
            ctx.note("current pick index", std::to_string(index));
            deleteOwn(ctx, run.placed);
            if (!picked) {
                return Step::fail("CalculateConsolePickRefs never listed the container on the camera's ray");
            }
            if (index < -1 || index >= static_cast<std::int32_t>(picks.size())) {
                return Step::fail("the current pick index is outside the pick list");
            }
            return Step::pass("CalculateConsolePickRefs lists the container on the world camera's ray in the console's pick list");
        }
    }

    REBENCH_PROBE("R16a", "ui-console-pick", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 460,
            .description = "Console::CalculateConsolePickRefs with the console closed picks at the screen centre: a container the probe places 150 units out on "
                           "the world camera's ray is in Console::GetPickRefs",
        },
        consolePick);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-barter: OpenBarterMenu queues BarterMenu with the vendor's handle (OG 1391806)

    namespace
    {
        /**
         * A faction with a merchant container (a vendor faction), null when the game's data has none.
         */
        RE::TESFaction* vendorFaction()
        {
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                if (faction && faction->vendorData.merchantContainer) {
                    return faction;
                }
            }
            return nullptr;
        }

        struct BarterRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::ObjectRefHandle settler;
            std::optional<Step> outcome;
        };

        Step barter(Context& ctx)
        {
            auto& run = ctx.state<BarterRun>();
            const auto elapsed = ctx.frame() - run.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step a_step) {
                run.outcome = std::move(a_step);
                return enter(3);
            };
            const auto reference = run.settler ? run.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            switch (run.phase) {
            case 0:
                if (openMenu<RE::BarterMenu>()) {
                    return Step::fail("BarterMenu is open already");
                }
                run.settler = placeSettler(ctx);
                return run.settler ? enter(1) : Step::fail("no settler was placed");
            case 1:
                if (!actor || !actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                    return elapsed < 300 ? Step::next() : end(Step::fail("the settler never loaded"));
                }
                if (auto* faction = vendorFaction()) {
                    actor->SetFactionRank(faction, 0);
                    ctx.note("vendor faction", std::format("{:08X}, its chest {:08X}", faction->GetFormID(), faction->vendorData.merchantContainer->GetFormID()));
                }
                RE::BarterMenu::OpenBarterMenu(*actor);
                return enter(2);
            case 2: {
                const auto menu = openMenu<RE::BarterMenu>();
                if (!menu || elapsed < 30) {
                    return elapsed < 400 ? Step::next() : end(Step::fail("OpenBarterMenu opened no BarterMenu"));
                }
                const auto vendor = menu->vendorActor ? menu->vendorActor.get() : RE::NiPointer<RE::TESObjectREFR>();
                const auto chest = menu->vendorChestRef ? menu->vendorChestRef.get() : RE::NiPointer<RE::TESObjectREFR>();
                ctx.note("menu / vendor / its chest",
                    std::format("{} / {} / {}",
                        className(menu.get()),
                        vendor ? std::format("{:08X}", vendor->GetFormID()) : "none",
                        chest ? std::format("{:08X}", chest->GetFormID()) : "none"));
                if (className(menu.get()) != "BarterMenu") {
                    return end(Step::fail("the open BarterMenu isn't a BarterMenu by its RTTI"));
                }
                if (menu->vendorActor != run.settler) {
                    return end(Step::fail("BarterMenu's vendor isn't the settler OpenBarterMenu was given"));
                }
                return end(Step::pass("OpenBarterMenu opens BarterMenu with the settler as its vendor"));
            }
            default:
                if (!closed(RE::BarterMenu::MENU_NAME, elapsed)) {
                    return elapsed < 600 ? Step::next() : Step::fail("BarterMenu didn't close");
                }
                removeSettler(ctx, run.settler);
                return *run.outcome;
            }
        }
    }

    REBENCH_PROBE("R16a", "ui-barter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1400,
            .description = "BarterMenu::OpenBarterMenu on a settler of the probe's own (in a vendor faction): BarterMenu opens, a BarterMenu by its RTTI, with the "
                           "settler's handle as vendorActor; closed and the settler removed after",
        },
        barter);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-workbench-shared: BuildSharedContainer watched while a workbench's menu opens (OG 589226)

    namespace
    {
        constexpr RE::TESFormID CHEMISTRY_BENCH = 0x12F2F5;

        re::WatchSpec sharedContainerSpec()
        {
            return startSpec("WorkbenchMenuBase::BuildSharedContainer", REL::RelocationID(589226, 2224943), { "4055535657", "48894C2408", "48894C2408", "4055535657" });
        }

        /**
         * The open workbench menu: ExamineMenu, or CookingMenu (an ExamineMenu) for an alchemy or cooking bench.
         */
        RE::Scaleform::Ptr<RE::ExamineMenu> workbenchMenu()
        {
            if (auto examine = openMenu<RE::ExamineMenu>()) {
                return examine;
            }
            const auto cooking = openMenu<RE::CookingMenu>();
            return RE::Scaleform::Ptr<RE::ExamineMenu>{ cooking.get() };
        }

        struct WorkbenchRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            bool updated = false;
            RE::ObjectRefHandle bench;
            re::Watch* watch = nullptr;
            std::optional<Step> outcome;
        };

        Step workbenchShared(Context& ctx)
        {
            auto& run = ctx.state<WorkbenchRun>();
            const auto elapsed = ctx.frame() - run.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step a_step) {
                run.outcome = std::move(a_step);
                return enter(3);
            };
            const auto bench = run.bench ? run.bench.get() : RE::NiPointer<RE::TESObjectREFR>();
            switch (run.phase) {
            case 0: {
                if (workbenchMenu()) {
                    return Step::fail("a workbench menu is open already");
                }
                auto* form = RE::TESForm::GetFormByID<RE::TESFurniture>(CHEMISTRY_BENCH);
                if (!form || form->wbData.type != RE::WorkbenchData::Type::kAlchemy) {
                    auto& furniture = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>();
                    const auto found = std::ranges::find_if(furniture, [](RE::TESFurniture* a_form) {
                        return a_form && a_form->wbData.type == RE::WorkbenchData::Type::kAlchemy;
                    });
                    form = found != furniture.end() ? *found : nullptr;
                }
                if (!form) {
                    return Step::fail("there is no alchemy workbench");
                }
                run.watch = &re::installWatch(sharedContainerSpec());
                if (!run.watch->written()) {
                    return Step::fail("no hook: " + run.watch->failure());
                }
                run.watch->clear();
                // what the menu holds once the call returned, read on the calling thread
                keepText(*run.watch, [](const re::WatchCall& a_call) {
                    const auto* menu = reinterpret_cast<const RE::WorkbenchMenuBase*>(a_call.args[0]);
                    return std::format("{}|{}|{:x}",
                        className(menu),
                        menu ? className(menu->sharedContainerRef.get()) : "none",
                        menu ? reinterpret_cast<std::uintptr_t>(menu->workbenchContainerRef.get()) : 0);
                });
                run.bench = f4cf::game::placeInWorld(*form, inFront(200.0f), RE::PlayerCharacter::GetSingleton()->data.angle.z);
                const auto placed = run.bench ? run.bench.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the workbench wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                ctx.note("workbench", std::format("{:08X}", form->GetFormID()));
                return enter(1);
            }
            case 1:
                if (!bench || !bench->Get3D()) {
                    return elapsed < 300 ? Step::next() : end(Step::fail("the workbench's 3D never loaded"));
                }
                RE::UIUtils::ShowCraftingMenu(bench.get());
                return enter(2);
            case 2: {
                const auto menu = workbenchMenu();
                if (!menu || elapsed < 30) {
                    return elapsed < 400 ? Step::next() : end(Step::fail("ShowCraftingMenu opened no workbench menu"));
                }
                ctx.note("menu", className(menu.get()));
                // the opening may not rebuild the shared container: UpdateOptimizedAutoBuildInv (tested) calls it
                if (run.watch->calls() == 0 && !run.updated) {
                    run.updated = true;
                    menu->UpdateOptimizedAutoBuildInv();
                }
                ctx.note("rebuilt", run.updated ? "by UpdateOptimizedAutoBuildInv" : "while the menu opened");
                const auto* open = menu.get();
                const auto benchAt = std::format("{:x}", reinterpret_cast<std::uintptr_t>(bench.get()));
                if (const auto why = judge(ctx, sharedContainerSpec(), *run.watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                        if (reinterpret_cast<const void*>(a_call.args[0]) != open) {
                            return std::format("`this` is {:#x}, not the open menu", a_call.args[0]);
                        }
                        const auto kept = keptText(*run.watch, a_call);
                        ctx.note("menu|shared container|workbench container", kept);
                        const auto first = kept.find('|');
                        const auto second = kept.find('|', first + 1);
                        if (first == std::string::npos || second == std::string::npos) {
                            return "the call's state wasn't kept";
                        }
                        if (kept.substr(first + 1, second - first - 1) != "TESObjectREFR") {
                            return "the shared container isn't a TESObjectREFR";
                        }
                        if (kept.substr(second + 1) != benchAt) {
                            return "the workbench container isn't the placed workbench";
                        }
                        return std::nullopt;
                    })) {
                    return end(Step::fail(*why));
                }
                return end(Step::pass("BuildSharedContainer, called on the open menu, makes a shared container reference and takes the workbench as its container"));
            }
            default:
                for (const auto name : { RE::ExamineMenu::MENU_NAME, RE::CookingMenu::MENU_NAME }) {
                    if (!closed(name, elapsed)) {
                        return elapsed < 600 ? Step::next() : Step::fail(std::format("{} didn't close", name));
                    }
                }
                deleteOwn(ctx, run.bench);
                return *run.outcome;
            }
        }
    }

    REBENCH_PROBE("R16a", "ui-workbench-shared", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "WorkbenchMenuBase::BuildSharedContainer watched while ShowCraftingMenu opens an alchemy workbench of the probe's (or called by "
                           "UpdateOptimizedAutoBuildInv, tested): `this` is the open menu, after it sharedContainerRef is a TESObjectREFR and "
                           "workbenchContainerRef the placed workbench",
        },
        workbenchShared);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-hud-rollover: RefreshRolloverIconsFromMappings, watched from plugin load (the HUDQuickContainer's constructor calls it)

    namespace
    {
        re::WatchSpec rolloverSpec()
        {
            return startSpec("HUDQuickContainer::RefreshRolloverIconsFromMappings",
                REL::VariantID(1159721, 2221575, 0xA8C800),
                { "40534883EC20", "48895C2418", "48895C2418", "405553488BEC" });
        }

        void rolloverAtLoad()
        {
            auto& watch = re::installWatch(rolloverSpec(), true);
            if (!watch.written()) {
                logger::warn("REBench load watch {}: {}", rolloverSpec().binding, watch.failure());
                return;
            }
            keepText(watch, [](const re::WatchCall& a_call) {
                return className(reinterpret_cast<const void*>(a_call.args[0]));
            });
        }

        Step hudRollover(Context& ctx)
        {
            const auto spec = rolloverSpec();
            auto& watch = re::installWatch(spec);
            if (watch.written() && watch.calls() == 0) {
                return Step::skip("the HUD built or refreshed no quick container since plugin load");
            }
            if (const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto kept = keptText(watch, a_call);
                    return kept == "HUDQuickContainer" ? std::nullopt : std::optional<std::string>(std::format("`this` is a {}", kept));
                })) {
                return Step::fail(*why);
            }
            return Step::pass("the engine calls RefreshRolloverIconsFromMappings on a HUDQuickContainer");
        }
    }

    REBENCH_PROBE("R16a", "ui-hud-rollover", Safety::Safe,
        {
            .kind = Kind::Load,
            .frameBudget = 5,
            .description = "HUDQuickContainer::RefreshRolloverIconsFromMappings watched from plugin load: the HUD's quick container calls it when it is built "
                           "(and when its mappings change); `this` is a HUDQuickContainer by RTTI",
            .atLoad = rolloverAtLoad,
        },
        hudRollover);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-level-up: OnLevelUpMessageDisplayed, called by HUDExperienceMeter once XP gained crosses a level (OG 246555)

    namespace
    {
        // the same watch as R15a/f4se-level-up's (binding and start alike: one slot)
        re::WatchSpec levelUpSpec()
        {
            return startSpec("nsLevelUpMenu::OnLevelUpMessageDisplayed", REL::RelocationID(1516597, 2223319), { "40534883EC20", "40534883EC30", "40534883EC30", "40534883EC20" });
        }

        struct LevelUpRun
        {
            std::uint32_t thread = 0;
            std::uint16_t level = 0;
            std::int8_t perks = 0;
            float experience = 0.0f;
            re::Watch* watch = nullptr;
        };

        Step levelUp(Context& ctx)
        {
            auto& run = ctx.state<LevelUpRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& owner = static_cast<RE::ActorValueOwner&>(*player);
            const auto* experience = RE::ActorValue::GetSingleton()->experience;
            if (ctx.step() == 0) {
                if (!experience) {
                    return Step::fail("no Experience actor value");
                }
                run.watch = &re::installWatch(levelUpSpec());
                if (!run.watch->written()) {
                    return Step::fail("no hook: " + run.watch->failure());
                }
                run.watch->clear();
                keepText(*run.watch, [](const re::WatchCall&) {
                    return std::to_string(RE::PlayerCharacter::GetSingleton()->GetLevel());
                });
                run.thread = GetCurrentThreadId();
                run.level = static_cast<std::uint16_t>(player->GetLevel());
                run.perks = player->perkCount;
                run.experience = owner.GetBaseActorValue(*experience);
                // the XP past the next level: the experience meter's event then has its level-up flag set
                const float needed = RE::GamePlayFormulas::GetRequiredExperiencePoints(run.level + 1u) - run.experience + 1.0f;
                const auto amount = static_cast<std::int32_t>(std::ceil((std::max)(needed, 1.0f)));
                ctx.note("level / XP / XP given", std::format("{} / {} / {}", run.level, run.experience, amount));
                // Papyrus Game.RewardPlayerXP(amount, abDirect = false): the XP through the HUD's meter, as a quest reward
                // (the console has no XP command; player.advlevel sends no meter event)
                if (!f4cf::game::callPapyrusGlobalFunction("Game", "RewardPlayerXP", amount, false)) {
                    return Step::fail("the VM didn't take Game.RewardPlayerXP");
                }
                return Step::next();
            }
            // XP, level and perk points as they were, whatever the outcome
            const auto restore = [&](Step a_step) {
                owner.SetBaseActorValue(*experience, run.experience);
                player->SetLevel(run.level);
                player->SetPerkCount(static_cast<std::uint8_t>(run.perks));
                ctx.note("XP / level / perk points put back", std::format("{} / {} / {}", owner.GetBaseActorValue(*experience), player->GetLevel(), player->perkCount));
                return a_step;
            };
            if (run.watch->calls() == 0) {
                // whether the reward took: a skip with neither risen points at the probe's call, not at the engine
                if (ctx.step() == 120) {
                    ctx.note("120 frames after the reward: level / XP", std::format("{} / {}", player->GetLevel(), owner.GetBaseActorValue(*experience)));
                }
                return ctx.step() < 1500 ? Step::next() : restore(Step::skip("no level-up message showed within 1500 frames of RewardPlayerXP"));
            }
            if (const auto why = judge(ctx, levelUpSpec(), *run.watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    // the thread is noted, not judged: VR runs its UI messages on a thread other than the bench's frame
                    ctx.note("called on the bench's frame thread", a_call.thread == run.thread ? "yes" : "no");
                    const auto kept = keptText(*run.watch, a_call);
                    if (kept == "(not kept)" || std::stoi(kept) <= run.level) {
                        return std::format("called at level {}, not past {}", kept, run.level);
                    }
                    return std::nullopt;
                })) {
                return restore(Step::fail(*why));
            }
            return restore(Step::pass("HUDExperienceMeter calls OnLevelUpMessageDisplayed once the gained XP raised the level"));
        }
    }

    REBENCH_PROBE("R16a", "ui-level-up", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "nsLevelUpMenu::OnLevelUpMessageDisplayed watched after `rewardxp` past the next level: HUDExperienceMeter calls it on the game "
                           "thread with the player's level risen; XP, level and perk points put back",
        },
        levelUp);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-pipboy-item: PipboyInventoryData::InitializeItem, watched while the Pip-Boy's data takes an item the player got

    namespace
    {
        re::WatchSpec initializeItemSpec()
        {
            return startSpec("PipboyInventoryData::InitializeItem", REL::RelocationID(482276, 2225264), { "48895C2418", "48895C2418", "48895C2418", "48895C2418" });
        }

        // the caps (Caps001)
        constexpr std::uint32_t CAPS = 0xF;

        /**
         * A misc item the player has none of that the Pip-Boy lists: named, playable, and not the caps, which
         * InventoryUserUIUtils::IsValidItem leaves out of the rows (TESContainer::IsGold), so InitializeItem never runs for them.
         */
        RE::TESObjectMISC* missingMisc()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (misc && misc->GetFormID() != CAPS && misc->GetPlayable(nullptr) && !RE::TESFullName::GetFullName(*misc).empty() && player->GetInventoryObjectCount(misc) == 0) {
                    return misc;
                }
            }
            return nullptr;
        }

        /**
         * What the watch keeps of a call: `this`'s class, the item's form ID, whether the stack is one of the item's, the
         * row's class.
         */
        std::string itemCall(const re::WatchCall& a_call)
        {
            const auto* item = reinterpret_cast<const RE::BGSInventoryItem*>(a_call.args[1]);
            const auto* wanted = reinterpret_cast<const RE::BGSInventoryItem::Stack*>(a_call.args[2]);
            bool ofItem = false;
            for (const auto* stack = item ? item->stackData.get() : nullptr; stack && !ofItem; stack = stack->nextStack.get()) {
                ofItem = stack == wanted;
            }
            return std::format("{}|{:08X}|{}|{}",
                className(reinterpret_cast<const void*>(a_call.args[0])),
                item && item->object ? item->object->GetFormID() : 0,
                ofItem,
                className(reinterpret_cast<const void*>(a_call.args[3])));
        }

        struct PipboyItemRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            bool opened = false;
            RE::TESObjectMISC* item = nullptr;
            re::Watch* watch = nullptr;
            std::optional<Step> outcome;
        };

        /**
         * The watch's last call for the probe's item, if any.
         */
        std::optional<re::WatchCall> callFor(const PipboyItemRun& a_run)
        {
            const auto calls = a_run.watch->recent();
            const auto want = std::format("|{:08X}|", a_run.item->GetFormID());
            for (const auto& call : calls | std::views::reverse) {
                if (keptText(*a_run.watch, call).contains(want)) {
                    return call;
                }
            }
            return std::nullopt;
        }

        /**
         * The checks of the item's call: the data group, a stack of the item, a PipboyObject row, and that row is the one
         * the data model lists for the item's form.
         */
        Step judgeItem(Context& ctx, const PipboyItemRun& a_run, const re::WatchCall& a_call)
        {
            auto& data = RE::PipboyDataManager::GetSingleton()->inventoryData;
            const auto kept = keptText(*a_run.watch, a_call);
            ctx.note("this|item|stack of the item|row", kept);
            if (reinterpret_cast<const void*>(a_call.args[0]) != &data) {
                return Step::fail("`this` isn't the Pip-Boy data manager's inventoryData");
            }
            if (!kept.starts_with("PipboyInventoryData|") || !kept.contains("|true|") || !kept.ends_with("|PipboyObject")) {
                return Step::fail("the call isn't on PipboyInventoryData with a stack of the item and a PipboyObject row");
            }
            const auto* row = reinterpret_cast<const RE::PipboyObject*>(a_call.args[3]);
            const bool listed = std::ranges::find(data.sortedItems, row) != data.sortedItems.end();
            auto* formId = listed ? row->GetMember(RE::BSFixedString("formID")) : nullptr;
            // the row keeps the form ID as an int32 or a uint32 (VR's rows: int32)
            const auto type = formId ? formId->GetType() : RE::PipboyValue::SERIALIZATION_DATA_TYPE::kBool;
            const std::uint32_t value = type == RE::PipboyValue::SERIALIZATION_DATA_TYPE::kUint32 ? static_cast<const RE::PipboyPrimitiveValue<std::uint32_t>*>(formId)->value
                                        : type == RE::PipboyValue::SERIALIZATION_DATA_TYPE::kInt32
                                            ? static_cast<std::uint32_t>(static_cast<const RE::PipboyPrimitiveValue<std::int32_t>*>(formId)->value)
                                            : 0u;
            const bool sameForm = formId && value == a_run.item->GetFormID();
            ctx.note("the row in the data model",
                std::format("listed {}, its formID the item's {} (member {}, type {}, value {:#x})",
                    listed,
                    sameForm,
                    formId ? "there" : "missing",
                    formId ? static_cast<int>(formId->GetType()) : -1,
                    value));
            if (!listed) {
                return Step::fail("the row InitializeItem filled isn't one of the inventory's rows");
            }
            if (formId && !sameForm) {
                return Step::fail("the row InitializeItem filled holds another form");
            }
            return Step::pass("the engine fills the item's row with InitializeItem on its inventoryData, with a stack of the item");
        }

        Step pipboyItem(Context& ctx)
        {
            auto& run = ctx.state<PipboyItemRun>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto elapsed = ctx.frame() - run.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step a_step) {
                run.outcome = std::move(a_step);
                return enter(3);
            };
            switch (run.phase) {
            case 0:
                run.item = missingMisc();
                if (!run.item) {
                    return Step::fail("no misc item the player lacks");
                }
                run.watch = &re::installWatch(initializeItemSpec());
                if (!run.watch->written()) {
                    return Step::fail("no hook: " + run.watch->failure());
                }
                run.watch->clear();
                keepText(*run.watch, itemCall);
                ctx.note("item", std::format("{:08X} {}", run.item->GetFormID(), RE::TESFullName::GetFullName(*run.item)));
                f4cf::game::addToInventory(*player, *run.item, 1);
                return enter(1);
            case 1:
                if (const auto call = callFor(run)) {
                    return end(judgeItem(ctx, run, *call));
                }
                if (elapsed < 120) {
                    return Step::next();
                }
                // the data model may build the rows only for an open Pip-Boy
                if (RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(RE::PipboyMenu::MENU_NAME))) {
                    return end(Step::skip("the Pip-Boy is open and its data took no row of the item in 120 frames"));
                }
                re::showMenu(std::string(RE::PipboyMenu::MENU_NAME));
                run.opened = true;
                ctx.note("Pip-Boy", "opened: no row in 120 frames with it closed");
                return enter(2);
            case 2:
                if (const auto call = callFor(run)) {
                    return end(judgeItem(ctx, run, *call));
                }
                return elapsed < 600 ? Step::next() : end(Step::skip("the Pip-Boy's data took no row of the item, also with the Pip-Boy open"));
            default:
                if (run.opened && RE::UI::GetSingleton()->GetMenuOpen(RE::BSFixedString(RE::PipboyMenu::MENU_NAME))) {
                    if (elapsed % 60 == 0) {
#ifndef ENABLE_FALLOUT_VR
                        RE::PipboyManager::GetSingleton()->PlayPipboyCloseAnim(true);
#else
                        RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BSFixedString(RE::PipboyMenu::MENU_NAME), RE::UI_MESSAGE_TYPE::kHide);
#endif
                    }
                    return elapsed < 600 ? Step::next() : Step::fail("the Pip-Boy didn't close");
                }
                for (const auto& stack : f4cf::game::getInventoryStacks(*player, *run.item) | std::views::reverse) {
                    f4cf::game::removeStack(*player, stack);
                }
                return *run.outcome;
            }
        }
    }

    REBENCH_PROBE("R16a", "ui-pipboy-item", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "PipboyInventoryData::InitializeItem watched while the player gets a misc item the Pip-Boy lists (not the caps; the Pip-Boy "
                           "opened if its data waits for it): "
                           "`this` is the manager's inventoryData, the stack the item's, the row a PipboyObject the data model lists for the item; the item "
                           "is taken again",
        },
        pipboyItem);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-holotape-text: GetTextReplaceFormID in a terminal of the probe's own that has a text replacement (OG 1399409)

    namespace
    {
        constexpr const char* TEXT_TAG = "REBenchToken";

        RE::BGSNote* programHolotape()
        {
            for (auto* note : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>()) {
                if (note && note->type == RE::BGSNote::NOTE_TYPE::kProgram && !note->programFile.empty()) {
                    return note;
                }
            }
            return nullptr;
        }

        /**
         * A misc item of a master past Fallout4.esm when there is one (its ID's file byte is masked off), else the bobby pin.
         */
        RE::TESForm* replacementForm()
        {
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                const auto file = misc ? misc->GetFormID() >> 24 : 0;
                if (file != 0 && file < 0xFE) {
                    return misc;
                }
            }
            return RE::TESForm::GetFormByID(0xA);
        }

        /**
         * Answers an open message box (a first-time tutorial can come with a terminal) with its first button, or hides it.
         */
        void answerMessageBox()
        {
            const auto ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        struct HolotapeRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::ObjectRefHandle terminal;
            RE::BGSTerminal* base = nullptr;
            RE::TESForm* form = nullptr;
            RE::BGSNote* note = nullptr;
            std::optional<Step> outcome;
        };

        bool hasTextPair(RE::TESObjectREFR& a_reference)
        {
            const auto* extra = a_reference.extraList ? a_reference.extraList->GetByType<RE::ExtraTextDisplayData>() : nullptr;
            return extra && extra->textPairs && !extra->textPairs->empty();
        }

        /**
         * Places a terminal, gives it a text pair, shows its menu and a program holotape in it, then asks the holotape's
         * menu for the pair's form ID; closes both menus and deletes the terminal.
         */
        Step holotapeText(Context& ctx)
        {
            auto& run = ctx.state<HolotapeRun>();
            const auto elapsed = ctx.frame() - run.since;
            auto* ui = RE::UI::GetSingleton();
            const auto enter = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto end = [&](Step a_step) {
                run.outcome = std::move(a_step);
                return enter(5);
            };
            const auto terminal = run.terminal ? run.terminal.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (run.phase >= 3 && elapsed % 30 == 0) {
                answerMessageBox();
            }
            switch (run.phase) {
            case 0: {
                if (ui->GetMenuOpen(RE::BSFixedString("TerminalMenu")) || ui->GetMenuOpen(RE::BSFixedString(RE::TerminalHolotapeMenu::MENU_NAME))) {
                    return Step::fail("a terminal menu is open already");
                }
                auto& terminals = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSTerminal>();
                const auto found = std::ranges::find_if(terminals, [](RE::BGSTerminal* a_form) {
                    const char* model = a_form ? static_cast<const RE::TESModel*>(a_form)->GetModel() : nullptr;
                    return model && *model;
                });
                run.note = programHolotape();
                run.form = replacementForm();
                if (found == terminals.end() || !run.note || !run.form) {
                    return Step::fail("no terminal, program holotape or form in the game's data");
                }
                auto* player = RE::PlayerCharacter::GetSingleton();
                run.terminal = f4cf::game::placeInWorld(**found, inFront(150.0f), player->data.angle.z + std::numbers::pi_v<float>);
                const auto placed = run.terminal ? run.terminal.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the terminal wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                run.base = *found;
                ctx.note("terminal / holotape / form",
                    std::format("{:08X} / {:08X} {} / {:08X}", (*found)->GetFormID(), run.note->GetFormID(), run.note->programFile.c_str(), run.form->GetFormID()));
                return enter(1);
            }
            case 1:
                if (!terminal || !terminal->Get3D()) {
                    return elapsed < 300 ? Step::next() : end(Step::fail("the terminal's 3D never loaded"));
                }
                // Papyrus ObjectReference.AddTextReplacementData: the engine's own way to give a reference a text pair
                if (!f4cf::game::callPapyrusMethod(terminal.get(), "AddTextReplacementData", RE::BSFixedString(TEXT_TAG), run.form)) {
                    return end(Step::fail("the VM didn't take AddTextReplacementData"));
                }
                return enter(2);
            case 2:
                if (!terminal || !hasTextPair(*terminal)) {
                    return elapsed < 300 ? Step::next() : end(Step::fail("AddTextReplacementData gave the terminal no text pair"));
                }
                // BGSTerminal::Show (tested) opens TerminalMenu for the reference, which TerminalMenu keeps as the terminal
                run.base->Show(terminal.get());
                return enter(3);
            case 3:
                if (!ui->GetMenuOpen(RE::BSFixedString("TerminalMenu")) || elapsed < 30) {
                    return elapsed < 400 ? Step::next() : end(Step::fail("BGSTerminal::Show opened no TerminalMenu"));
                }
                RE::HolotapeMenu::ShowHolotapeInTerminal(run.note->programFile);
                return enter(4);
            case 4: {
                const auto menu = openMenu<RE::TerminalHolotapeMenu>();
                if (!menu || elapsed < 30) {
                    return elapsed < 400 ? Step::next() : end(Step::fail("ShowHolotapeInTerminal opened no TerminalHolotapeMenu"));
                }
                Value hit;
                Value miss;
                menu->GetTextReplaceFormID(TEXT_TAG, hit);
                menu->GetTextReplaceFormID("REBenchNoSuchToken", miss);
                // the ID less its file byte (a light file's ID keeps 12 bits on 1.10.984 and later: the form isn't from one)
                const auto expected = run.form->GetFormID() & 0xFFFFFF;
                ctx.note("the tag / an unknown tag",
                    std::format("{} / {}", hit.IsUInt() ? std::format("{:#x}", hit.GetUInt()) : "not a uint", miss.IsUndefined() ? "undefined" : "set"));
                if (!hit.IsUInt() || hit.GetUInt() != expected) {
                    return end(Step::fail(std::format("GetTextReplaceFormID didn't give the form's ID less its file byte ({:#x})", expected)));
                }
                if (!miss.IsUndefined()) {
                    return end(Step::fail("GetTextReplaceFormID set the value for a tag the terminal hasn't"));
                }
                return end(Step::pass("GetTextReplaceFormID gives the terminal's text pair's form ID less its file byte, nothing for an unknown tag"));
            }
            default:
                if (ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                    return elapsed < 900 ? Step::next() : Step::fail("a message box didn't close");
                }
                for (const auto name : { RE::TerminalHolotapeMenu::MENU_NAME, std::string_view("TerminalMenu") }) {
                    if (!closed(name, elapsed)) {
                        return elapsed < 900 ? Step::next() : Step::fail(std::format("{} didn't close", name));
                    }
                }
                deleteOwn(ctx, run.terminal);
                return *run.outcome;
            }
        }
    }

    REBENCH_PROBE("R16a", "ui-holotape-text", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2600,
            .description =
                "a terminal of the probe's own with a text pair (Papyrus AddTextReplacementData), its TerminalMenu shown by BGSTerminal::Show, a "
                "program holotape shown in it: HolotapeMenu::GetTextReplaceFormID gives the pair's form ID less its file byte, nothing for an unknown tag; menus closed, the "
                "terminal deleted",
        },
        holotapeText);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-lost-device: BSScaleformRenderer::LostDevice on a renderer of the probe's own with a recording HAL

    namespace
    {
        void* g_halShutdownThis = nullptr;

        /**
         * The sandbox HAL's slot 0x308: records the HAL it was called on.
         */
        void halShutdown(void* a_hal)
        {
            g_halShutdownThis = a_hal;
        }

        Step lostDevice(Context& ctx)
        {
            // the game's renderer is initialised: the engine's Initialize set the flag LostDevice clears
            const auto* manager = RE::BSScaleformManager::GetSingleton();
            const auto* real = manager ? manager->renderer : nullptr;
            ctx.note("the game's renderer initialised", real ? (real->IsInitialized() ? "yes" : "no") : "no renderer");

            alignas(16) std::array<std::byte, 0x600> renderer{};
            std::array<void*, 0x70> slots{};
            slots[0x308 / sizeof(void*)] = reinterpret_cast<void*>(&halShutdown);

            struct FakeHal
            {
                void** vtable;
            } hal{ slots.data() };

            auto* fake = reinterpret_cast<RE::BSScaleformRenderer*>(renderer.data());
            // the byte IsInitialized reads on this runtime: the one that makes it answer true
            std::optional<std::size_t> flag;
            for (std::size_t i = 0; i < renderer.size() && !flag; ++i) {
                renderer[i] = std::byte{ 1 };
                if (fake->IsInitialized()) {
                    flag = i;
                }
                renderer[i] = std::byte{ 0 };
            }
            if (!flag) {
                return Step::fail("IsInitialized reads no byte of the renderer");
            }
            const auto flagAt = *flag;
            const auto* halAddress = &hal;
            std::memcpy(renderer.data() + 0x60, &halAddress, sizeof(halAddress));
            renderer[flagAt] = std::byte{ 1 };
            const auto before = renderer;

            g_halShutdownThis = nullptr;
            fake->LostDevice();

            std::vector<std::size_t> changed;
            for (std::size_t i = 0; i < renderer.size(); ++i) {
                if (renderer[i] != before[i]) {
                    changed.push_back(i);
                }
            }
            ctx.note("HAL slot 0x308 called on the HAL / bytes changed", std::format("{} / {}", g_halShutdownThis == &hal, changed.size()));
            if (g_halShutdownThis != &hal) {
                return Step::fail("LostDevice didn't call the HAL's slot 0x308 on the renderer's HAL");
            }
            if (fake->IsInitialized() || changed.size() != 1 || changed.front() != flagAt) {
                return Step::fail(std::format("LostDevice didn't clear only the initialised flag (at {:#x})", flagAt));
            }
            return Step::pass(std::format("LostDevice calls the HAL's slot 0x308 and clears the initialised flag at {:#x}, nothing else", flagAt));
        }
    }

    REBENCH_PROBE("R16a", "ui-lost-device", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSScaleformRenderer::LostDevice on a renderer of the probe's own whose HAL records its slot 0x308: the slot is called on that HAL "
                           "and the one byte cleared is the initialised flag the game's renderer has set (IsInitialized's place)",
        },
        lostDevice);

    // ------------------------------------------------------------------------------------------------------------------
    // ui-gfx-system-destroy: Scaleform::GFx::System::Destroy, first with a stand-in system allocator, then for real

    namespace
    {
        void* g_heapShutdownThis = nullptr;

        /**
         * The stand-in SysAlloc's slot 2 (shutdownHeapEngine): records the allocator, answers "no leaks".
         */
        bool heapShutdown(void* a_alloc)
        {
            g_heapShutdownThis = a_alloc;
            return true;
        }

        /**
         * Scaleform::System's globals Destroy reads: the SysAlloc, the running thread list, the leak flag.
         */
        struct SystemGlobals
        {
            void** sysAlloc = REL::Relocation<void**>{ REL::RelocationID(1283096, 2707102) }.get();
            void** threads = REL::Relocation<void**>{ REL::RelocationID(1063661, 2707100) }.get();
            std::uint8_t* leaks = REL::Relocation<std::uint8_t*>{ REL::RelocationID(1502881, 2707101) }.get();
        };

        Step systemDestroyStandIn(Context& ctx)
        {
            const SystemGlobals globals;
            const auto realAlloc = *globals.sysAlloc;
            const auto realThreads = *globals.threads;
            const auto realLeaks = *globals.leaks;
            const auto* heap = RE::Scaleform::Memory::GetGlobalHeap();
            ctx.note("SysAlloc / thread list / global heap", std::format("{:p} / {:p} / {:p}", realAlloc, realThreads, static_cast<const void*>(heap)));
            if (!realAlloc) {
                return Step::fail("Scaleform's system has no SysAlloc: it isn't initialised");
            }
            std::array<void*, 8> vtable{};
            vtable[2] = reinterpret_cast<void*>(&heapShutdown);

            struct FakeAlloc
            {
                void** vtable;
            } fake{ vtable.data() };

            // the stand-in for one call: no thread list to finish, a SysAlloc that records; the game's put back at once
            g_heapShutdownThis = nullptr;
            *globals.threads = nullptr;
            *globals.sysAlloc = &fake;
            RE::Scaleform::GFx::System::Destroy();
            const auto afterAlloc = *globals.sysAlloc;
            const auto afterLeaks = *globals.leaks;
            *globals.sysAlloc = realAlloc;
            *globals.threads = realThreads;
            *globals.leaks = realLeaks;

            ctx.note("shutdownHeapEngine on the stand-in / SysAlloc after / leak flag after", std::format("{} / {:p} / {}", g_heapShutdownThis == &fake, afterAlloc, afterLeaks));
            if (g_heapShutdownThis != &fake) {
                return Step::fail("Destroy didn't call the SysAlloc's shutdownHeapEngine");
            }
            if (afterAlloc || afterLeaks != 0) {
                return Step::fail("Destroy didn't clear the SysAlloc or set the leak flag from the shutdown's answer");
            }
            if (RE::Scaleform::Memory::GetGlobalHeap() != heap) {
                return Step::fail("the global heap changed with a stand-in SysAlloc");
            }
            return Step::pass("System::Destroy shuts the SysAlloc's heap engine down, clears the SysAlloc and keeps the leak answer");
        }

        Step systemDestroyReal(Context& ctx)
        {
            const SystemGlobals globals;
            const auto* heap = RE::Scaleform::Memory::GetGlobalHeap();
            const auto realAlloc = *globals.sysAlloc;
            ctx.note("SysAlloc / thread list / global heap before", std::format("{:p} / {:p} / {:p}", realAlloc, *globals.threads, static_cast<const void*>(heap)));
            if (!realAlloc) {
                return Step::fail("Scaleform's system has no SysAlloc: it isn't initialised");
            }
            // Scaleform is gone after this: the result is written in this step, before the next frame draws a movie
            RE::Scaleform::GFx::System::Destroy();
            ctx.note("SysAlloc / thread list / global heap / leak flag after",
                std::format("{:p} / {:p} / {:p} / {}", *globals.sysAlloc, *globals.threads, static_cast<const void*>(RE::Scaleform::Memory::GetGlobalHeap()), *globals.leaks));
            if (*globals.sysAlloc) {
                return Step::fail("Destroy left the SysAlloc");
            }
            return Step::pass("System::Destroy tore Scaleform's system down: the SysAlloc is cleared (restart the game)");
        }
    }

    REBENCH_PROBE("R16a", "ui-gfx-system-destroy", Safety::Crashy,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "CRASHY (racy): Scaleform::GFx::System::Destroy with a stand-in SysAlloc and no thread list for the one call: it calls the stand-in's "
                           "shutdownHeapEngine, clears the SysAlloc and sets the leak flag from its answer; the game's globals are put back at once",
        },
        systemDestroyStandIn);

    REBENCH_PROBE("R16a", "ui-gfx-system-destroy-real", Safety::Crashy,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .byName = true,
            .description = "CRASHY, LAST: Scaleform::GFx::System::Destroy for real: the SysAlloc is cleared in the same step; Scaleform is gone after, so the "
                           "game must be restarted",
        },
        systemDestroyReal);
}
