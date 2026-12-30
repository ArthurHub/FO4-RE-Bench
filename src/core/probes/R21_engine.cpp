// Round 21 (r21), engine: the TES and cell managers, script and VM functions, archives, the IO manager and model
// loader, record containers, regions, and the hook sites of the engine-fix mods. Each is judged by a tested binding, by
// the data it answers from, or by the change it makes to something the probe made itself.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r21_engine
{
    namespace
    {
        using namespace d_common;

        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID CONTAINER = 0x1930B;
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID MED_X = 0x33779;
        constexpr float CELL_SIZE = 4096.0f;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isClose(const float a_left, const float a_right, const float a_tolerance = 0.001f)
        {
            return std::abs(a_left - a_right) <= a_tolerance * (std::max)(1.0f, std::abs(a_right));
        }

        std::int32_t cellCoord(const float a_world)
        {
            return static_cast<std::int32_t>(std::floor(a_world / CELL_SIZE));
        }

        // =========================================================================================================
        // engine-stats: a hidden misc stat of the probe's own

        Step statsStep(Context& ctx)
        {
            using Manager = RE::MiscStatManager;
            using Type = Manager::MISC_STAT_TYPE;
            const RE::BSFixedString name("REBench R21");
            std::int32_t value = -1;
            const auto expect = [&](const std::int32_t a_want) {
                value = -1;
                return Manager::QueryStat(name, value) && value == a_want;
            };

            Manager::SetStat(Type::kHidden, name, "REBench R21", 7, false);
            if (!expect(7)) {
                return Step::fail(std::format("SetStat(7) left {}", value));
            }
            Manager::AddStat(Type::kHidden, name, "REBench R21", 99, false);
            if (!expect(7)) {
                return Step::fail(std::format("AddStat of a name in use left {}, not 7", value));
            }
            Manager::SetStat(Type::kHidden, name, "REBench R21", 42, false);
            if (!expect(42)) {
                return Step::fail(std::format("the second SetStat(42) left {}", value));
            }
            Manager::ModVal(name, 1, false);
            if (!expect(43)) {
                return Step::fail(std::format("ModVal(1) after SetStat(42) left {}", value));
            }
            const RE::BSFixedString added(std::format("REBench R21 {}", GetTickCount64()).c_str());
            if (Manager::QueryStat(added, value)) {
                return Step::fail("QueryStat knows a name nobody added");
            }
            Manager::AddStat(Type::kHidden, added, "REBench R21", 5, false);
            const bool known = Manager::QueryStat(added, value);
            ctx.note("AddStat of a new name", std::format("known {}, value {}", known, value));
            return known && value == 5 ? Step::pass() : Step::fail("AddStat of a new name didn't add it with its value");
        }

        // =========================================================================================================
        // engine-cells: TES's answers on the loaded area against its own fields

        std::optional<std::string> interiorCells(Context& ctx, RE::TES& a_tes, RE::TESObjectCELL& a_cell)
        {
            if (a_tes.GetCurrentCell() != a_tes.interiorCell || a_tes.interiorCell != &a_cell) {
                return "GetCurrentCell isn't the loaded interior";
            }
            const auto priority = std::to_underlying(a_tes.GetCellPriority(&a_cell, nullptr));
            if (priority != 1) {
                return std::format("GetCellPriority of the loaded interior is {}", priority);
            }
            // the exterior cells last visited stay in the grid
            if (const auto* left = a_tes.GetGridCellCell(0, 0); left && left->IsInterior()) {
                return "GetGridCellCell finds an interior in the grid";
            }
            float height = 0.0f;
            const bool found = a_tes.GetLandHeight(player().GetPosition(), height);
            ctx.note("GetLandHeight in the interior", std::format("{} {}", found, height));
            // without land it leaves the height alone, or gives the lowest one there is
            const bool none = isClose(height, 0.0f) || isClose(height, -2048.0f);
            return !found && none ? std::nullopt : std::optional<std::string>("GetLandHeight found land in an interior");
        }

        std::optional<std::string> exteriorCells(Context& ctx, RE::TES& a_tes, RE::TESObjectCELL& a_cell)
        {
            const auto* grid = a_tes.gridCells;
            const auto middle = grid->dimension / 2;
            auto* centre = grid->GetCell(middle, middle);
            if (!centre || a_tes.GetCurrentCell() != centre) {
                return "GetCurrentCell isn't the grid's middle cell";
            }
            const auto at = player().GetPosition();
            if (a_tes.GetGridCellCell(cellCoord(at.x), cellCoord(at.y)) != &a_cell) {
                return "GetGridCellCell at the player's coordinates isn't the player's cell";
            }

            auto last = static_cast<std::int32_t>(std::to_underlying(a_tes.GetCellPriority(centre, nullptr)));
            std::string priorities = std::to_string(last);
            for (auto x = middle + 1; x < grid->dimension; ++x) {
                auto* cell = grid->GetCell(x, middle);
                if (!cell) {
                    break;
                }
                const auto priority = static_cast<std::int32_t>(std::to_underlying(a_tes.GetCellPriority(cell, nullptr)));
                priorities += std::format(" {}", priority);
                if (priority < last) {
                    return "GetCellPriority falls with the distance: " + priorities;
                }
                last = priority;
            }
            ctx.note("GetCellPriority from the middle out", priorities);

            float height = 0.0f;
            float cellHeight = 0.0f;
            const bool found = a_tes.GetLandHeight(at, height);
            const bool cellFound = a_cell.GetLandHeight(at, cellHeight);
            ctx.note("GetLandHeight", std::format("{} {}, the cell's own {} {}", found, height, cellFound, cellHeight));
            if (found != cellFound || (found && !isClose(height, cellHeight))) {
                return "GetLandHeight and the cell's GetLandHeight differ";
            }

            auto* world = a_cell.GetWorldSpace();
            float highest = -99999.0f;
            const bool answered = world && world->GetMaxHeightAtPoint(at, highest);
            ctx.note("GetMaxHeightAtPoint", std::format("{} {} (the player at {})", answered, highest, at.z));
            // the height map is coarse, so it only has to be no lower than the land by more than a step of it
            if (answered && highest > -99998.0f && found && highest < height - 256.0f) {
                return "GetMaxHeightAtPoint is under the land";
            }
            return std::nullopt;
        }

        Step cellsStep(Context& ctx)
        {
            auto* tes = RE::TES::GetSingleton();
            auto* cell = player().GetParentCell();
            if (!tes || !cell) {
                return Step::skip("no loaded cell");
            }
            if (const auto none = std::to_underlying(tes->GetCellPriority(nullptr, nullptr)); none != 5) {
                return Step::fail(std::format("GetCellPriority(null) is {}, not 5", none));
            }
            const auto why = cell->IsInterior() ? interiorCells(ctx, *tes, *cell) : exteriorCells(ctx, *tes, *cell);
            return why ? Step::fail(*why) : Step::pass(cell->IsInterior() ? "an interior" : "an exterior");
        }

        // =========================================================================================================
        // engine-forms: the calendar, the console table, form IDs, plugins and models

        std::optional<std::string> calendarHolds(Context& ctx)
        {
            const auto* calendar = RE::Calendar::GetSingleton();
            const float hour = calendar->GetHour();
            const std::uint32_t day = calendar->GetDay();
            ctx.note("calendar", std::format("hour {} (gameHour {}), day {} (gameDay {})", hour, calendar->gameHour->value, day, calendar->gameDay->value));
            if (!isClose(hour, calendar->gameHour->value)) {
                return "Calendar::GetHour isn't gameHour";
            }
            return day == static_cast<std::uint32_t>(calendar->gameDay->value) ? std::nullopt : std::optional<std::string>("Calendar::GetDay isn't gameDay");
        }

        std::optional<std::string> functionDefs(Context& ctx)
        {
            std::uint32_t checked = 0;
            const auto check = [&](auto a_functions) -> std::optional<std::string> {
                for (auto& function : a_functions) {
                    // each table's last entry only marks its end; a mod blanks the name of one it replaces
                    const std::string_view name(function.functionName ? function.functionName : "");
                    if (name.starts_with("ADD NEW FUNCTIONS") || name.find_first_not_of(' ') == std::string_view::npos) {
                        continue;
                    }
                    if (const auto* found = RE::ScriptCompiler::GetFunctionDef(function.output.get()); found != &function) {
                        return std::format("GetFunctionDef({:#x}) isn't {}",
                            static_cast<std::uint32_t>(function.output.underlying()),
                            function.functionName ? function.functionName : "?");
                    }
                    ++checked;
                }
                return std::nullopt;
            };
            if (const auto why = check(RE::SCRIPT_FUNCTION::GetConsoleFunctions())) {
                return why;
            }
            if (const auto why = check(RE::SCRIPT_FUNCTION::GetScriptFunctions())) {
                return why;
            }
            ctx.note("GetFunctionDef", std::format("{} functions", checked));
            return RE::ScriptCompiler::GetFunctionDef(static_cast<RE::SCRIPT_OUTPUT>(1)) ? std::optional<std::string>("GetFunctionDef(1) finds a function") : std::nullopt;
        }

        std::optional<std::string> pluginFiles(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            std::uint32_t checked = 0;
            std::string twice;
            for (auto* file : handler->files) {
                if (!file) {
                    continue;
                }
                const std::string name(file->GetFilename());
                const auto* found = handler->GetListFile(name.c_str());
                if (!found || _stricmp(std::string(found->GetFilename()).c_str(), name.c_str()) != 0) {
                    return "GetListFile doesn't find " + name;
                }
                twice += found != file ? name + " " : "";
                ++checked;
            }
            ctx.note("GetListFile", std::format("{} files; in the list twice: {}", checked, twice.empty() ? "none" : twice));
            if (checked == 0) {
                return "TESDataHandler::files is empty";
            }
            return handler->GetListFile("rebench-no-such-file.esp") ? std::optional<std::string>("GetListFile finds a file that isn't there") : std::nullopt;
        }

        std::optional<std::string> nextId(Context& ctx)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            const auto id = handler->GetNextID();
            const auto then = handler->GetNextID();
            ctx.note("GetNextID", std::format("{:08X} then {:08X}", id, then));
            if (id < 0xFF000000 || RE::TESForm::GetFormByID(id)) {
                return "GetNextID isn't a free ID of the created forms";
            }
            // released IDs come first, and the game's list of them can hold one twice
            return then >= 0xFF000000 && !RE::TESForm::GetFormByID(then) ? std::nullopt : std::optional<std::string>("GetNextID gave a taken ID");
        }

        std::optional<std::string> formModels(Context& ctx)
        {
            std::uint32_t checked = 0;
            for (auto* item : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!item) {
                    continue;
                }
                const char* got = RE::TESModel::GetFormModel(item);
                const char* want = static_cast<RE::TESModel*>(item)->GetModel();
                if (std::string_view(got ? got : "") != std::string_view(want ? want : "")) {
                    return std::format("GetFormModel of {:08X} is '{}', its model '{}'", item->GetFormID(), got ? got : "null", want ? want : "null");
                }
                ++checked;
            }
            ctx.note("GetFormModel", std::format("{} misc items", checked));
            return checked ? std::nullopt : std::optional<std::string>("no misc item");
        }

        Step formsStep(Context& ctx)
        {
            for (auto* check : { calendarHolds, functionDefs, pluginFiles, nextId, formModels }) {
                if (const auto why = check(ctx)) {
                    return Step::fail(*why);
                }
            }
            return Step::pass();
        }

        // =========================================================================================================
        // engine-container: an object list of the probe's own

        Step containerStep(Context& ctx)
        {
            auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
            auto* medX = RE::TESForm::GetFormByID<RE::TESBoundObject>(MED_X);
            if (!stimpak || !medX) {
                return Step::fail("the stimpak or Med-X record isn't loaded");
            }
            if (!RE::TESContainer::ContainerCanHoldType(RE::ENUM_FORM_ID::kWEAP) || !RE::TESContainer::ContainerCanHoldType(RE::ENUM_FORM_ID::kLVLI)) {
                return Step::fail("ContainerCanHoldType refuses a weapon or a leveled list");
            }
            if (RE::TESContainer::ContainerCanHoldType(RE::ENUM_FORM_ID::kWRLD) || RE::TESContainer::ContainerCanHoldType(RE::ENUM_FORM_ID::kQUST)) {
                return Step::fail("ContainerCanHoldType takes a worldspace or a quest");
            }

            // only the list's two fields are used: none of the calls goes through the vtable
            alignas(RE::TESContainer) std::array<std::byte, sizeof(RE::TESContainer)> storage{};
            auto& list = *reinterpret_cast<RE::TESContainer*>(storage.data());

            const auto* first = list.AddObjectWithExtra(stimpak, 2, nullptr);
            const auto* again = list.AddObjectWithExtra(stimpak, 3, nullptr);
            const auto* other = list.AddObjectWithExtra(medX, 1, nullptr);
            const auto entries = list.numContainerObjects;
            const auto stimpaks = list.GetObjectCount(stimpak);
            const auto medXs = list.GetObjectCount(medX);
            const bool has = list.HasObject(stimpak) && list.HasObject(medX);
            ctx.note("after the adds", std::format("{} entries, {} stimpaks, {} Med-X, has both {}", entries, stimpaks, medXs, has));

            RE::ContainerObject* entry = nullptr;
            for (std::uint32_t i = 0; i < list.numContainerObjects; ++i) {
                if (list.containerObjects[i] && list.containerObjects[i]->obj == stimpak) {
                    entry = list.containerObjects[i];
                }
            }
            if (entry) {
                list.RemoveContainerObject(entry);
            }
            const auto left = list.numContainerObjects;
            const auto gone = list.GetObjectCount(stimpak);
            const bool still = list.HasObject(stimpak);
            const auto kept = list.GetObjectCount(medX);
            list.FreeObjectList();
            ctx.note("after the removal", std::format("{} entries, {} stimpaks (has {}), {} Med-X; {} entries once freed", left, gone, still, kept, list.numContainerObjects));

            if (!first || first != again || !other || entries != 2 || stimpaks != 5 || medXs != 1 || !has) {
                return Step::fail("AddObjectWithExtra didn't add up equal entries");
            }
            if (!entry || left != 1 || gone != 0 || still || kept != 1) {
                return Step::fail("RemoveContainerObject didn't take out the stimpaks alone");
            }
            return list.numContainerObjects == 0 && list.GetObjectCount(medX) == 0 ? Step::pass() : Step::fail("FreeObjectList left entries");
        }

        // =========================================================================================================
        // engine-archive: a file of an archive through the directory's reader, against BSResource::GetStream

        Step archiveStep(Context& ctx)
        {
            namespace Directory = RE::BSResource::SDirectory2;
            constexpr const char* path = "Interface\\HUDMenu.swf";
            // of an archive the game doesn't keep in memory (SResourceArchiveMemoryCacheList): those have no async stream, and
            // Retrieve reads through the null pointer
            constexpr const char* asyncPath = "Meshes\\MarkerXHeading.nif";

            RE::BSResource::ID id{};
            id.GenerateFromPath(path);
            RE::BSTSmartPointer<RE::BSResource::Stream> want;
            if (RE::BSResource::GetStream(id, want) != RE::BSResource::ErrorCode::kNone || !want) {
                return Step::skip("HUDMenu.swf isn't in an archive here");
            }
            RE::BSResource::ID asyncId{};
            asyncId.GenerateFromPath(asyncPath);
            RE::BSTSmartPointer<RE::BSResource::Stream> wantAsync;
            if (RE::BSResource::GetStream(asyncId, wantAsync) != RE::BSResource::ErrorCode::kNone || !wantAsync) {
                return Step::skip("MarkerXHeading.nif isn't in an archive here");
            }
            RE::BSResource::ID missing{};
            missing.GenerateFromPath("Interface\\rebench-no-such-file.swf");

            bool found = false;
            bool foundMissing = false;
            bool opened = false;
            bool openedAsync = false;
            RE::BSTSmartPointer<RE::BSResource::Stream> stream;
            RE::BSTSmartPointer<RE::BSResource::AsyncStream> async;
            {
                // the reader holds the directory's lock: nothing else is read inside
                auto reader = Directory::GetReader();
                foundMissing = Directory::Exists(*reader, missing);
                found = Directory::Exists(*reader, id);
                opened = found && Directory::Retrieve(*reader, stream);
            }
            {
                auto reader = Directory::GetReader();
                openedAsync = Directory::Exists(*reader, asyncId) && Directory::Retrieve(*reader, async);
            }
            ctx.note("directory",
                std::format("found {}, a missing file {}, stream {} ({}), async stream {} ({})",
                    found,
                    foundMissing,
                    opened,
                    className(stream.get()),
                    openedAsync,
                    className(async.get())));
            if (!found || foundMissing) {
                return Step::fail("SDirectory2::Exists answers wrong");
            }
            if (!opened || !stream || !openedAsync || !async) {
                return Step::fail("SDirectory2::Retrieve gave no stream");
            }
            const auto size = want->GetTotalSize();
            const auto asyncSize = wantAsync->GetTotalSize();
            ctx.note("sizes", std::format("GetStream {} and {}, Retrieve {}, async {}", size, asyncSize, stream->GetTotalSize(), async->GetTotalSize()));
            if (size == 0 || asyncSize == 0 || asyncSize == size || stream->GetTotalSize() != size || async->GetTotalSize() != asyncSize) {
                return Step::fail("the streams' sizes differ");
            }
            std::array<char, 16> wantBytes{};
            std::array<char, 16> bytes{};
            std::uint64_t wantRead = 0;
            std::uint64_t read = 0;
            const bool readable = want->DoOpen() == RE::BSResource::ErrorCode::kNone && stream->DoOpen() == RE::BSResource::ErrorCode::kNone;
            if (readable) {
                want->DoRead(wantBytes.data(), wantBytes.size(), wantRead);
                stream->DoRead(bytes.data(), bytes.size(), read);
                want->DoClose();
                stream->DoClose();
            }
            if (!readable || wantRead != bytes.size() || read != wantRead || bytes != wantBytes) {
                return Step::fail(std::format("the streams read apart: {} and {} bytes", wantRead, read));
            }

            std::array<char, MAX_PATH> buffer{};
            const char* const whole = "Data/Meshes/Weapons/Test.nif";
            const char* const bare = "Weapons/Test.nif";
            const char* inPlace = RE::BSResource::PrepareName(buffer.data(), static_cast<std::uint32_t>(buffer.size()), whole, "MESHES\\");
            const char* made = RE::BSResource::PrepareName(buffer.data(), static_cast<std::uint32_t>(buffer.size()), bare, "MESHES\\");
            ctx.note("PrepareName", std::format("{} / {}", inPlace ? inPlace : "null", made ? made : "null"));
            return inPlace == whole + 5 && made == buffer.data() && std::string_view(made) == "MESHES\\Weapons/Test.nif"
                       ? Step::pass()
                       : Step::fail("PrepareName doesn't find the folder in a path, or doesn't put it before a path without one");
        }

        // =========================================================================================================
        // engine-vm-freeze: the VM's clock and freeze flag

        struct FreezeState
        {
            std::uint32_t since = 0;
            bool frozen = false;
        };

        Step freezeStep(Context& ctx)
        {
            constexpr std::uint32_t FREEZE_FRAMES = 240;
            auto& state = ctx.state<FreezeState>();
            auto* vm = RE::GameVM::GetSingleton();
            const auto& flag = vm->GetMember(&RE::GameVM::frozen);
            auto* machine = static_cast<RE::BSScript::Internal::VirtualMachine*>(vm->GetVM().get());
            if (!state.frozen) {
                if (flag) {
                    return Step::skip("the VM is frozen already (a save or load)");
                }
                const auto before = vm->GetMember(&RE::GameVM::currentTime);
                const auto time = vm->GetCurrentVMTime();
                const auto after = vm->GetMember(&RE::GameVM::currentTime);
                ctx.note("GetCurrentVMTime", std::format("{} (the field {} to {})", time, before, after));
                if (time < before || time > after) {
                    return Step::fail("GetCurrentVMTime isn't currentTime");
                }
                vm->Freeze(true);
                state.frozen = true;
                state.since = ctx.frame();
                if (!flag) {
                    return Step::fail("Freeze(true) left the flag off");
                }
                return Step::next();
            }
            const bool stopped = machine->AllStacksFrozen();
            if (!stopped && ctx.frame() - state.since < FREEZE_FRAMES) {
                return Step::next();
            }
            const auto running = machine->allRunningStacks.size();
            vm->Freeze(false);
            ctx.note("AllStacksFrozen", std::format("{} after {} frames, {} running stacks", stopped, ctx.frame() - state.since, running));
            if (flag) {
                return Step::fail("Freeze(false) left the flag on");
            }
            return stopped ? Step::pass() : Step::fail("AllStacksFrozen never came true with the VM frozen");
        }

        // =========================================================================================================
        // engine-frame-calls: what the main loop calls each frame

        std::vector<re::WatchSpec> frameSpecs()
        {
            static const REL::Relocation<std::uintptr_t> renderSafe{ REL::RelocationID(1343068, 2251305) };
            static const REL::Relocation<std::uintptr_t> postRender{ REL::RelocationID(890788, 2251306) };
            static const REL::Relocation<std::uintptr_t> overflows{ REL::RelocationID(857394, 2251364) };
            static const REL::Relocation<std::uintptr_t> updateQueue{ REL::RelocationID(1338062, 2275041) };
            return {
                { .binding = "GameVM::DispatchRenderSafeCalls",
                    .function = renderSafe.address(),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    .shape = re::WatchShape::ThisFloatInts },
                { .binding = "GameVM::DispatchPostRenderCalls",
                    .function = postRender.address(),
                    .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" },
                    .shape = re::WatchShape::ThisFloatInts },
                { .binding = "GameVM::HandleOverflows", .function = overflows.address(), .prologues = { "405741564883EC58", "4055535657", "4055535657", "405741564883EC58" } },
                { .binding = "IOManager::UpdateQueue", .function = updateQueue.address(), .prologues = { "4053554156", "4053554156", "4053554156", "4053554156" } },
            };
        }

        Step frameCallsStep(Context& ctx)
        {
            constexpr std::uint32_t WATCHED_FRAMES = 30;
            if (ctx.step() != 0 && ctx.frame() < WATCHED_FRAMES) {
                return Step::next();
            }
            const auto specs = frameSpecs();
            const auto watches = installAll(ctx, specs);
            if (ctx.step() == 0) {
                return Step::next();
            }
            const auto main = GetCurrentThreadId();
            std::uint32_t judged = 0;
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!watches[i]->written()) {
                    continue; // another mod's hook sits on it: installAll noted it
                }
                std::uint32_t elsewhere = 0;
                const void* want = i == 3 ? static_cast<const void*>(RE::IOManager::GetSingleton()) : RE::GameVM::GetSingleton();
                const auto why = judge(ctx, specs[i], *watches[i], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    if (a_call.args[0] != reinterpret_cast<std::uint64_t>(want)) {
                        return std::format("called on {:#x}, not on its singleton", a_call.args[0]);
                    }
                    elsewhere += a_call.thread != main;
                    if (i < 2 && !(a_call.floats[0] >= 0.0f && a_call.floats[0] < 1000.0f)) {
                        return std::format("its budget is {} ms", a_call.floats[0]);
                    }
                    return std::nullopt;
                });
                if (why) {
                    return Step::fail(*why);
                }
                ctx.note(std::string(specs[i].binding) + ": kept calls / on another thread", std::format("{} / {}", watches[i]->recent().size(), elsewhere));
                ++judged;
            }
            return judged ? Step::pass(std::format("{} of {} seen", judged, specs.size())) : Step::skip("no hook could be written");
        }

        // =========================================================================================================
        // engine-reference: a toolbox of the probe's own

        struct ReferenceState
        {
            enum class Phase : std::uint8_t
            {
                Anchoring,
                Loading,
                Disabling,
                Enabling,
                Reloading,
            };

            RE::ObjectRefHandle anchor;
            RE::ObjectRefHandle handle;
            Phase phase = Phase::Anchoring;
            std::uint32_t since = 0;
        };

        Step endReference(Context& ctx, const ReferenceState& a_state, Step a_step)
        {
            for (const auto& handle : { a_state.handle, a_state.anchor }) {
                if (const auto reference = handle.get()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
            }
            return a_step;
        }

        /**
         * The toolbox the distance counts from: PlaceAtMeAtDistance reads the local transform of its target's 3D, and that
         * of VR's player isn't where the player is.
         */
        Step placeAnchor(Context& ctx, ReferenceState& a_state)
        {
            auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(CONTAINER);
            auto position = player().GetPosition();
            position.x += std::sin(player().data.angle.z) * 200.0f;
            position.y += std::cos(player().data.angle.z) * 200.0f;
            a_state.anchor = form ? f4cf::game::placeInWorld(*form, position, 0.0f) : RE::ObjectRefHandle();
            const auto anchor = a_state.anchor.get();
            if (!anchor) {
                return Step::fail("no toolbox was placed to count from");
            }
            ctx.ownRef(anchor->GetFormID());
            const auto* body = player().Get3D();
            const auto at = player().GetPosition();
            ctx.note("the player's 3D, local place from the player",
                body ? std::format("{:.1f} units", std::hypot(body->local.translate.x - at.x, body->local.translate.y - at.y)) : std::string("none"));
            a_state.since = ctx.frame();
            return Step::next();
        }

        Step placeReference(Context& ctx, ReferenceState& a_state, RE::TESObjectREFR& a_anchor)
        {
            constexpr std::int32_t DISTANCE = 128;
            auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(CONTAINER);
            if (!form) {
                return Step::fail("the toolbox record isn't loaded");
            }
            a_state.handle = RE::ScriptUtil::PlaceAtMeAtDistance(&a_anchor, form, 1, DISTANCE, 0, 1.0f, false);
            const auto reference = a_state.handle.get();
            if (!reference) {
                return Step::fail("PlaceAtMeAtDistance placed nothing");
            }
            ctx.ownRef(reference->GetFormID());
            const auto at = a_anchor.GetPosition();
            const auto placed = reference->GetPosition();
            const float distance = std::hypot(placed.x - at.x, placed.y - at.y);
            ctx.note("PlaceAtMeAtDistance", std::format("{:08X} at {:.1f} units across, {:.1f} up", reference->GetFormID(), distance, placed.z - at.z));
            if (reference->GetObjectReference() != form || std::abs(distance - static_cast<float>(DISTANCE)) > 16.0f) {
                return endReference(ctx, a_state, Step::fail("PlaceAtMeAtDistance didn't place the toolbox 128 units away"));
            }
            a_state.phase = ReferenceState::Phase::Loading;
            a_state.since = ctx.frame();
            return Step::next();
        }

        Step reloadReference(Context& ctx, ReferenceState& a_state, RE::TESObjectREFR& a_reference)
        {
            auto* loader = RE::ModelLoader::GetSingleton();
            auto* io = RE::IOManager::GetSingleton();
            const auto priority = RE::TES::GetSingleton()->GetCellPriority(a_reference.GetParentCell(), nullptr);
            a_reference.Set3D(nullptr, false);
            if (a_reference.Get3D()) {
                return endReference(ctx, a_state, Step::fail("Set3D(null) left the 3D"));
            }
            loader->QueueReference(&a_reference, priority, false);
            io->LoadQueuedPriority(priority);
            ctx.note("QueueReference",
                std::format("{} at priority {}: 3D {} right after LoadQueuedPriority", className(loader), std::to_underlying(priority), a_reference.Get3D() ? "back" : "not back"));
            a_state.phase = ReferenceState::Phase::Reloading;
            a_state.since = ctx.frame();
            return Step::next();
        }

        Step referenceStep(Context& ctx)
        {
            using Phase = ReferenceState::Phase;
            constexpr std::uint32_t WAIT_FRAMES = 300;
            auto& state = ctx.state<ReferenceState>();
            if (ctx.step() == 0) {
                return placeAnchor(ctx, state);
            }
            const auto reference = (state.phase == Phase::Anchoring ? state.anchor : state.handle).get();
            if (!reference) {
                return endReference(ctx, state, Step::fail("the toolbox is gone"));
            }
            const bool late = ctx.frame() - state.since > WAIT_FRAMES;
            const auto enter = [&](const Phase a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                return Step::next();
            };
            switch (state.phase) {
            case Phase::Anchoring:
                if (!reference->Get3D()) {
                    return late ? endReference(ctx, state, Step::fail("the first toolbox never got its 3D")) : Step::next();
                }
                return placeReference(ctx, state, *reference);
            case Phase::Loading:
                if (!reference->Get3D()) {
                    return late ? endReference(ctx, state, Step::fail("the toolbox never got its 3D")) : Step::next();
                }
                reference->SetAngleOnReferenceY(0.5f);
                if (!isClose(reference->data.angle.y, 0.5f)) {
                    return endReference(ctx, state, Step::fail(std::format("SetAngleOnReferenceY(0.5) left {}", reference->data.angle.y)));
                }
                reference->SetAngleOnReferenceY(0.0f);
                RE::Script::AddPendingDisabledReference(reference.get(), false);
                return enter(Phase::Disabling);
            case Phase::Disabling:
                if (!reference->IsDisabled()) {
                    return late ? endReference(ctx, state, Step::fail("AddPendingDisabledReference never disabled it")) : Step::next();
                }
                // an enable in the frame of the disable never loads the 3D
                if (ctx.frame() - state.since < 10) {
                    return Step::next();
                }
                RE::Script::AddPendingEnabledReference(reference.get());
                return enter(Phase::Enabling);
            case Phase::Enabling:
                if (reference->IsDisabled() || !reference->Get3D()) {
                    return late ? endReference(ctx, state, Step::fail("AddPendingEnabledReference never brought it back")) : Step::next();
                }
                return reloadReference(ctx, state, *reference);
            case Phase::Reloading:
                if (reference->Get3D()) {
                    return endReference(ctx, state, Step::pass(std::format("the 3D back after {} frames", ctx.frame() - state.since)));
                }
                return late ? endReference(ctx, state, Step::fail("QueueReference never loaded the 3D again")) : Step::next();
            }
            return Step::fail("no such phase");
        }

        // =========================================================================================================
        // engine-regions: the regions' data lists and outlines

        /**
         * Whether (a_x, a_y) is inside a closed polygon, by the crossings of a ray along x.
         */
        bool isInside(const std::vector<RE::NiPoint2>& a_points, const float a_x, const float a_y)
        {
            bool inside = false;
            for (std::size_t i = 0, j = a_points.size() - 1; i < a_points.size(); j = i++) {
                const auto& from = a_points[j];
                const auto& to = a_points[i];
                if ((to.y > a_y) != (from.y > a_y) && a_x < (from.x - to.x) * (a_y - to.y) / (from.y - to.y) + to.x) {
                    inside = !inside;
                }
            }
            return inside;
        }

        struct OutlineCount
        {
            std::uint32_t outlines = 0;
            std::uint32_t inside = 0;
            std::uint32_t outside = 0;
            std::uint32_t apart = 0;
        };

        void judgeOutline(const RE::TESRegionPointList& a_list, OutlineCount& a_count)
        {
            std::vector<RE::NiPoint2> points;
            for (const auto* point : a_list.points) {
                if (point) {
                    points.push_back(point->point);
                }
            }
            if (points.size() < 3) {
                return;
            }
            ++a_count.outlines;
            constexpr int SAMPLES = 6;
            const auto [left, right] = std::ranges::minmax(points, {}, &RE::NiPoint2::x);
            const auto [bottom, top] = std::ranges::minmax(points, {}, &RE::NiPoint2::y);
            for (int x = 0; x < SAMPLES; ++x) {
                for (int y = 0; y < SAMPLES; ++y) {
                    // off the round numbers the outlines are drawn on, and a little past the box on each side
                    const float fractionX = -0.0937f + 1.187f * static_cast<float>(x) / (SAMPLES - 1);
                    const float fractionY = -0.0713f + 1.139f * static_cast<float>(y) / (SAMPLES - 1);
                    RE::TESRegionPoint sample{};
                    sample.point.x = left.x + (right.x - left.x) * fractionX;
                    sample.point.y = bottom.y + (top.y - bottom.y) * fractionY;
                    const bool want = isInside(points, sample.point.x, sample.point.y);
                    ++(want ? a_count.inside : a_count.outside);
                    if (a_list.IsInsideRegion(&sample) != want) {
                        ++a_count.apart;
                    }
                }
            }
        }

        Step regionsStep(Context& ctx)
        {
            constexpr std::array KINDS{ RE::REGION_DATA_ID::kGeneralID,
                RE::REGION_DATA_ID::kObjectsID,
                RE::REGION_DATA_ID::kWeatherID,
                RE::REGION_DATA_ID::kMapID,
                RE::REGION_DATA_ID::kLandscapeID,
                RE::REGION_DATA_ID::kGrassID,
                RE::REGION_DATA_ID::kSoundID };
            std::vector<RE::TESRegion*> regions;
            {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock guard{ lock };
                if (forms) {
                    for (const auto& [id, form] : *forms) {
                        if (form && form->GetFormType() == RE::ENUM_FORM_ID::kREGN) {
                            regions.push_back(static_cast<RE::TESRegion*>(form));
                        }
                    }
                }
            }
            std::uint32_t found = 0;
            OutlineCount outlines;
            for (auto* region : regions) {
                if (region->dataList) {
                    for (const auto kind : KINDS) {
                        RE::TESRegionData* want = nullptr;
                        for (auto* data : region->dataList->data) {
                            if (data && data->GetID() == kind && !want) {
                                want = data;
                            }
                        }
                        const auto* got = region->dataList->Find(kind);
                        if (got != want) {
                            return Step::fail(
                                std::format("region {:08X}: Find({}) is a {}, the list has a {}", region->GetFormID(), std::to_underlying(kind), className(got), className(want)));
                        }
                        found += want ? 1 : 0;
                    }
                }
                if (region->pointLists) {
                    for (const auto* list : *region->pointLists) {
                        if (list) {
                            judgeOutline(*list, outlines);
                        }
                    }
                }
            }
            ctx.note("regions",
                std::format("{}: {} data found, {} outlines, {} points inside, {} outside, {} answered apart",
                    regions.size(),
                    found,
                    outlines.outlines,
                    outlines.inside,
                    outlines.outside,
                    outlines.apart));
            if (found == 0 || outlines.inside == 0 || outlines.outside == 0) {
                return Step::skip("no region with data and an outline is loaded");
            }
            // an outline that crosses itself may be read another way
            return outlines.apart * 50 <= outlines.inside + outlines.outside ? Step::pass() : Step::fail("IsInsideRegion and the probe's own test differ on more than 2%");
        }

        // =========================================================================================================
        // engine-main: the message pump, the loading flag and a block's size

        Step mainStep(Context& ctx)
        {
            const bool canLoad = RE::Main::GetCanLoad();
            ctx.note("GetCanLoad", canLoad ? "true" : "false");
            if (!canLoad) {
                return Step::fail("GetCanLoad is false with the data loaded");
            }

            auto* window = reinterpret_cast<HWND>(RE::Main::GetSingleton()->hwnd);
            if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) {
                ctx.note("ProcessWindowsMessages", "not called: the window is another thread's");
            } else {
                constexpr UINT MESSAGE = WM_APP + 0x3A5; // no window procedure knows it
                MSG waiting{};
                if (!PostMessageW(window, MESSAGE, 0, 0) || !PeekMessageW(&waiting, window, MESSAGE, MESSAGE, PM_NOREMOVE)) {
                    return Step::fail("the probe's message didn't reach the queue");
                }
                RE::Main::ProcessWindowsMessages();
                if (PeekMessageW(&waiting, window, MESSAGE, MESSAGE, PM_REMOVE)) {
                    return Step::fail("ProcessWindowsMessages left the probe's message in the queue");
                }
                ctx.note("ProcessWindowsMessages", "took the probe's message");
            }

            static const REL::Relocation<std::uintptr_t> allocate{ REL::RelocationID(652767, 2267872) };
            const auto* code = reinterpret_cast<const std::uint8_t*>(allocate.address()); // NOLINT(performance-no-int-to-ptr)
            constexpr std::array<std::uint8_t, 5> PROLOGUE{ 0x48, 0x89, 0x5C, 0x24, 0x10 };
            if (!std::equal(PROLOGUE.begin(), PROLOGUE.end(), code)) {
                return Step::pass("without MemoryManager::Size: a mod replaced the allocator");
            }
            auto& memory = RE::MemoryManager::GetSingleton();
            std::string sizes;
            bool holds = true;
            for (const std::size_t size : { 24u, 200u, 3000u, 100000u }) {
                void* block = memory.Allocate(size, 16, false);
                const auto got = memory.Size(block);
                memory.Deallocate(block, false);
                sizes += std::format("{}:{} ", size, got);
                holds = holds && got >= size && got <= size * 2 + 64;
            }
            ctx.note("MemoryManager::Size", sizes);
            return holds ? Step::pass() : Step::fail("MemoryManager::Size doesn't fit the blocks: " + sizes);
        }

        // =========================================================================================================
        // engine-stage-sink: a sink of the probe's own among the stage events' sinks, and out again

        class StageSink : public RE::BSTEventSink<RE::MainStatus::StageEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MainStatus::StageEvent&, RE::BSTEventSource<RE::MainStatus::StageEvent>*) override
            {
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        /**
         * The event source RegisterForStageEvents adds to, from the getter its first call goes to (at +D on each runtime).
         */
        RE::BSTEventSource<RE::MainStatus::StageEvent>* stageSource()
        {
            using Getter = RE::BSTEventSource<RE::MainStatus::StageEvent>*();
            static const REL::Relocation<std::uintptr_t> add{ REL::RelocationID(624645, 2228981) };
            const auto call = add.address() + 0xD;
            if (*reinterpret_cast<const std::uint8_t*>(call) != 0xE8) {
                return nullptr;
            }
            return reinterpret_cast<Getter*>(call + 5 + *reinterpret_cast<const std::int32_t*>(call + 1))();
        }

        Step stageSinkStep(Context& ctx)
        {
            static StageSink sink;
            const auto* source = stageSource();
            if (!source) {
                return Step::fail("RegisterForStageEvents doesn't start with the source's getter");
            }
            // BSTEventSource's sinks
            const auto& sinks = REL::RelocateMember<RE::BSTArray<const void*>>(source, 0x8);
            const auto count = [&] {
                return std::ranges::count(sinks, static_cast<const void*>(static_cast<RE::BSTEventSink<RE::MainStatus::StageEvent>*>(&sink)));
            };
            const auto others = sinks.size();
            std::string handlers;
            for (const auto* each : sinks) {
                handlers += className(each) + " ";
            }
            RE::MainStatus::RegisterForStageEvents(&sink);
            const auto after = count();
            const auto grown = sinks.size();
            RE::MainStatus::UnregisterForStageEvents(&sink);
            ctx.note("sinks", std::format("{} -> {} -> {}: {}", others, grown, sinks.size(), handlers));
            return after == 1 && grown == others + 1 && count() == 0 && sinks.size() == others ? Step::pass() : Step::fail("the sink doesn't come and go in the source's list");
        }

        // =========================================================================================================
        // engine-load: a save of the probe's own, loaded; the load's own functions

        std::vector<re::WatchSpec> loadSpecs()
        {
            static const REL::Relocation<std::uintptr_t> loadGame{ REL::RelocationID(428960, 2251331) };
            static const REL::Relocation<std::uintptr_t> endSaveLoad{ REL::RelocationID(17473, 2251329) };
            static const REL::Relocation<std::uintptr_t> freeze{ REL::RelocationID(553153, 2251315) };
            static const REL::Relocation<std::uintptr_t> loadInterior{ REL::RelocationID(1096651, 2192047) };
            static const REL::Relocation<std::uintptr_t> leaveInterior{ REL::RelocationID(1386854, 2192048) };
            static const REL::Relocation<std::uintptr_t> queueReference{ REL::RelocationID(83541, 2191867) };
            static const REL::Relocation<std::uintptr_t> addPostProcess{ REL::RelocationID(260486, 2275042) };
            static const REL::Relocation<std::uintptr_t> loadPriority{ REL::RelocationID(1310667, 2275043) };
            static const REL::Relocation<std::uintptr_t> queueMe{ REL::RelocationID(312704, 2275108) };
            return {
                { .binding = "GameVM::LoadGame", .function = loadGame.address(), .prologues = { "415441564883EC68", "415441564883EC68", "415441564883EC68", "415441564883EC68" } },
                { .binding = "GameVM::EndSaveLoad", .function = endSaveLoad.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "GameVM::Freeze", .function = freeze.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "TES::LoadInterior", .function = loadInterior.address(), .prologues = { "4053555657", "4C89442418", "4C89442418", "4053555657" } },
                { .binding = "TES::LeaveInterior", .function = leaveInterior.address(), .prologues = { "488BC4534883EC70", "48895C2410", "48895C2410", "488BC4534883EC70" } },
                { .binding = "ModelLoader::QueueReference", .function = queueReference.address(), .prologues = { "44884C2420", "44884C2420", "44884C2420", "44884C2420" } },
                { .binding = "IOManager::AddPostProcessTask", .function = addPostProcess.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                { .binding = "IOManager::LoadQueuedPriority",
                    .function = loadPriority.address(),
                    .prologues = { "4053564883EC48", "4053564883EC48", "4053564883EC48", "4053564883EC48" } },
                { .binding = "QueuedFile::QueueMe", .function = queueMe.address(), .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
            };
        }

        struct LoadState
        {
            std::string save;
            bool loading = false;
            int settled = 0;
            std::uint32_t since = 0;
            std::vector<re::WatchSpec> specs;
            std::vector<re::Watch*> watches;
        };

        // the calls of QueueReference whose second argument was no reference by its RTTI
        std::atomic<std::uint32_t> g_wrongReferences = 0;
        // how often QueueMe was called on each class
        std::mutex g_taskLock;
        std::map<std::string, std::uint32_t> g_tasks;

        bool isLoaded()
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && !ui->GetMenuOpen("LoadingMenu") && player().GetParentCell() && player().Get3D();
        }

        /**
         * The object a call of each watch must be on; null where it is judged at the call instead.
         */
        const void* loadTarget(const std::string_view a_binding)
        {
            if (a_binding.starts_with("GameVM::")) {
                return RE::GameVM::GetSingleton();
            }
            if (a_binding.starts_with("TES::")) {
                return RE::TES::GetSingleton();
            }
            if (a_binding.starts_with("IOManager::")) {
                return RE::IOManager::GetSingleton();
            }
            return a_binding.starts_with("ModelLoader::") ? RE::ModelLoader::GetSingleton() : nullptr;
        }

        Step startSave(Context& ctx, LoadState& a_state)
        {
            a_state.specs = loadSpecs();
            a_state.watches = installAll(ctx, a_state.specs);
            g_wrongReferences = 0;
            {
                const std::scoped_lock guard{ g_taskLock };
                g_tasks.clear();
            }
            for (std::size_t i = 0; i < a_state.specs.size(); ++i) {
                a_state.watches[i]->clear();
                if (a_state.specs[i].binding == "ModelLoader::QueueReference") {
                    a_state.watches[i]->setAfter([](const re::WatchCall& a_call) {
                        // NOLINTNEXTLINE(performance-no-int-to-ptr)
                        const auto* reference = reinterpret_cast<const RE::TESObjectREFR*>(a_call.args[1]);
                        const auto type = reference ? reference->GetFormType() : RE::ENUM_FORM_ID::kNONE;
                        // a placed reference, an actor, or one of the projectiles' own types
                        if (type < RE::ENUM_FORM_ID::kREFR || type > RE::ENUM_FORM_ID::kPHZD) {
                            ++g_wrongReferences;
                        }
                    });
                } else if (a_state.specs[i].binding == "QueuedFile::QueueMe") {
                    a_state.watches[i]->setAfter([](const re::WatchCall& a_call) {
                        // the loads come on several threads
                        const auto name = className(reinterpret_cast<const void*>(a_call.args[0])); // NOLINT(performance-no-int-to-ptr)
                        const std::scoped_lock guard{ g_taskLock };
                        ++g_tasks[name];
                    });
                }
            }
            a_state.save = ctx.makeSaveName();
            RE::Console::ExecuteCommand(std::format("save \"{}\"", a_state.save).c_str());
            return Step::next();
        }

        Step judgeLoad(Context& ctx, LoadState& a_state)
        {
            std::string failure;
            for (std::size_t i = 0; i < a_state.specs.size(); ++i) {
                auto& watch = *a_state.watches[i];
                if (!watch.written()) {
                    continue; // another mod's hook sits on it: installAll noted it
                }
                const auto* want = loadTarget(a_state.specs[i].binding);
                const auto why = judgeSeen(ctx, a_state.specs[i], watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return want && a_call.args[0] != reinterpret_cast<std::uint64_t>(want) ? std::optional(std::format("called on {:#x}, not on its singleton", a_call.args[0]))
                                                                                           : std::nullopt;
                });
                if (why && failure.empty()) {
                    failure = *why;
                }
            }
            if (!failure.empty()) {
                return Step::fail(failure);
            }
            std::string tasks;
            bool unnamed = false;
            {
                const std::scoped_lock guard{ g_taskLock };
                for (const auto& [name, count] : g_tasks) {
                    tasks += std::format("{} {}, ", name, count);
                    // every queued file has a class of its own; an object without RTTI is none
                    unnamed = unnamed || name == "?" || name == "no object" || name == "QueuedFile";
                }
            }
            ctx.note("QueueMe's tasks", tasks);
            ctx.note("QueueReference on something else", std::to_string(g_wrongReferences.load()));
            if (g_wrongReferences > 0 || unnamed) {
                return Step::fail("QueueReference or QueueMe took something else");
            }
            return a_state.watches[0]->written() && a_state.watches[0]->calls() == 0 ? Step::fail("the load never called GameVM::LoadGame") : Step::pass();
        }

        Step loadStep(Context& ctx)
        {
            constexpr int SETTLED_FRAMES = 60;
            constexpr std::uint32_t SAVE_FRAMES = 1800;
            constexpr std::uint32_t LOAD_FRAMES = 9000;
            auto& state = ctx.state<LoadState>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (ctx.step() == 0) {
                return startSave(ctx, state);
            }
            if (!state.loading) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.save) ? state.settled + 1 : 0;
                if (state.settled < SETTLED_FRAMES) {
                    return ctx.frame() < SAVE_FRAMES ? Step::next() : Step::fail(std::format("the save wasn't written, the last is {}", recent ? recent : "none"));
                }
                state.loading = true;
                state.settled = 0;
                state.since = ctx.frame();
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.save).c_str());
                return Step::next();
            }
            // the interior or the exterior the player was in is left, or a new one comes in, once the save's data is read
            const auto called = [&](const std::string_view a_binding) {
                const auto at = std::ranges::find(state.specs, a_binding, &re::WatchSpec::binding);
                return at != state.specs.end() && state.watches[static_cast<std::size_t>(at - state.specs.begin())]->calls() > 0;
            };
            const bool isRead = called("TES::LoadInterior") || called("TES::LeaveInterior") || ctx.frame() - state.since > 1200;
            state.settled = isRead && isLoaded() ? state.settled + 1 : 0;
            const bool late = ctx.frame() - state.since > LOAD_FRAMES;
            if (state.settled < SETTLED_FRAMES && !late) {
                return Step::next();
            }
            ctx.destroySave(state.save, [&] {
                manager->DeleteSaveFile(state.save.c_str());
            });
            return judgeLoad(ctx, state);
        }

        // =========================================================================================================
        // engine-cell-art: a loaded cell's combined meshes taken off and loaded again

        struct CellArtState
        {
            RE::TESObjectCELL* cell = nullptr;
            std::uint32_t before = 0;
            std::uint32_t since = 0;
        };

        std::uint32_t combinedMeshes(const RE::TESObjectCELL& a_cell)
        {
            std::uint32_t count = 0;
            if (a_cell.loadedData) {
                for (const auto& node : a_cell.loadedData->preCombined) {
                    count += node ? 1 : 0;
                }
            }
            return count;
        }

        Step cellArtStep(Context& ctx)
        {
            constexpr std::uint32_t WAIT_FRAMES = 600;
            auto& state = ctx.state<CellArtState>();
            if (ctx.step() == 0) {
                const auto* grid = RE::TES::GetSingleton()->gridCells;
                for (std::uint32_t x = 0; !state.cell && x < grid->dimension; ++x) {
                    for (std::uint32_t y = 0; !state.cell && y < grid->dimension; ++y) {
                        auto* cell = grid->GetCell(x, y);
                        if (cell && cell->cellState == RE::TESObjectCELL::CELL_STATE::kAttached && combinedMeshes(*cell) > 0) {
                            state.cell = cell;
                        }
                    }
                }
                if (!state.cell) {
                    return Step::skip("no loaded cell has combined meshes (a mod broke them, or bUseCombinedObjects is off)");
                }
                state.before = combinedMeshes(*state.cell);
                state.cell->DetachCombinedObjectArt();
                const auto after = combinedMeshes(*state.cell);
                ctx.note("cell", std::format("{:08X}: {} combined meshes, {} after DetachCombinedObjectArt", state.cell->GetFormID(), state.before, after));
                state.cell->QueueCombinedObjectArt();
                state.since = ctx.frame();
                return after == 0 ? Step::next() : Step::fail("DetachCombinedObjectArt left meshes");
            }
            if (!state.cell->loadedData || state.cell->cellState != RE::TESObjectCELL::CELL_STATE::kAttached) {
                return Step::skip("the cell was unloaded meanwhile");
            }
            const auto frames = ctx.frame() - state.since;
            // the game attaches them itself while the cell attaches; here the cell is attached already
            if (frames >= 30 && frames % 30 == 0) {
                state.cell->AttachCombinedObjectArt();
            }
            const auto now = combinedMeshes(*state.cell);
            if (now < state.before && frames < WAIT_FRAMES) {
                return Step::next();
            }
            ctx.note("loaded again", std::format("{} of {} meshes after {} frames", now, state.before, frames));
            return now == state.before ? Step::pass() : Step::fail("QueueCombinedObjectArt and AttachCombinedObjectArt didn't bring the meshes back");
        }

        // =========================================================================================================
        // engine-load-cell: far cells of the Commonwealth read from the plugins at once

        constexpr std::uint16_t HAS_TEMP_DATA = 0x10;

        std::int32_t cellKey(const std::int32_t a_x, const std::int32_t a_y)
        {
            return static_cast<std::int32_t>((static_cast<std::uint32_t>(a_x) << 16) | (static_cast<std::uint32_t>(a_y) & 0xFFFF));
        }

        /**
         * Whether a_cell is the world's cell at (a_x, a_y), in its cellMap, with its data and references read.
         */
        std::optional<std::string> isLoadedAt(RE::TESWorldSpace& a_world, RE::TESObjectCELL* a_cell, const std::int32_t a_x, const std::int32_t a_y)
        {
            const auto entry = a_world.cellMap.find(cellKey(a_x, a_y));
            if (!a_cell || entry == a_world.cellMap.end() || entry->second != a_cell) {
                return std::format("the cell at {} {} isn't the cellMap's", a_x, a_y);
            }
            if (a_cell->worldSpace != &a_world || a_cell->GetDataX() != a_x || a_cell->GetDataY() != a_y) {
                return std::format("{:08X} is at {} {}, not at {} {}", a_cell->GetFormID(), a_cell->GetDataX(), a_cell->GetDataY(), a_x, a_y);
            }
            return (a_cell->cellFlags.underlying() & HAS_TEMP_DATA) != 0 ? std::nullopt : std::optional<std::string>("the loaded cell isn't flagged as loaded");
        }

        std::optional<std::string> loadCells(Context& ctx, RE::TESWorldSpace& a_world)
        {
            // far off the world's plugins and of any mod's
            constexpr std::int32_t NOWHERE = 1500;
            const auto known = a_world.cellMap.size();
            const auto* none = a_world.LoadCell(NOWHERE, NOWHERE);
            ctx.note("a square with no cell", none ? "gave a cell" : "null");
            if (none || a_world.cellMap.size() != known || a_world.cellMap.contains(cellKey(NOWHERE, NOWHERE))) {
                return "LoadCell made a cell where no plugin has one";
            }

            // the first square of a row through the Commonwealth's middle that isn't in the cellMap yet
            std::int32_t x = -10;
            while (x < 20 && a_world.cellMap.contains(cellKey(x, -5))) {
                ++x;
            }
            auto* cell = a_world.LoadCell(x, -5);
            if (const auto why = isLoadedAt(a_world, cell, x, -5)) {
                return why;
            }
            const auto references = cell->references.size();
            const auto after = a_world.cellMap.size();
            const auto* again = a_world.LoadCell(x, -5);
            ctx.note("a new square, then once more",
                std::format("{:08X} at {} -5, {} references; {:08X}, {} references", cell->GetFormID(), x, references, again ? again->GetFormID() : 0, cell->references.size()));
            if (references == 0 || again != cell || cell->references.size() != references || a_world.cellMap.size() != after) {
                return "a second LoadCell of a loaded cell gave another one, or read it again";
            }

            // a cell the game made and unloaded again stays in the cellMap without its data
            RE::TESObjectCELL* unloaded = nullptr;
            for (const auto& [key, each] : a_world.cellMap) {
                if (each && !each->GetPersistentCell() && (each->cellFlags.underlying() & HAS_TEMP_DATA) == 0 && each->cellState == RE::TESObjectCELL::CELL_STATE::kNotLoaded) {
                    unloaded = each;
                    break;
                }
            }
            if (!unloaded) {
                ctx.note("a cell in the cellMap without its data", "none, not judged");
                return std::nullopt;
            }
            const auto before = unloaded->references.size();
            const auto unloadedX = unloaded->GetDataX();
            const auto unloadedY = unloaded->GetDataY();
            const auto* got = a_world.LoadCell(unloadedX, unloadedY);
            ctx.note("a cell in the cellMap without its data",
                std::format("{:08X} at {} {}: {} references before, {} after, {}",
                    unloaded->GetFormID(),
                    unloadedX,
                    unloadedY,
                    before,
                    unloaded->references.size(),
                    got == unloaded ? "the same cell" : "another cell"));
            if (got != unloaded) {
                return "LoadCell of a cell in the cellMap gave another one";
            }
            return isLoadedAt(a_world, unloaded, unloadedX, unloadedY);
        }

        Step loadCellStep(Context& ctx)
        {
            constexpr RE::TESFormID COMMONWEALTH = 0x3C;
            auto* tes = RE::TES::GetSingleton();
            auto* persistence = RE::BGSDynamicPersistenceManager::GetSingleton();
            auto* world = RE::TESForm::GetFormByID<RE::TESWorldSpace>(COMMONWEALTH);
            if (!tes || !persistence || !world) {
                return Step::fail("no Commonwealth, TES or persistence manager");
            }
            const std::int32_t before = persistence->pauseCount;
            tes->CancelMasterFileLoads();
            const std::int32_t paused = persistence->pauseCount;
            const auto why = loadCells(ctx, *world);
            tes->ResumeMasterFileLoads();
            const std::int32_t after = persistence->pauseCount;
            ctx.note("persistence manager's pauses", std::format("{} -> {} -> {}", before, paused, after));
            if (why) {
                return Step::fail(*why);
            }
            return paused == before + 1 && after == before ? Step::pass() : Step::fail("CancelMasterFileLoads and ResumeMasterFileLoads don't count one pause");
        }

        // =========================================================================================================
        // engine-sites: the hook and patch sites of the engine-fix mods

        struct Site
        {
            const char* name;
            std::uintptr_t address;
            std::size_t size;
            bool verified;
            // the plugin known to rewrite it in place, where there is one
            const wchar_t* mod;
        };

        template <class T>
        Site site(const char* a_name, const T& a_site, const wchar_t* a_mod = nullptr)
        {
            std::size_t size = 5;
            if constexpr (requires { a_site.size(); }) {
                size = a_site.size();
            }
            return { a_name, a_site.address(), size, a_site.Verify(), a_mod };
        }

        /**
         * Where a rewritten site's call or jump leads: the module's name, "" when it starts with neither. A plugin's
         * trampoline is in no module.
         */
        std::string leadsTo(const std::uintptr_t a_site)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_site); // NOLINT(performance-no-int-to-ptr)
            if (code[0] != 0xE8 && code[0] != 0xE9) {
                return "";
            }
            std::int32_t relative = 0;
            std::memcpy(&relative, code + 1, sizeof(relative));
            return moduleOf(code + 5 + relative);
        }

        Step sitesStep(Context& ctx)
        {
            namespace Sites = RE::HookSites;
            constexpr const wchar_t* FPS = L"HighFPSPhysicsFix.dll";
            constexpr const wchar_t* ADDICTOL = L"Addictol.dll";
            constexpr const wchar_t* BUFFOUT = L"Buffout4.dll";
            constexpr const wchar_t* OPS = L"BakaMaxPapyrusOps.dll";
            const std::vector<Site> sites{
                site("DumpRunningStacksFreeze", Sites::DumpRunningStacksFreeze),
                site("HandleOverflowsFreeze", Sites::HandleOverflowsFreeze),
                site("ReloadScriptsFreezeLock", Sites::ReloadScriptsFreezeLock),
                site("MissileUpdateMove", Sites::MissileUpdateMove),
                site("WinMainShutdown", Sites::WinMainShutdown),
                site("StartUpSupportsBackup", Sites::StartUpSupportsBackup),
                site("LoadQueuedPriorityWait", Sites::LoadQueuedPriorityWait, ADDICTOL),
                site("VMUpdateBudgetRead", Sites::VMUpdateBudgetRead, FPS),
                site("RenderSafeCallsBudgetRead", Sites::RenderSafeCallsBudgetRead, FPS),
                site("PostRenderCallsBudgetRead", Sites::PostRenderCallsBudgetRead, FPS),
                site("HandleTableFull", Sites::HandleTableFull, ADDICTOL),
                site("HandleTableFullActor", Sites::HandleTableFullActor, ADDICTOL),
                site("HavokTimeStepClamp", Sites::HavokTimeStepClamp, FPS),
                site("HavokSubstepCount", Sites::HavokSubstepCount, FPS),
                site("ClothTimeStepRead1", Sites::ClothTimeStepRead1, FPS),
                site("ClothTimeStepRead2", Sites::ClothTimeStepRead2, FPS),
                site("ClothTimeStepRead3", Sites::ClothTimeStepRead3, FPS),
                site("LockpickRotateTimeScale", Sites::LockpickRotateTimeScale, FPS),
                site("WorkshopRotateStep", Sites::WorkshopRotateStep, FPS),
                site("ChaseRotationPitchStep", Sites::ChaseRotationPitchStep, FPS),
                site("GameResetEndSaveLoad", Sites::GameResetEndSaveLoad),
                site("CodeTaskletOpsLimit", Sites::CodeTaskletOpsLimit, OPS),
                site("PitchOffsetChaseUsingGamepad", Sites::PitchOffsetChaseUsingGamepad),
                site("D3DResourceThreadCreateTexture", Sites::D3DResourceThreadCreateTexture, BUFFOUT),
                site("CreateTextureRequestedCall", Sites::CreateTextureRequestedCall, BUFFOUT),
                site("LoadingScreenLoopExit", Sites::LoadingScreenLoopExit, FPS),
            };
            std::uint32_t verified = 0;
            std::string failure;
            for (const auto& each : sites) {
                if (each.address == 0) {
                    ctx.note(each.name, "none on this runtime");
                    continue;
                }
                if (each.verified) {
                    ++verified;
                    continue;
                }
                std::string bytes;
                for (std::size_t i = 0; i < each.size; ++i) {
                    bytes += std::format("{:02X}", reinterpret_cast<const std::uint8_t*>(each.address)[i]); // NOLINT(performance-no-int-to-ptr)
                }
                const auto target = leadsTo(each.address);
                const bool redirected = !target.empty() && target != "game";
                const bool rewritten = each.mod && GetModuleHandleW(each.mod);
                ctx.note(each.name, std::format("rewritten: {}{}", bytes, redirected ? ", leads to " + target : rewritten ? ", by the plugin that is known to" : ""));
                if (!redirected && !rewritten && failure.empty()) {
                    failure = std::format("{} has {} and no mod accounts for it", each.name, bytes);
                }
            }
            ctx.note("verified", std::format("{} of {}", verified, sites.size()));
            return failure.empty() ? Step::pass() : Step::fail(failure);
        }
    }

    REBENCH_PROBE("R21", "engine-stats", Safety::Mutating,
        { .kind = Kind::Call, .frameBudget = 5, .description = "MiscStatManager::SetStat and AddStat on hidden stats of the probe's own, read back with QueryStat" }, statsStep);

    REBENCH_PROBE("R21", "engine-cells", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TES::GetCurrentCell, GetGridCellCell, GetLandHeight, GetCellPriority, TESWorldSpace::GetMaxHeightAtPoint against the grid, the "
                           "player's cell and its own GetLandHeight. Run once in an interior and once outside: GetMaxHeightAtPoint only outside" },
        cellsStep);

    REBENCH_PROBE("R21", "engine-forms", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Calendar::GetHour and GetDay, ScriptCompiler::GetFunctionDef over both tables, TESDataHandler::GetListFile and GetNextID, "
                           "TESModel::GetFormModel over the misc items" },
        formsStep);

    REBENCH_PROBE("R21", "engine-container", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESContainer::AddObjectWithExtra, GetObjectCount, HasObject, RemoveContainerObject, FreeObjectList on a list of the probe's own; "
                           "ContainerCanHoldType" },
        containerStep);

    REBENCH_PROBE("R21", "engine-archive", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "SDirectory2::GetReader, Exists and both Retrieve on HUDMenu.swf against BSResource::GetStream; BSResource::PrepareName" },
        archiveStep);

    REBENCH_PROBE("R21", "engine-vm-freeze", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "GameVM::GetCurrentVMTime against the field; Freeze(true) sets the flag, VirtualMachine::AllStacksFrozen comes true, Freeze(false) clears it" },
        freezeStep);

    REBENCH_PROBE("R21", "engine-frame-calls", Safety::Safe,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "The main loop's own calls of GameVM::DispatchRenderSafeCalls, DispatchPostRenderCalls, HandleOverflows and IOManager::UpdateQueue: on "
                           "the singletons, on the main thread" },
        frameCallsStep);

    REBENCH_PROBE("R21", "engine-reference", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1500,
            .description = "ScriptUtil::PlaceAtMeAtDistance places a toolbox 128 units from another; SetAngleOnReferenceY; Script::AddPendingDisabledReference and "
                           "AddPendingEnabledReference; Set3D(null), then ModelLoader::QueueReference and IOManager::LoadQueuedPriority load its 3D again" },
        referenceStep);

    REBENCH_PROBE("R21", "engine-regions", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESRegionDataList::Find against the list and GetID, TESRegionPointList::IsInsideRegion against the probe's own point in polygon test" },
        regionsStep);

    REBENCH_PROBE("R21", "engine-main", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Main::GetCanLoad, Main::ProcessWindowsMessages (it takes a message the probe posts), MemoryManager::Size (not judged where Buffout 4 or "
                           "Addictol replaced the allocator)" },
        mainStep);

    REBENCH_PROBE("R21", "engine-stage-sink", Safety::Mutating,
        { .kind = Kind::Call, .frameBudget = 5, .description = "MainStatus::RegisterForStageEvents and UnregisterForStageEvents against the event source's sinks" }, stageSinkStep);

    REBENCH_PROBE("R21", "engine-load", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 12000,
            .byName = true,
            .description = "SAVES AND LOADS: a save of the probe's own, loaded: GameVM::LoadGame, "
                           "EndSaveLoad and Freeze, TES::LoadInterior or LeaveInterior, ModelLoader::QueueReference, IOManager::AddPostProcessTask and "
                           "LoadQueuedPriority, QueuedFile::QueueMe as the load calls them; the save is deleted" },
        loadStep);

    REBENCH_PROBE("R21", "engine-cell-art", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 700,
            .byName = true,
            .description = "TESObjectCELL::DetachCombinedObjectArt, QueueCombinedObjectArt and AttachCombinedObjectArt on a loaded cell with combined meshes: gone, "
                           "then as many again. SanctuaryExt has none on an install that breaks precombines" },
        cellArtStep);

    REBENCH_PROBE("R21", "engine-load-cell", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESWorldSpace::LoadCell between TES::CancelMasterFileLoads and ResumeMasterFileLoads, which count the persistence manager's pause: a square with no "
                           "cell, a new square, the same once more, a cell in the cellMap without its data. The cells stay loaded" },
        loadCellStep);

    REBENCH_PROBE("R21", "engine-sites", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "The 20 new and 6 completed hook sites: the game's own bytes, or a rewrite a loaded mod accounts for" }, sitesStep);
}
