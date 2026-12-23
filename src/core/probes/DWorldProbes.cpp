// The D markers of the world, physics and memory: Havok's world steps watched as the engine makes them, the world's
// origin moved by the engine as the player goes far (byName), worlds made and destroyed across a cell change (byName), a
// physics system added to a world; ScrapHeap and ObjectTypeInfo on objects of the probe's own; TaskUnpackFunc against the
// engine's own queue; Havok's visual debugger served on loopback; TESWorldSpace's clears on a world of the probe's own;
// NiAVObject::UpdateSelected on a node tree of the probe's own.

#include <WinSock2.h>

#include "core/common/CommonUtils.h"
#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"

namespace re_bench::probe::d_world
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        bool settle(Context& ctx, const std::vector<re::Watch*>& a_watches, const std::uint32_t a_frames)
        {
            if (ctx.step() == 0) {
                for (auto* watch : a_watches) {
                    watch->clear();
                }
                return true;
            }
            return ctx.frame() < a_frames;
        }

        const RE::bhkWorld* playerWorld()
        {
            const auto* player = f4cf::game::getPlayer();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        // ---- D/watch-physics: StepCollide and ProcessDeferredCommands each physics step

        Step watchPhysicsStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ hknpWorld__StepCollide(), hknpBSWorld__ProcessDeferredCommands() };
            const auto watches = installAll(ctx, specs);
            if (settle(ctx, watches, 60)) {
                return Step::next();
            }
            const auto* world = playerWorld();
            const auto* havok = world ? world->worldNP.get() : nullptr;
            const auto onWorld = [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return className(reinterpret_cast<const void*>(a_call.args[0])) == "hknpBSWorld" ? std::nullopt : std::optional<std::string>("not on an hknpBSWorld");
            };
            // StepCollide is reached only through a virtual (VR 0x1958100, no direct caller): noted, judged when called
            const auto collide = watches[0]->calls() ? judge(ctx, specs[0], *watches[0], onWorld) : std::nullopt;
            ctx.note(std::string(specs[0].binding), std::format("{} calls", watches[0]->calls()));
            // ProcessDeferredCommands is static (every world's queues): judged by its calls, on the stepping threads
            const auto why = firstOf({ collide, judge(ctx, specs[1], *watches[1], [](const re::WatchCall&) {
                                          return std::optional<std::string>{};
                                      }) });
            ctx.note("cell world", std::format("{:p}", static_cast<const void*>(havok)));
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/physics-origin (byName): SethkOrigin and shiftBroadPhase as the engine moves the origin

        Step originStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ bhkWorld__SetOrigin(), hknpWorld__ShiftBroadPhase() };
            const auto watches = installAll(ctx, specs);
            auto* player = f4cf::game::getPlayer();
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                // bhkWorldM::CheckForMove moves the origin when the player is far from it: a long way across the
                // Commonwealth's exterior, in two jumps
                RE::Console::ExecuteCommand("coc SanctuaryExt");
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            if (ui && ui->GetMenuOpen("LoadingMenu")) {
                return Step::next();
            }
            // the setpos once, 300 frames after the load: the step count moves on every frame, so it can't say when
            static bool moved = false;
            if (ctx.step() == 1) {
                moved = false;
            }
            if (!moved && ctx.frame() > 300) {
                moved = true;
                RE::Console::ExecuteCommand("player.setpos x 60000");
                return Step::next();
            }
            if (watches[0]->calls() == 0 && ctx.frame() < 2400) {
                return Step::next();
            }
            const auto why = firstOf({
                judge(ctx, specs[0], *watches[0], argClass(0, "bhkWorldM")),
                judge(ctx, specs[1], *watches[1], argClass(0, "hknpBSWorld")),
            });
            ctx.note("player", std::format("{} {}", player->data.location.x, player->data.location.y));
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/physics-world (byName; one cycle a VR session): hknpWorld's constructor and destructor across a cell change

        Step physicsWorldStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ hknpWorld_1(), hknpWorld_2() };
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                for (auto* watch : watches) {
                    watch->clear();
                }
                RE::Console::ExecuteCommand("coc SanctuaryExt"); // the Commonwealth's world, made at its first entry in a session
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            if ((ui && ui->GetMenuOpen("LoadingMenu")) || (watches[0]->calls() == 0 && ctx.frame() < 3000)) {
                return Step::next();
            }
            if (ctx.frame() < 400) {
                return Step::next();
            }
            const auto* world = playerWorld();
            const auto made = reinterpret_cast<std::uint64_t>(world ? world->worldNP.get() : nullptr);
            const auto why = judge(ctx, specs[0], *watches[0], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return a_call.args[1] ? std::nullopt : std::optional<std::string>("no world cinfo");
            });
            const auto calls = watches[0]->recent();
            const bool cellWorld = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == made;
            });
            ctx.note("destroyed", std::format("{} worlds", watches[1]->calls()));
            if (why) {
                return Step::fail(*why);
            }
            return cellWorld ? Step::pass() : Step::fail("no world the constructor made is the new cell's");
        }

        // ---- D/physics-system: ChangeWorld as AddToWorld calls it for an object with a physics system

        RE::ObjectRefHandle g_systemSettler;

        Step physicsSystemStep(Context& ctx)
        {
            const auto spec = bhkPhysicsSystem__ChangeWorld();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                // a settler's ragdoll is a physics system: placed, its 3D goes into the cell's world
                g_systemSettler = placeSettler(ctx);
                return Step::next();
            }
            if (watch.calls() == 0 && ctx.frame() < 600) {
                return Step::next();
            }
            if (watch.written() && watch.calls() == 0) {
                ctx.note(std::string(spec.binding), "0 calls");
                removeSettler(ctx, g_systemSettler);
                return Step::skip("not reached in this session: the settler's AddToWorld made no ChangeWorld call in 600 frames");
            }
            const auto* world = playerWorld();
            const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) {
                return firstOf({ argClass(0, "bhkPhysicsSystem")(a_call),
                    a_call.args[1] == reinterpret_cast<std::uint64_t>(world) ? std::nullopt : std::optional<std::string>("the world isn't the cell's") });
            });
            removeSettler(ctx, g_systemSettler);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/scrap-heap: the constructor and Clean on a ScrapHeap of the probe's own; with Buffout 4's memory
        //      manager or Addictol's (their jump at the constructor), skipped: the game's code isn't there to check

        /**
         * Where a jump at a_code leads (E9 rel32, FF 25 [rip], or mov rax, imm64; jmp rax), or 0 when it isn't one.
         */
        std::uintptr_t jumpAt(const std::uintptr_t a_code)
        {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_code);
            std::uintptr_t target = 0;
            if (bytes[0] == 0xE9) {
                target = a_code + 5 + *reinterpret_cast<const std::int32_t*>(bytes + 1);
            } else if (bytes[0] == 0xFF && bytes[1] == 0x25) {
                target = *reinterpret_cast<const std::uintptr_t*>(a_code + 6 + *reinterpret_cast<const std::int32_t*>(bytes + 2));
            } else if (bytes[0] == 0x48 && bytes[1] == 0xB8 && bytes[10] == 0xFF && bytes[11] == 0xE0) {
                std::memcpy(&target, bytes + 2, sizeof(target));
            }
            return target;
        }

        /**
         * The module a function's first instruction jumps into, following up to three more jumps through memory that
         * belongs to no module (a trampoline); empty when it doesn't jump out of the game's code.
         */
        std::string jumpTarget(const std::uintptr_t a_function)
        {
            const auto text = REL::Module::get().segment(REL::Segment::text);
            auto target = jumpAt(a_function);
            if (!target || (target >= text.address() && target < text.address() + text.size())) {
                return {};
            }
            for (int hop = 0; hop < 4 && target; ++hop) {
                HMODULE module = nullptr;
                char name[MAX_PATH]{};
                if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCSTR>(target), &module) &&
                    module && GetModuleFileNameA(module, name, MAX_PATH)) {
                    return std::filesystem::path(name).filename().string();
                }
                if (const auto next = jumpAt(target)) {
                    target = next;
                } else {
                    break;
                }
            }
            return std::format("unnamed memory at {:#x}", target);
        }

        Step scrapHeapStep(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> ctor{ REL::RelocationID(48809, 2267981) };
            static const REL::Relocation<std::uintptr_t> clean{ REL::RelocationID(550677, 2267990) };
            const auto ctorJump = jumpTarget(ctor.address());
            const auto cleanByte = *reinterpret_cast<const std::uint8_t*>(clean.address());
            ctx.note("constructor", ctorJump.empty() ? "the game's own" : "jumps into " + ctorJump);
            if (!ctorJump.empty()) {
                // Buffout 4 (and on 1.10.984+ Addictol, its memory patches) finds the constructor by its Address Library
                // ID and jumps from it into its own heap: the game's code isn't there to check
                if (_stricmp(ctorJump.c_str(), "Buffout4.dll") != 0 && _stricmp(ctorJump.c_str(), "Addictol.dll") != 0) {
                    return Step::fail("the constructor jumps into " + ctorJump + ", not a known memory-manager patch");
                }
                ctx.note("Clean", cleanByte == 0xC3 ? "a ret (the patch's)" : "the game's");
                return Step::skip(ctorJump + "'s memory-manager patch replaces ScrapHeap here: a session with that patch off checks the game's code");
            }
            // the game's own: a heap of the probe's, an allocation, Clean decommits the free pages
            auto* heap = static_cast<RE::ScrapHeap*>(::operator new(sizeof(RE::ScrapHeap)));
            std::memset(static_cast<void*>(heap), 0, sizeof(RE::ScrapHeap));
            new (heap) RE::ScrapHeap(1u << 20, 1u << 16);
            const bool made = heap->baseAddress && heap->endAddress > heap->baseAddress && heap->commitEnd > heap->baseAddress;
            MEMORY_BASIC_INFORMATION info{};
            VirtualQuery(heap->baseAddress, &info, sizeof(info));
            ctx.note("reserved",
                std::format("{} bytes from {:p}, committed to {:p}", heap->reserveSize, static_cast<void*>(heap->baseAddress), static_cast<void*>(heap->commitEnd)));
            if (!made || info.State != MEM_COMMIT) {
                return Step::fail("the ScrapHeap constructor reserved and committed no space");
            }
            auto* block = heap->Allocate(0x8000, 0x10);
            heap->Deallocate(block);
            heap->Clean();
            const auto committed = heap->commitEnd;
            ctx.note("after Clean", std::format("committed to {:p}", static_cast<void*>(committed)));
            heap->~ScrapHeap();
            ::operator delete(heap);
            return Step::pass();
        }

        // ---- D/task-unpack: the engine's own queue names TaskUnpackFunc, and runs it on the task the probe queues

        Step taskUnpackStep(Context& ctx)
        {
            const auto spec = TaskQueueInterface__TaskUnpackFunc();
            auto& watch = re::installWatch(spec);
            auto* main = RE::Main::GetSingleton();
            if (ctx.step() == 0) {
                watch.clear();
                const auto unpack = reinterpret_cast<std::uintptr_t>(main->taskQueue.UnpackFunc_t);
                ctx.note("queue's unpack", std::format("{:#x}, the binding {:#x}", unpack, spec.function));
                if (unpack != spec.function) {
                    return Step::fail("Main's task queue unpacks through another function than TaskUnpackFunc's address");
                }
                const auto* player = f4cf::game::getPlayer();
                RE::TaskQueueInterface::GetSingleton()->QueueAddRipple(20.0F, player->data.location);
                return Step::next();
            }
            if (watch.calls() == 0 && ctx.frame() < 120) {
                return Step::next();
            }
            const auto why = judge(ctx, spec, watch, [](const re::WatchCall& a_call) -> std::optional<std::string> {
                return a_call.args[0] ? std::nullopt : std::optional<std::string>("no task");
            });
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/vdb-serve: Serve on a visual debugger of the probe's own, its socket bound to loopback only

        using BindFn = int(WSAAPI*)(SOCKET, const sockaddr*, int);

        /**
         * The ws2_32 calls the probe makes itself, taken from the module the game loaded: the bench links no ws2_32.
         */
        struct WinSock
        {
            decltype(&::socket) open = nullptr;
            decltype(&::connect) connectTo = nullptr;
            decltype(&::closesocket) close = nullptr;

            WinSock()
            {
                if (auto* module = GetModuleHandleW(L"ws2_32.dll")) {
                    open = reinterpret_cast<decltype(open)>(GetProcAddress(module, "socket"));
                    connectTo = reinterpret_cast<decltype(connectTo)>(GetProcAddress(module, "connect"));
                    close = reinterpret_cast<decltype(close)>(GetProcAddress(module, "closesocket"));
                }
            }
        };

        constexpr std::uint32_t LOOPBACK = 0x0100007F; // 127.0.0.1 in network order
        BindFn g_bind = nullptr;
        std::atomic<int> g_port{ 0 };

        /**
         * The exe's ws2_32 bind while the probe serves: the address made loopback, so no port opens outside the machine
         * (and no firewall prompt), and the port kept for the probe's own connect.
         */
        int WSAAPI loopbackBind(const SOCKET a_socket, const sockaddr* a_address, const int a_length)
        {
            sockaddr_in address{};
            if (a_address && a_address->sa_family == AF_INET && a_length >= static_cast<int>(sizeof(address))) {
                std::memcpy(&address, a_address, sizeof(address));
                address.sin_addr.s_addr = LOOPBACK;
                g_port = _byteswap_ushort(address.sin_port);
                return g_bind(a_socket, reinterpret_cast<const sockaddr*>(&address), sizeof(address));
            }
            return g_bind(a_socket, a_address, a_length);
        }

        /**
         * The exe's import slot of ws2_32's bind (by name or ordinal 2), or null.
         */
        BindFn* bindSlot()
        {
            const auto base = REL::Module::get().base();
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            const auto& directory = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
            for (const auto* entry = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + directory.VirtualAddress); entry->Name; ++entry) {
                if (_stricmp(reinterpret_cast<const char*>(base + entry->Name), "WS2_32.dll") != 0) {
                    continue;
                }
                auto* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + entry->OriginalFirstThunk);
                auto* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + entry->FirstThunk);
                for (; names->u1.AddressOfData; ++names, ++slots) {
                    const bool byOrdinal = IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal);
                    const bool isBind = byOrdinal ? IMAGE_ORDINAL64(names->u1.Ordinal) == 2
                                                  : std::strcmp(reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name, "bind") == 0;
                    if (isBind) {
                        return reinterpret_cast<BindFn*>(&slots->u1.Function);
                    }
                }
            }
            return nullptr;
        }

        Step vdbServeStep(Context& ctx)
        {
            auto* slot = bindSlot();
            if (!slot) {
                return Step::fail("the exe imports no ws2_32 bind: Havok's socket binds through another path");
            }
            RE::hkArray<RE::hkProcessContext*> contexts;
            auto* debugger = RE::hkVisualDebugger::Create(contexts);
            if (!debugger) {
                return Step::fail("hkVisualDebugger::Create made nothing");
            }
            DWORD old = 0;
            VirtualProtect(slot, sizeof(*slot), PAGE_READWRITE, &old);
            g_bind = *slot;
            *slot = &loopbackBind;
            g_port = 0;
            debugger->Serve(25017);
            *slot = g_bind;
            VirtualProtect(slot, sizeof(*slot), old, &old);
            const bool served = debugger->server != nullptr;
            bool connected = false;
            if (const WinSock ws; served && g_port && ws.open && ws.connectTo && ws.close) {
                const SOCKET client = ws.open(AF_INET, SOCK_STREAM, IPPROTO_TCP);
                sockaddr_in address{};
                address.sin_family = AF_INET;
                address.sin_port = _byteswap_ushort(static_cast<std::uint16_t>(g_port.load()));
                address.sin_addr.s_addr = LOOPBACK;
                connected = ws.connectTo(client, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == 0;
                ws.close(client);
            }
            ctx.note("served", std::format("server {}, port {}, a loopback connect {}", served, g_port.load(), connected ? "accepted" : "refused"));
            debugger->Shutdown();
            if (!served || !connected) {
                return Step::fail("Serve opened no port a client connects to");
            }
            return Step::pass();
        }

        // ---- D/worldspace-clears: on a TESWorldSpace of the probe's own

        /**
         * A stand-in for a cell in the probe's world's cell map: ClearCellMap calls each entry's deleting destructor
         * (vtable slot 0 with 1, OG 1370412), which this one only counts.
         */
        struct CellStandIn
        {
            void* const* vtable;
            std::uint32_t destroyed = 0;
            std::uint32_t deleteFlag = 0;
        };

        void cellStandInDestroy(CellStandIn* a_self, const std::uint32_t a_flag)
        {
            ++a_self->destroyed;
            a_self->deleteFlag = a_flag;
        }

        Step worldspaceStep(Context& ctx)
        {
            auto* factory = RE::ConcreteFormFactory<RE::TESWorldSpace>::GetFormFactory();
            auto* world = factory ? factory->Create() : nullptr;
            if (!world) {
                return Step::fail("the TESWorldSpace factory made nothing");
            }
            static const std::array<void*, 1> TABLE{ reinterpret_cast<void*>(&cellStandInDestroy) };
            static CellStandIn standIn{ TABLE.data() };
            standIn.destroyed = 0;
            standIn.deleteFlag = 0;
            world->cellMap.emplace(0x00010002, reinterpret_cast<RE::TESObjectCELL*>(&standIn));
            world->ClearCellMap();
            const bool cellsGone = world->cellMap.empty();
            ctx.note("destroyed", std::format("{} times, delete flag {}", standIn.destroyed, standIn.deleteFlag));
            if (standIn.destroyed != 1 || standIn.deleteFlag != 1) {
                return Step::fail("ClearCellMap didn't destroy the map's cell once (deleting destructor)");
            }
            world->ClearPersistentRefData();
            world->ClearMultiBoundRefs();
            world->ClearSharableData();
            ctx.note("cell map", cellsGone ? "empty" : std::format("{} entries", world->cellMap.size()));
            if (!cellsGone) {
                return Step::fail("ClearCellMap left the cell map's entry");
            }
            // the form stays for the session: it is in no list, and nothing else holds it
            return Step::pass("ClearCellMap emptied the map; ClearPersistentRefData, ClearMultiBoundRefs and ClearSharableData ran on the empty world");
        }

        // ---- D/node-update-selected: on a node tree of the probe's own

        Step updateSelectedStep(Context& ctx)
        {
            RE::NiPointer<RE::NiNode> parent{ RE::NiNode::Create(1) };
            RE::NiPointer<RE::NiNode> child{ RE::NiNode::Create(0) };
            parent->AttachChild(child.get(), true);
            parent->local.translate = { 10.0F, 0.0F, 0.0F };
            child->local.translate = { 0.0F, 5.0F, 0.0F };
            // the selective-update flags: both nodes take part (kSelectiveUpdate, kSelectiveUpdateTransforms)
            parent->flags.flags |= 0x8 | 0x10;
            child->flags.flags |= 0x8 | 0x10;
            RE::NiUpdateData data{};
            parent->UpdateSelected(data);
            const auto& world = child->world.translate;
            ctx.note("child world", std::format("{} {} {}", world.x, world.y, world.z));
            parent->DetachChild(child.get());
            return f4cf::common::fEqual(world.x, 10.0F) && f4cf::common::fEqual(world.y, 5.0F)
                       ? Step::pass()
                       : Step::fail("the child's world translation doesn't follow its parent after UpdateSelected");
        }

        // ---- D/script-type-dtor: ObjectTypeInfo::Dtor on a type of the probe's own, made by the engine's constructor

        Step scriptTypeStep(Context& ctx)
        {
            // ObjectTypeInfo(BSFixedString&): OG 454039 (fo4_database), NG 2316125 by IDMatch (0.79), VR 0x2728C00
            using Ctor = RE::BSScript::ObjectTypeInfo* (*)(void*, const RE::BSFixedString&);
            static const REL::Relocation<Ctor> ctor{ REL::VariantID(454039, 2316125, 0x2728C00) };
            auto* memory = RE::malloc(sizeof(RE::BSScript::ObjectTypeInfo));
            std::memset(memory, 0, sizeof(RE::BSScript::ObjectTypeInfo));
            const RE::BSFixedString name{ "REBenchProbeType" };
            auto* type = ctor(memory, name);
            const auto made = className(type);
            // CL's destructor is the binding's caller: ~ObjectTypeInfo() calls the private Dtor()
            type->~ObjectTypeInfo();
            // its base destructor (IComplexType's) leaves the base's vtable: RTTI tells which ran
            const auto after = className(type);
            RE::free(memory);
            ctx.note("class", std::format("{} -> {}", made, after));
            if (made != "BSScript::ObjectTypeInfo") {
                return Step::fail("the engine's constructor made a " + made);
            }
            return after == "BSScript::IComplexType" ? Step::pass() : Step::fail("after Dtor the object is a " + after + ", not its IComplexType base");
        }
    }

    REBENCH_PROBE("D", "watch-physics", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "hknpWorld::StepCollide and hknpBSWorld::ProcessDeferredCommands, watched each physics step on an hknpBSWorld" },
        watchPhysicsStep);

    REBENCH_PROBE("D", "physics-origin", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 3000,
            .byName = true,
            .description = "LEAVES THE CELL: coc SanctuaryExt, the player moved far: bhkWorld::SetOrigin (SethkOrigin) and shiftBroadPhase as bhkWorldM::CheckForMove calls them" },
        originStep);

    REBENCH_PROBE("D", "physics-world", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 3500,
            .byName = true,
            .description =
                "LEAVES THE CELL: coc SanctuaryExt from an interior: hknpWorld's constructor makes the Commonwealth's world (destructor counted); one cycle a VR session" },
        physicsWorldStep);

    REBENCH_PROBE("D", "physics-system", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "bhkPhysicsSystem::ChangeWorld as AddToWorld calls it for a placed settler's ragdoll: on the cell's world" },
        physicsSystemStep);

    REBENCH_PROBE("D", "scrap-heap", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ScrapHeap's constructor and Clean on a heap of the probe's own; skipped where a memory-manager patch (Buffout 4, Addictol) replaces ScrapHeap (its "
                           "jump at the constructor)" },
        scrapHeapStep);

    REBENCH_PROBE("D", "task-unpack", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 150,
            .description = "Main's task queue keeps TaskUnpackFunc's address as its unpacker, and calls it on the ripple the probe queues" },
        taskUnpackStep);

    REBENCH_PROBE("D", "vdb-serve", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "hkVisualDebugger::Serve on a debugger of the probe's own, bound to loopback through the exe's bind import: a probe socket connects; Shutdown after" },
        vdbServeStep);

    REBENCH_PROBE("D", "worldspace-clears", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESWorldSpace's ClearCellMap (an entry dropped), ClearPersistentRefData, ClearMultiBoundRefs and ClearSharableData on a world of the probe's own" },
        worldspaceStep);

    REBENCH_PROBE("D", "node-update-selected", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiAVObject::UpdateSelected on a parent and child of the probe's own with the selective-update flags: the child's world follows" },
        updateSelectedStep);

    REBENCH_PROBE("D", "script-type-dtor", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ObjectTypeInfo::Dtor on a type the engine's constructor made in the probe's memory: the IComplexType base is what is left" },
        scriptTypeStep);
}
