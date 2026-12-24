// R13 load: the load area's probes, by sub-area: data load (TESDataHandler, TESFile, LoadMessageIcon), NiStream's
// string and link helpers, the ragdoll driver and the animation-file load, and Havok worlds and physics systems.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <new>
#include <numbers>
#include <set>
#include <string>
#include <vector>

#include "core/common/CallSiteHook.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DSites.h"
#include "core/probes/DWatches.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

// R13 load/data: the data-load functions no data load reached on the VR install. Daytripper4's SmallFileLoader (loaded
// before the bench) rewrites AddCompiledFile's body past its first 6 bytes, CompileFiles' and HotLoadPlugin's adds and
// ClearData's file loop, so SetCompileIndex and AddCompiledFile are never called by the load; ClearData runs only in a
// full game reset; no vanilla record has a MICO chunk, the one LoadMessageIcon reads. Each gets a path of its own here.

namespace re_bench::probe::r13_load_data
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        constexpr std::string_view PLUGIN = "REBenchProbe.esp";
        constexpr std::string_view ICON = "REBenchProbe\\Mico.dds";
        constexpr std::int32_t VALUE = 1234;
        constexpr float WEIGHT = 0.5F;
        // the plugin's one record: index 01 is the plugin itself (one master), object 0x800
        constexpr RE::TESFormID LOCAL_ID = 0x01000800;

        /**
         * Keeps the file name of each call's TESFile argument a_index while the call runs (the load hands over a
         * reading thread's copy of a file, freed later), as D/load-data does.
         */
        void keepFileName(re::Watch& a_watch, const std::size_t a_index)
        {
            keepText(a_watch, [a_index](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[a_index]);
                return file ? std::string(file->GetFilename()) : std::string("null");
            });
        }

        /**
         * The compiled files GetCompiledFile (tested) gives, in index order.
         */
        std::vector<RE::TESFile*> compiledFiles()
        {
            std::vector<RE::TESFile*> files;
            auto* handler = RE::TESDataHandler::GetSingleton();
            for (std::int32_t i = 0; i < 0x100; ++i) {
                auto* file = handler->GetCompiledFile(i);
                if (!file) {
                    break;
                }
                files.push_back(file);
            }
            return files;
        }

        std::size_t listedFiles()
        {
            std::size_t count = 0;
            for ([[maybe_unused]] const auto* file : RE::TESDataHandler::GetSingleton()->files) {
                ++count;
            }
            return count;
        }

        RE::TESFile* fileNamed(const std::string_view a_name)
        {
            return const_cast<RE::TESFile*>(RE::TESDataHandler::GetSingleton()->LookupModByName(a_name));
        }

        // ---- R13/load-add-present-file: TESFile::AddToDataHandler and AddCompiledFile on a file the handler has

        /**
         * AddToDataHandler on Fallout4.esm, which the handler lists and has compiled: it finds the file in its list,
         * then (the file is checked) hands it to AddCompiledFile, which finds it compiled. Nothing may change.
         */
        Step addPresentStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ TESDataHandler__AddCompiledFile(), TESFile__AddToDataHandler() };
            const auto watches = installAll(ctx, specs, true);
            for (std::size_t i = 0; i < specs.size(); ++i) {
                if (!watches[i]->written()) {
                    return Step::fail(std::string(specs[i].binding) + ": no hook (" + watches[i]->failure() + ")");
                }
            }
            auto* handler = RE::TESDataHandler::GetSingleton();
            auto* file = fileNamed("Fallout4.esm");
            if (!file || !file->IsChecked()) {
                return Step::fail("Fallout4.esm isn't a checked file of the handler");
            }
            const auto listed = listedFiles();
            const auto compiled = compiledFiles();
            const auto index = file->GetCompileIndex();
            const auto addCalls = watches[0]->calls();
            const auto toCalls = watches[1]->calls();
            const auto frame = re::frameCount();
            file->AddToDataHandler();
            const auto after = compiledFiles();
            ctx.note("lists", std::format("{} listed, {} compiled before; {} and {} after", listed, compiled.size(), listedFiles(), after.size()));
            ctx.note("calls", std::format("AddToDataHandler {} -> {}, AddCompiledFile {} -> {}", toCalls, watches[1]->calls(), addCalls, watches[0]->calls()));
            if (watches[1]->calls() != toCalls + 1) {
                return Step::fail("the call didn't reach AddToDataHandler's start once");
            }
            if (watches[0]->calls() != addCalls + 1) {
                return Step::fail("AddToDataHandler didn't hand the file to AddCompiledFile once");
            }
            const auto calls = watches[0]->recent();
            const auto& last = calls.back();
            if (last.frame < frame || last.args[0] != reinterpret_cast<std::uint64_t>(handler) || last.args[1] != reinterpret_cast<std::uint64_t>(file)) {
                return Step::fail(std::format("AddCompiledFile's call was ({:#x}, {:#x}), not (the handler, Fallout4.esm)", last.args[0], last.args[1]));
            }
            if (listedFiles() != listed || after != compiled || file->GetCompileIndex() != index) {
                return Step::fail("a file the handler has was added again: its lists or the compile index changed");
            }
            return Step::pass();
        }

        // ---- R13/load-compile-index: TESFile::SetCompileIndex on a copy of Fallout4.esm's TESFile

        /**
         * SetCompileIndex on a byte copy of Fallout4.esm's TESFile with no open BSFile (so the page cache is left
         * alone): only compileIndex and the next form ID's top byte may change, to the index given.
         */
        Step compileIndexStep(Context& ctx)
        {
            const auto* real = fileNamed("Fallout4.esm");
            if (!real) {
                return Step::fail("no Fallout4.esm in the handler's files");
            }
            alignas(16) std::array<std::byte, sizeof(RE::TESFile)> before{};
            alignas(16) std::array<std::byte, sizeof(RE::TESFile)> copy{};
            std::memcpy(before.data(), real, sizeof(RE::TESFile));
            auto* file = reinterpret_cast<RE::TESFile*>(before.data());
            file->file = nullptr;
            file->compileIndex = 0x11;
            std::memcpy(copy.data(), before.data(), copy.size());
            auto* target = reinterpret_cast<RE::TESFile*>(copy.data());
            constexpr std::uint8_t INDEX = 0x5A;
            target->SetCompileIndex(INDEX);
            const auto offsetOf = [&](const void* a_member) {
                return static_cast<std::size_t>(reinterpret_cast<const std::byte*>(a_member) - copy.data());
            };
            const auto indexAt = offsetOf(&target->compileIndex);
            // nextFormID's top byte (little-endian)
            const auto topAt = offsetOf(&target->fileHeaderInfo.nextFormID) + 3;
            std::string changed;
            bool stray = false;
            for (std::size_t i = 0; i < copy.size(); ++i) {
                if (copy[i] != before[i]) {
                    changed += std::format("{:#x} ", i);
                    stray |= i != indexAt && i != topAt;
                }
            }
            const auto next = target->fileHeaderInfo.nextFormID;
            const auto low = reinterpret_cast<RE::TESFile*>(before.data())->fileHeaderInfo.nextFormID & 0xFFFFFF;
            ctx.note("bytes changed", changed.empty() ? "none" : changed);
            ctx.note("after",
                std::format("compileIndex {:#x}, next form ID {:08X} (was {:08X})",
                    target->GetCompileIndex(),
                    next,
                    reinterpret_cast<RE::TESFile*>(before.data())->fileHeaderInfo.nextFormID));
            if (stray) {
                return Step::fail("SetCompileIndex changed bytes outside compileIndex and the next form ID's top byte");
            }
            if (target->GetCompileIndex() != INDEX || next != ((static_cast<std::uint32_t>(INDEX) << 24) | low)) {
                return Step::fail("the copy doesn't have the index given");
            }
            return Step::pass();
        }

        // ---- R13/load-owned-ids: TESFile::RemoveFromOwnedIDMap on a file of the probe's own

        /**
         * A zeroed TESFile of the probe's own owns a form ID through the engine's add, as GetFileForTempID (tested)
         * says; RemoveFromOwnedIDMap takes it out again, and the map answers no file for the ID.
         */
        Step ownedIdsStep(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::TESFile)> memory{};
            auto* file = reinterpret_cast<RE::TESFile*>(memory.data());
            // an ID no file owns: the top of the 0xFF range, free until the game makes that many temporary forms
            RE::TESFormID id = 0;
            for (RE::TESFormID candidate = 0xFFFFFFF0; candidate > 0xFFFFFF00; --candidate) {
                if (!RE::TESFile::GetFileForTempID(candidate) && !RE::TESForm::GetFormByID(candidate)) {
                    id = candidate;
                    break;
                }
            }
            if (!id) {
                return Step::fail("no free form ID to own");
            }
            RE::TESFile::AddToOwnedIDMap(id, file);
            const auto* owner = RE::TESFile::GetFileForTempID(id);
            const bool flagged = file->flags.all(RE::TESFile::RecordFlag::kTempIDOwner);
            file->RemoveFromOwnedIDMap();
            const auto* after = RE::TESFile::GetFileForTempID(id);
            const bool cleared = file->flags.none(RE::TESFile::RecordFlag::kTempIDOwner);
            ctx.note("owned ID",
                std::format("{:08X}: owner {} after the add (flag {}), {} after the remove (flag {})",
                    id,
                    owner == file ? "the probe's file" : "another",
                    flagged,
                    after ? "a file" : "none",
                    cleared ? "clear" : "set"));
            if (owner != file || !flagged) {
                return Step::fail("the engine's add didn't make the probe's file the ID's owner");
            }
            if (after) {
                return Step::fail("RemoveFromOwnedIDMap left the ID with an owner");
            }
            return cleared ? Step::pass() : Step::fail("RemoveFromOwnedIDMap left the file's kTempIDOwner flag");
        }

        // ---- R13/load-hot-plugin: HotLoadPlugin of a plugin the probe writes, and LoadMessageIcon on its record

        void putU16(std::string& a_out, const std::uint16_t a_value)
        {
            a_out.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
        }

        void putU32(std::string& a_out, const std::uint32_t a_value)
        {
            a_out.append(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
        }

        void putSub(std::string& a_out, const std::string_view a_type, const std::string_view a_data)
        {
            a_out.append(a_type);
            putU16(a_out, static_cast<std::uint16_t>(a_data.size()));
            a_out.append(a_data);
        }

        std::string zstring(const std::string_view a_text)
        {
            return std::string(a_text) + '\0';
        }

        /**
         * A record: type, data size, flags, form ID, version control, form version 131 (Fallout4.esm's), then the data.
         */
        std::string record(const std::string_view a_type, const RE::TESFormID a_formID, const std::string& a_data)
        {
            std::string out(a_type);
            putU32(out, static_cast<std::uint32_t>(a_data.size()));
            putU32(out, 0);
            putU32(out, a_formID);
            putU32(out, 0);
            putU16(out, 131);
            putU16(out, 0);
            return out + a_data;
        }

        /**
         * The plugin: a TES4 header with Fallout4.esm as its master, and a MISC group with one record whose MICO chunk
         * names a_icon, with value VALUE and weight WEIGHT.
         */
        std::string pluginBytes()
        {
            std::string header;
            std::string hedr;
            const float version = 0.95F;
            hedr.append(reinterpret_cast<const char*>(&version), sizeof(version));
            putU32(hedr, 1);
            putU32(hedr, 0x801);
            putSub(header, "HEDR", hedr);
            putSub(header, "MAST", zstring("Fallout4.esm"));
            putSub(header, "DATA", std::string(8, '\0'));
            std::string misc;
            putSub(misc, "EDID", zstring("REBenchProbeMico"));
            putSub(misc, "OBND", std::string(12, '\0'));
            putSub(misc, "MICO", zstring(ICON));
            std::string data;
            putU32(data, static_cast<std::uint32_t>(VALUE));
            data.append(reinterpret_cast<const char*>(&WEIGHT), sizeof(WEIGHT));
            putSub(misc, "DATA", data);
            const auto miscRecord = record("MISC", LOCAL_ID, misc);
            std::string group("GRUP");
            putU32(group, static_cast<std::uint32_t>(24 + miscRecord.size()));
            group.append("MISC");
            putU32(group, 0);
            putU32(group, 0);
            putU32(group, 0);
            return record("TES4", 0, header) + group + miscRecord;
        }

        std::filesystem::path pluginPath()
        {
            return std::filesystem::current_path() / "Data" / std::string(PLUGIN);
        }

        /**
         * Writes the plugin into Data (MO2's overwrite folder under MO2), hot-loads it through the binding, and judges
         * the file in the handler, its record by the engine's own value and weight readers, and the LoadMessageIcon
         * call its record's MICO chunk made (call-site watch, the file's name kept while the call ran).
         */
        Step hotPluginStep(Context& ctx)
        {
            if (fileNamed(PLUGIN)) {
                return Step::skip("REBenchProbe.esp was hot-loaded earlier in this session: restart the game to run it again");
            }
            const auto iconSpec = BGSMessageIcon__LoadMessageIcon();
            auto& icons = re::installWatch(iconSpec, true);
            if (!icons.written()) {
                return Step::fail("LoadMessageIcon: no hook (" + icons.failure() + ")");
            }
            const auto path = pluginPath();
            const RemoveOnExit remove{ path };
            {
                const auto bytes = pluginBytes();
                std::ofstream out(path, std::ios::binary | std::ios::trunc);
                out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                if (!out) {
                    return Step::fail("can't write " + path.string());
                }
            }
            const auto before = compiledFiles().size();
            const auto frame = re::frameCount();
            RE::TESDataHandler::GetSingleton()->HotLoadPlugin(std::string(PLUGIN).c_str());
            auto* file = fileNamed(PLUGIN);
            const auto after = compiledFiles();
            ctx.note("compiled files", std::format("{} -> {}", before, after.size()));
            if (!file || file->GetCompileIndex() == 0xFF || std::ranges::find(after, file) == after.end()) {
                return Step::fail("HotLoadPlugin left REBenchProbe.esp out of the handler's files or compiled files");
            }
            const auto formID = (static_cast<RE::TESFormID>(file->GetCompileIndex()) << 24) | (LOCAL_ID & 0xFFFFFF);
            auto* form = RE::TESForm::GetFormByID(formID);
            ctx.note("record", std::format("{:08X}: {}", formID, className(form)));
            if (!form || className(form) != "TESObjectMISC") {
                return Step::fail("the plugin's record isn't a TESObjectMISC after the load");
            }
            auto* misc = static_cast<RE::TESObjectMISC*>(form);
            const auto value = RE::TESValueForm::GetFormValue(form, nullptr);
            const auto weight = RE::TESWeightForm::GetFormWeight(form, nullptr);
            ctx.note("value and weight", std::format("{} {:.3f}", value, weight));
            if (static_cast<std::int32_t>(value) != VALUE || std::abs(weight - WEIGHT) > 0.001F) {
                return Step::fail("the record's DATA didn't load (the engine's value and weight readers)");
            }
            const auto* icon = static_cast<const RE::BGSMessageIcon*>(misc);
            const std::string texture = icon->GetMessageIconTextureName().c_str();
            ctx.note("message icon", texture);
            const auto calls = icons.recent();
            const bool called = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.frame >= frame && a_call.args[0] == reinterpret_cast<std::uint64_t>(icon) && _stricmp(keptText(a_call).c_str(), PLUGIN.data()) == 0;
            });
            ctx.note("LoadMessageIcon", std::format("{} calls, the record's: {}", icons.calls(), called));
            if (!called) {
                return Step::fail("LoadMessageIcon wasn't called on the record's BGSMessageIcon with REBenchProbe.esp");
            }
            // the texture's setter may put the default folder in front
            if (texture.size() < ICON.size() || _stricmp(texture.c_str() + (texture.size() - ICON.size()), ICON.data()) != 0) {
                return Step::fail("the record's message icon isn't its MICO chunk's path");
            }
            return Step::pass();
        }

        // ---- R13/load-full-reset: ClearData in the full reset a changed plugin list asks for at the main menu

        struct Reset
        {
            std::uint32_t clearCalls = 0;
            std::uint32_t compileCalls = 0;
            std::uint32_t removeCalls = 0;
            std::uint64_t frame = 0;
        };

        /**
         * nsMainMenu::DLCChanged_ConfirmResetCallback's effect (VR 0x1322B00, OG 1116405: Main's resetGame and
         * fullReset): Main::Run calls PerformGameReset, whose full reset alone calls ClearData (VR 0xD86A54) and then
         * CompileFiles. ClearData's file loop (Daytripper4's on VR) calls RemoveFromOwnedIDMap on each loaded file.
         */
        Step fullResetStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ TESDataHandler__ClearData(), TESDataHandler__CompileFiles(), TESFile__RemoveFromOwnedIDMap() };
            const auto watches = installAll(ctx, specs, true);
            auto& state = ctx.state<Reset>();
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < specs.size(); ++i) {
                    if (!watches[i]->written()) {
                        return Step::fail(std::string(specs[i].binding) + ": no hook (" + watches[i]->failure() + ")");
                    }
                }
                state = { watches[0]->calls(), watches[1]->calls(), watches[2]->calls(), re::frameCount() };
                auto* main = RE::Main::GetSingleton();
                main->resetGame = true;
                main->fullReset = true;
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            const bool back = watches[1]->calls() > state.compileCalls && RE::Main::QGameDataLoaded() && ui && ui->GetMenuOpen("MainMenu") && !ui->GetMenuOpen("LoadingMenu");
            if (!back) {
                return ctx.frame() < 18000 ? Step::next() : Step::fail("the game didn't come back to the main menu with its data loaded");
            }
            ctx.note("calls",
                std::format("ClearData {}, CompileFiles {}, RemoveFromOwnedIDMap {} in the reset",
                    watches[0]->calls() - state.clearCalls,
                    watches[1]->calls() - state.compileCalls,
                    watches[2]->calls() - state.removeCalls));
            std::uint64_t cleared = 0;
            for (const auto& call : watches[0]->recent()) {
                if (call.frame >= state.frame) {
                    if (call.args[0] != reinterpret_cast<std::uint64_t>(handler)) {
                        return Step::fail("ClearData was called on another object than TESDataHandler");
                    }
                    cleared = call.frame;
                }
            }
            if (!cleared && watches[0]->calls() == state.clearCalls) {
                return Step::fail("the full reset never called ClearData");
            }
            for (const auto& call : watches[2]->recent()) {
                if (call.frame >= state.frame && keptText(call) != "clear") {
                    return Step::fail("RemoveFromOwnedIDMap left a file's kTempIDOwner flag: " + keptText(call));
                }
            }
            const auto files = compiledFiles();
            ctx.note("after", std::format("{} compiled files, the first {}", files.size(), files.empty() ? "none" : std::string(files[0]->GetFilename())));
            if (files.empty() || _stricmp(std::string(files[0]->GetFilename()).c_str(), "Fallout4.esm") != 0) {
                return Step::fail("the data didn't load again after ClearData: no Fallout4.esm at index 0");
            }
            return Step::pass();
        }

        /**
         * Kept for each RemoveFromOwnedIDMap call, while it runs: "clear" when the file's kTempIDOwner flag is off
         * after the call, else the file's name.
         */
        void keepOwnerFlag(re::Watch& a_watch)
        {
            keepText(a_watch, [](const re::WatchCall& a_call) {
                const auto* file = reinterpret_cast<const RE::TESFile*>(a_call.args[0]);
                if (!file || file->flags.none(RE::TESFile::RecordFlag::kTempIDOwner)) {
                    return std::string("clear");
                }
                return std::string(file->GetFilename());
            });
        }
    }

    REBENCH_PROBE("R13", "load-add-present-file", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::AddToDataHandler on Fallout4.esm: it hands the file to TESDataHandler::AddCompiledFile (start watch: the handler and the "
                           "file), and neither adds a file the handler has: its lists and the compile index stay",
            .atLoad =
                [] {
                    installAtLoad({ TESDataHandler__AddCompiledFile(), TESFile__AddToDataHandler() });
                } },
        addPresentStep);

    REBENCH_PROBE("R13", "load-compile-index", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::SetCompileIndex on a byte copy of Fallout4.esm's TESFile with no open file: compileIndex and the next form ID's top "
                           "byte take the index, no other byte changes" },
        compileIndexStep);

    REBENCH_PROBE("R13", "load-owned-ids", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "TESFile::RemoveFromOwnedIDMap on a file of the probe's own that owns a free form ID by the engine's add: GetFileForTempID answers "
                           "the file before and none after, the owner flag is cleared" },
        ownedIdsStep);

    REBENCH_PROBE("R13", "load-hot-plugin", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "ADDS A PLUGIN TO THE SESSION: writes Data\\REBenchProbe.esp (one MISC with a MICO chunk), TESDataHandler::HotLoadPlugin loads it: "
                           "the file is compiled, the record has its value and weight, BGSMessageIcon::LoadMessageIcon read its icon (call-site watch)",
            .atLoad =
                [] {
                    keepFileName(re::installWatch(BGSMessageIcon__LoadMessageIcon(), true), 1);
                } },
        hotPluginStep);

    REBENCH_PROBE("R13", "load-full-reset", Safety::Crashy,
        { .kind = Kind::Hook,
            .needs = { "menu:MainMenu" },
            .frameBudget = 18100,
            .byName = true,
            .description = "CRASHY, RUN LAST, RESTART AFTER: the full reset a changed plugin list asks for at the main menu (Main's resetGame and fullReset): "
                           "ClearData on TESDataHandler, RemoveFromOwnedIDMap clears each owner, the data loads again",
            .atLoad =
                [] {
                    installAtLoad({ TESDataHandler__ClearData(), TESDataHandler__CompileFiles(), TESFile__RemoveFromOwnedIDMap() });
                    keepOwnerFlag(re::installWatch(TESFile__RemoveFromOwnedIDMap(), true));
                } },
        fullResetStep);
}

// R13 load/nistream: NiStream's C-string and link helpers that a plain node tree never reaches, reached by classes of
// the probe's own in a NiStream save to memory and load back: NiDefaultAVObjectPalette (ResolveLinkID,
// LoadCStringAsFixedString, SaveCString), BSShaderTextureSet (LoadCStringAsFixedString, SaveCString) and
// NiStringsExtraData (LoadCString, SaveCString). Each class's LoadBinary / SaveBinary calls them on all four exes.

namespace re_bench::probe::r13_load_nistream
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

#ifdef ENABLE_FALLOUT_VR
        // VR's NiObject has two more virtuals: every NiObject-derived slot past them is two further on
        constexpr std::size_t SLOT_SHIFT = 2;
#else
        constexpr std::size_t SLOT_SHIFT = 0;
#endif

        // NiDefaultAVObjectPalette's own virtuals, flat slots (VR + 2), read off the vtables of all four exes
        constexpr std::size_t PALETTE_GET_AV_OBJECT = 40; // NiAVObject* (const BSFixedString&): the map's lookup
        constexpr std::size_t PALETTE_RESET_AND_FILL = 42; // ResetAndFillFromScenegraph(): every named object of the scene
        constexpr std::size_t PALETTE_SET_SCENE = 43; // mov [rcx+40h], rdx
        constexpr std::size_t PALETTE_GET_SCENE = 44; // mov rax, [rcx+40h]

        constexpr const char* TEXTURE_0 = "REBench\\probe_diffuse.dds";
        constexpr const char* TEXTURE_1 = "REBench\\probe_normal.dds";
        constexpr const char* STRING_0 = "REBenchStringA";
        constexpr const char* STRING_1 = "REBenchStringB";
        constexpr const char* ROOT_NAME = "REBenchPaletteRoot";
        constexpr const char* CHILD_NAME = "REBenchPaletteChild";

        /**
         * Calls virtual a_flatSlot (its flat index; VR's is SLOT_SHIFT further) of a_object.
         */
        template <class R, class... Args>
        R callSlot(void* a_object, const std::size_t a_flatSlot, Args... a_args)
        {
            const auto* vtable = *static_cast<std::uintptr_t* const*>(a_object);
            return reinterpret_cast<R (*)(void*, Args...)>(vtable[a_flatSlot + SLOT_SHIFT])(a_object, a_args...);
        }

        /**
         * NiDefaultAVObjectPalette's stream factory (what NiStream registers for the class name): allocates 0x48,
         * writes the vtable, an empty map at +10 and no scene at +40.
         */
        RE::NiObject* makePalette()
        {
            using func_t = RE::NiObject* (*)();
            static const REL::Relocation<func_t> make{ REL::VariantID(1211366, 2270702, 0x1C40C60) };
            return make();
        }

        /**
         * NiStringsExtraData's stream factory: allocates 0x28, count +18 and strings +20 zero.
         */
        RE::NiObject* makeStringsExtraData()
        {
            using func_t = RE::NiObject* (*)();
            static const REL::Relocation<func_t> make{ REL::VariantID(691281, 2271183, 0x1C556C0) };
            return make();
        }

        /**
         * NiStringsExtraData's fields past NiExtraData (its factory, LoadBinary and SaveBinary on all four exes): the
         * count and the array of C strings LoadBinary fills with LoadCString and SaveBinary writes with SaveCString.
         */
        struct StringsFields
        {
            std::uint32_t count; // 18
            std::uint32_t pad1C; // 1C
            char** strings; // 20
        };

        StringsFields& stringsOf(RE::NiObject* a_object)
        {
            return *reinterpret_cast<StringsFields*>(reinterpret_cast<std::uintptr_t>(a_object) + 0x18);
        }

        /**
         * One helper call on one of the probe's two streams: the stream, the text read while the call ran, the
         * destination (LoadCString, LoadCStringAsFixedString) and the result (ResolveLinkID).
         */
        struct Seen
        {
            std::uint64_t stream = 0;
            std::string text;
            std::uint64_t target = 0;
            std::uint64_t result = 0;
        };

        // the probe's saving and loading stream: the after-checks keep only their calls (a model the game loads
        // meanwhile calls the same helpers from its own BSStream)
        std::atomic<std::uint64_t> g_saver{ 0 };
        std::atomic<std::uint64_t> g_loader{ 0 };
        std::mutex g_lock;
        std::vector<Seen> g_resolved;
        std::vector<Seen> g_loadedC;
        std::vector<Seen> g_loadedFixed;
        std::vector<Seen> g_saved;

        bool mine(const re::WatchCall& a_call)
        {
            return a_call.args[0] && (a_call.args[0] == g_saver.load() || a_call.args[0] == g_loader.load());
        }

        void keep(std::vector<Seen>& a_into, Seen a_seen)
        {
            const std::scoped_lock lock(g_lock);
            a_into.push_back(std::move(a_seen));
        }

        /**
         * The loaded top object a_index, null past the end.
         */
        RE::NiObject* topAt(RE::NiStream& a_stream, const std::uint32_t a_index)
        {
            const auto& tops = a_stream.topObjects;
            return a_index < tops.used_size() && tops.data() ? tops[a_index].get() : nullptr;
        }

        Step paletteStringsStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ NiStream__ResolveLinkID(), NiStream__LoadCString(), NiStream__LoadCStringAsFixedString(), NiStream__SaveCString() };
            const auto watches = installAll(ctx, specs);
            for (std::size_t i = 0; i < watches.size(); ++i) {
                if (!watches[i]->written()) {
                    return Step::fail(std::format("{}: no hook ({})", specs[i].binding, watches[i]->failure()));
                }
                watches[i]->clear();
            }
            {
                const std::scoped_lock lock(g_lock);
                g_resolved.clear();
                g_loadedC.clear();
                g_loadedFixed.clear();
                g_saved.clear();
            }
            watches[0]->setAfter([](const re::WatchCall& a_call) {
                if (mine(a_call)) {
                    keep(g_resolved, { a_call.args[0], {}, 0, a_call.result });
                }
            });
            watches[1]->setAfter([](const re::WatchCall& a_call) {
                if (mine(a_call)) {
                    const auto* slot = reinterpret_cast<char* const*>(a_call.args[1]);
                    keep(g_loadedC, { a_call.args[0], slot && *slot ? *slot : "", a_call.args[1], 0 });
                }
            });
            watches[2]->setAfter([](const re::WatchCall& a_call) {
                if (mine(a_call)) {
                    const auto* text = reinterpret_cast<const RE::BSFixedString*>(a_call.args[1]);
                    keep(g_loadedFixed, { a_call.args[0], text ? text->c_str() : "", a_call.args[1], 0 });
                }
            });
            watches[3]->setAfter([](const re::WatchCall& a_call) {
                if (mine(a_call)) {
                    const auto* text = reinterpret_cast<const char*>(a_call.args[1]);
                    keep(g_saved, { a_call.args[0], text ? text : "", 0, 0 });
                }
            });

            // the probe's objects: a named node tree, a palette filled from it, a texture set, a strings extra data
            RE::NiPointer<RE::NiNode> root{ RE::NiNode::Create(1) };
            RE::NiPointer<RE::NiNode> child{ RE::NiNode::Create(0) };
            root->name = ROOT_NAME;
            child->name = CHILD_NAME;
            root->AttachChild(child.get(), true);
            RE::NiPointer<RE::NiObject> palette{ makePalette() };
            RE::NiPointer<RE::BSShaderTextureSet> textures{ RE::BSShaderTextureSet::CreateObject() };
            RE::NiPointer<RE::NiObject> strings{ makeStringsExtraData() };
            if (className(palette.get()) != "NiDefaultAVObjectPalette" || className(textures.get()) != "BSShaderTextureSet" || className(strings.get()) != "NiStringsExtraData") {
                return Step::fail(std::format("the factories made a {}, a {} and a {}", className(palette.get()), className(textures.get()), className(strings.get())));
            }
            callSlot<void>(palette.get(), PALETTE_SET_SCENE, static_cast<RE::NiAVObject*>(root.get()));
            callSlot<void>(palette.get(), PALETTE_RESET_AND_FILL);
            textures->textureNames[0] = TEXTURE_0;
            textures->textureNames[1] = TEXTURE_1;
            std::array<char*, 2> texts{ const_cast<char*>(STRING_0), const_cast<char*>(STRING_1) };

            // save: the tree first, so the palette's links point back at objects the load has made by then
            auto* saver = RE::NiStream::Create();
            if (!saver) {
                return Step::fail("NiStream::Create made no stream");
            }
            g_saver = reinterpret_cast<std::uint64_t>(saver);
            saver->InsertObject(root.get());
            saver->InsertObject(palette.get());
            saver->InsertObject(textures.get());
            saver->InsertObject(strings.get());
            stringsOf(strings.get()) = { 2, 0, texts.data() };
            char* buffer = nullptr;
            std::uint64_t bufferSize = 0;
            const bool saved = saver->Save(buffer, bufferSize) && buffer && bufferSize;
            // the strings are the probe's: the object must not free them
            stringsOf(strings.get()) = { 0, 0, nullptr };
            ctx.note("saved bytes", std::to_string(bufferSize));

            auto* loader = RE::NiStream::Create();
            g_loader = reinterpret_cast<std::uint64_t>(loader);
            const bool loaded = saved && loader && loader->Load(buffer, bufferSize);
            auto* loadedRoot = loaded ? topAt(*loader, 0) : nullptr;
            auto* loadedPalette = loaded ? topAt(*loader, 1) : nullptr;
            auto* loadedTextures = loaded ? topAt(*loader, 2) : nullptr;
            auto* loadedStrings = loaded ? topAt(*loader, 3) : nullptr;
            g_saver = 0;
            g_loader = 0;

            std::vector<std::optional<std::string>> checks;
            if (!saved) {
                checks.emplace_back("the probe's NiStream didn't save its objects to memory");
            } else if (!loaded || className(loadedRoot) != "NiNode" || className(loadedPalette) != "NiDefaultAVObjectPalette" ||
                       className(loadedTextures) != "BSShaderTextureSet" || className(loadedStrings) != "NiStringsExtraData") {
                checks.emplace_back(std::format("the load gave back {} top objects: {}, {}, {}, {}",
                    loader ? loader->topObjects.used_size() : 0,
                    className(loadedRoot),
                    className(loadedPalette),
                    className(loadedTextures),
                    className(loadedStrings)));
            }
            const std::scoped_lock lock(g_lock);
            ctx.note("calls on the probe's streams",
                std::format("ResolveLinkID {}, LoadCString {}, LoadCStringAsFixedString {}, SaveCString {}",
                    g_resolved.size(),
                    g_loadedC.size(),
                    g_loadedFixed.size(),
                    g_saved.size()));
            if (checks.empty()) {
                const auto saverId = reinterpret_cast<std::uint64_t>(saver);
                const auto loaderId = reinterpret_cast<std::uint64_t>(loader);
                auto* loadedChild = loadedRoot->IsNode() && loadedRoot->IsNode()->children.size() ? loadedRoot->IsNode()->children[0].get() : nullptr;
                const RE::BSFixedString rootName{ ROOT_NAME };
                const RE::BSFixedString childName{ CHILD_NAME };

                // SaveCString: every string the three classes write, on the saving stream
                std::set<std::string> written;
                for (const auto& seen : g_saved) {
                    if (seen.stream != saverId) {
                        checks.emplace_back("NiStream::SaveCString: called on the loading stream");
                    }
                    written.insert(seen.text);
                }
                for (const auto* want : { TEXTURE_0, TEXTURE_1, STRING_0, STRING_1, CHILD_NAME }) {
                    if (!written.contains(want)) {
                        checks.emplace_back(std::format("NiStream::SaveCString: the save never wrote '{}' ({} calls)", want, g_saved.size()));
                    }
                }

                // LoadCString: NiStringsExtraData's two strings, each into its slot of the loaded object's array
                const auto& fields = stringsOf(loadedStrings);
                if (g_loadedC.size() != 2 || fields.count != 2 || !fields.strings) {
                    checks.emplace_back(std::format("NiStream::LoadCString: {} calls, the loaded strings data has {}", g_loadedC.size(), fields.count));
                } else {
                    for (std::size_t i = 0; i < 2; ++i) {
                        const auto& seen = g_loadedC[i];
                        const char* want = i == 0 ? STRING_0 : STRING_1;
                        if (seen.stream != loaderId || seen.target != reinterpret_cast<std::uint64_t>(&fields.strings[i]) || seen.text != want || !fields.strings[i] ||
                            std::strcmp(fields.strings[i], want) != 0) {
                            checks.emplace_back(
                                std::format("NiStream::LoadCString: call {} read '{}' into {:#x}, not '{}' into the loaded object's slot", i, seen.text, seen.target, want));
                        }
                    }
                }

                // LoadCStringAsFixedString: the texture paths as the loaded texture set's own getter gives them, and
                // the palette's names as its own lookup finds them
                std::set<std::string> read;
                for (const auto& seen : g_loadedFixed) {
                    if (seen.stream != loaderId) {
                        checks.emplace_back("NiStream::LoadCStringAsFixedString: called on the saving stream");
                    }
                    read.insert(seen.text);
                }
                auto* loadedSet = static_cast<RE::BSShaderTextureSet*>(loadedTextures);
                const char* got0 = loadedSet->GetTextureFilename(static_cast<RE::BSShaderProperty::TextureTypeEnum>(0));
                const char* got1 = loadedSet->GetTextureFilename(static_cast<RE::BSShaderProperty::TextureTypeEnum>(1));
                if (!read.contains(TEXTURE_0) || !read.contains(TEXTURE_1) || !read.contains(CHILD_NAME) || !got0 || !got1 || std::strcmp(got0, TEXTURE_0) != 0 ||
                    std::strcmp(got1, TEXTURE_1) != 0) {
                    checks.emplace_back(std::format("NiStream::LoadCStringAsFixedString: {} calls; the loaded set gives '{}', '{}'",
                        g_loadedFixed.size(),
                        got0 ? got0 : "null",
                        got1 ? got1 : "null"));
                }
                auto* foundChild = callSlot<RE::NiAVObject*>(loadedPalette, PALETTE_GET_AV_OBJECT, &childName);
                if (foundChild != loadedChild || !loadedChild) {
                    checks.emplace_back(std::format("the loaded palette finds {} for '{}', the loaded child is {}", className(foundChild), CHILD_NAME, className(loadedChild)));
                }

                // ResolveLinkID: the loaded palette's scene and entries, each an object the load made before it
                bool sawRoot = false;
                for (const auto& seen : g_resolved) {
                    const auto* object = reinterpret_cast<const RE::NiObject*>(seen.result);
                    sawRoot = sawRoot || object == loadedRoot;
                    if (seen.stream != loaderId || (object != loadedRoot && object != loadedChild)) {
                        checks.emplace_back(
                            std::format("NiStream::ResolveLinkID: gave a {} at {:p}, not the loaded tree's root or child", className(object), static_cast<const void*>(object)));
                        break;
                    }
                }
                auto* scene = callSlot<RE::NiAVObject*>(loadedPalette, PALETTE_GET_SCENE);
                if (g_resolved.empty() || !sawRoot || scene != loadedRoot) {
                    checks.emplace_back(
                        std::format("NiStream::ResolveLinkID: {} calls, the root among them {}, the loaded palette's scene is {}", g_resolved.size(), sawRoot, className(scene)));
                }
                ctx.note("palette entries",
                    std::format("{} resolved links (the scene and each entry), root found by name {}",
                        g_resolved.size(),
                        callSlot<RE::NiAVObject*>(loadedPalette, PALETTE_GET_AV_OBJECT, &rootName) == loadedRoot));

                // the loaded objects saved again by a third stream: the same bytes when everything round-tripped
                auto* again = RE::NiStream::Create();
                for (auto* object : { loadedRoot, loadedPalette, loadedTextures, loadedStrings }) {
                    again->InsertObject(object);
                }
                char* againBuffer = nullptr;
                std::uint64_t againSize = 0;
                const bool resaved = again->Save(againBuffer, againSize);
                ctx.note("saved again",
                    std::format("{}: {} bytes, the same as the first save {}",
                        resaved,
                        againSize,
                        resaved && againSize == bufferSize && std::memcmp(againBuffer, buffer, bufferSize) == 0));
                again->Destroy();
            }
            if (loader) {
                loader->Destroy();
            }
            saver->Destroy();
            const auto why = firstOf(checks);
            return why ? Step::fail(*why) : Step::pass();
        }
    }

    REBENCH_PROBE("R13", "load-nistream-palette-strings", Safety::Safe,
        { .kind = Kind::Hook,
            .frameBudget = 5,
            .description = "NiStream::ResolveLinkID, LoadCString, LoadCStringAsFixedString and SaveCString, watched while the probe's NiStream saves a palette of its node "
                           "tree, a texture set and a strings extra data to memory and loads them back: each string lands in the loaded object, each link on the loaded tree" },
        paletteStringsStep);
}

// r13 load/ragdoll: the ragdoll driver's helpers and the animation-file load's two helpers, which no earlier run saw
// called. hkbRagdollDriver::DriveToPose reaches MapHighResPoseLocalToLowResPoseLocal, DriveControllerToPose and
// ApplyHardKeyFrame only while the graph's output turns powered or rigid-body ragdoll controls or keyframed bones on
// (the behaviors' RagdollAndGetUp state: a knock-down and its get-up). InitRagdollPoseAndVelocity has no caller in any
// of the four exes, so the probe calls it inside DriveToPose on the context and output the engine made. The .hkx
// helpers run in AnimationFileManagerSingleton's load callback (vtable slot 2) while a creature's clips load.
// Hooks go on the call sites, not the starts: Sweep/havok-graph-steps hooks the starts of the same functions.

namespace re_bench::probe::r13_load_ragdoll
{
    namespace
    {
        using P = void*;
        using C = const void*;
        using Sites = std::array<std::vector<std::uintptr_t>, 4>;

        constexpr std::uint32_t SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t READY_FRAMES = 600;
        constexpr std::uint32_t KNOCK_FRAMES = 900;
        constexpr std::uint32_t DEAD_FRAMES = 300;
        constexpr std::uint32_t CHECKED = 32;
        // game units the Init test moves the output's world-from-model up by, and the game-to-Havok scale
        constexpr float SHIFT = 35.0F;
        constexpr float HAVOK_SCALE = 0.0142875F;

        std::string rtti(const void* a_object)
        {
            const auto name = a_object ? re::rttiName(a_object) : std::nullopt;
            return name ? name->name : std::string(a_object ? "?" : "no object");
        }

        // ---- the call sites (RVAs read off the exes: og, ng, ae, vr), each a direct E8 call of the binding

        // hkbRagdollDriver::DriveToPose: BeforeWholePhysicsUpdate (OG 1348502 +0x12F), OG 733591 / NG 2256892 (+0x116 /
        // +0x11D), hkbRagdollSceneModifier::modify (OG 1200967 +0xA0)
        const Sites DRIVE_TO_POSE_SITES{
            { { 0x161c64f, 0x16272c6, 0x19b8120 }, { 0x1201914, 0x120d0bd, 0x14458bf }, { 0x131bf84, 0x132772d, 0x155feff }, { 0x16a400f, 0x16aec86, 0x1a3aa20 } }
        };
        // DriveToPose +0xD7B (og, vr) / +0xFD4 (ng, ae)
        const Sites MAP_HIGH_RES_SITES{ { { 0x16febfb }, { 0x127a894 }, { 0x1394f24 }, { 0x177f53b } } };
        // DriveToPose's two calls: the rigid-body controller (+0x1024 / +0x127D), the powered one (+0x10E6 / +0x1344)
        const Sites DRIVE_CONTROLLER_SITES{ { { 0x16feea4, 0x16fef66 }, { 0x127ab3d, 0x127ac04 }, { 0x13951cd, 0x1395294 }, { 0x177f7e4, 0x177f8a6 } } };
        // DriveToPose's keyframed bones (+0x1235 / +0x1494), hkbAttachmentManager::updateKeyframeRigidBody (OG 86878 +0x189)
        const Sites HARD_KEYFRAME_SITES{ { { 0x16ff0b5, 0x18c7219 }, { 0x127ad54, 0x13a75aa }, { 0x13953e4, 0x14c1c4a }, { 0x177f9f5, 0x19494c9 } } };
        // AnimationFileManagerSingleton's slot 2 (OG 590672 / NG 2257433) +0x1AD / +0x1A6
        const Sites IS_HKX_SITES{ { { 0x16a71ad }, { 0x124e536 }, { 0x1368bb6 }, { 0x1727a3d } } };
        // the same callback (+0x1F4 / +0x1F7), and the queued sub-behavior load (OG 78256 / NG 2258172) +0xA5 / +0xA6
        const Sites RETRIEVE_BINDING_SITES{ { { 0x16a71f4, 0x1714275 }, { 0x124e587, 0x1287a96 }, { 0x1368c07, 0x13a2126 }, { 0x1727a84, 0x1794d15 } } };

        enum Binding : std::size_t
        {
            kDriveToPose,
            kMapHighRes,
            kDriveController,
            kHardKeyFrame,
            kBindingCount,
        };

        constexpr std::array<const char*, kBindingCount> NAMES{ "hkbRagdollDriver::DriveToPose",
            "hkbRagdollDriver::MapHighResPoseLocalToLowResPoseLocal",
            "hkbRagdollUtils::DriveControllerToPose",
            "hkbPhysicsUtils::ApplyHardKeyFrame" };

        std::uintptr_t function(const Binding a_binding)
        {
            switch (a_binding) {
            case kDriveToPose:
                return REL::Relocation<std::uintptr_t>{ REL::RelocationID(993992, 2258034) }.address();
            case kMapHighRes:
                return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1116532, 2258042) }.address();
            case kDriveController:
                return REL::Relocation<std::uintptr_t>{ REL::RelocationID(660257, 2261030) }.address();
            case kHardKeyFrame:
                return REL::Relocation<std::uintptr_t>{ REL::RelocationID(401475, 2261039) }.address();
            default:
                return 0;
            }
        }

        const Sites& sitesOf(const Binding a_binding)
        {
            switch (a_binding) {
            case kDriveToPose:
                return DRIVE_TO_POSE_SITES;
            case kMapHighRes:
                return MAP_HIGH_RES_SITES;
            case kDriveController:
                return DRIVE_CONTROLLER_SITES;
            default:
                return HARD_KEYFRAME_SITES;
            }
        }

        /**
         * What the hooks of one binding saw: every call, the first CHECKED judged, those that broke a check, the first
         * failure and a sample of a good call.
         */
        struct Seen
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> checked{ 0 };
            std::atomic<std::uint32_t> bad{ 0 };
            std::mutex lock;
            std::string firstBad;
            std::string sample;
            std::uint32_t hooked = 0;
            std::uint32_t sites = 0;
            bool tried = false;
        };

        std::array<Seen, kBindingCount>& seen()
        {
            static std::array<Seen, kBindingCount> all;
            return all;
        }

        // the original call targets, by binding and site
        std::array<std::array<std::uintptr_t, 3>, kBindingCount>& originals()
        {
            static std::array<std::array<std::uintptr_t, 3>, kBindingCount> all{};
            return all;
        }

        /**
         * Counts a call and, for the first CHECKED, records a_why (empty when every check held) or a sample.
         */
        void judgeCall(const Binding a_binding, const std::string& a_why, const std::string& a_sample)
        {
            auto& s = seen()[a_binding];
            if (s.checked.fetch_add(1) >= CHECKED) {
                return;
            }
            const std::scoped_lock guard(s.lock);
            if (!a_why.empty()) {
                ++s.bad;
                if (s.firstBad.empty()) {
                    s.firstBad = a_why;
                }
            } else if (s.sample.empty()) {
                s.sample = a_sample;
            }
        }

        void resetSeen()
        {
            for (auto& s : seen()) {
                s.calls = 0;
                s.checked = 0;
                s.bad = 0;
                const std::scoped_lock guard(s.lock);
                s.firstBad.clear();
                s.sample.clear();
            }
        }

        // the DriveToPose call this thread is in, for the checks of the calls it makes
        struct DriveFrame
        {
            RE::hkbRagdollDriver* driver = nullptr;
            float deltaTime = 0.0F;
        };

        thread_local DriveFrame t_frame;

        bool finite(const float a_value)
        {
            return std::isfinite(a_value) && std::fabs(a_value) < 1.0e5F;
        }

        bool unitQuaternion(const float* a_q)
        {
            const float length = a_q[0] * a_q[0] + a_q[1] * a_q[1] + a_q[2] * a_q[2] + a_q[3] * a_q[3];
            return std::isfinite(length) && std::fabs(length - 1.0F) < 0.02F;
        }

        /**
         * The driver's hknp ragdoll, through the interfaces S26 proved: null when its interface isn't hknp's or it has no
         * ragdoll.
         */
        RE::hknpRagdoll* ragdollOf(RE::hkbRagdollDriver* a_driver)
        {
            if (!a_driver || rtti(a_driver->ragdollInterface) != "hkbnpRagdollInterface") {
                return nullptr;
            }
            return static_cast<RE::hkbnpRagdollInterface*>(a_driver->ragdollInterface)->ragdoll.get();
        }

        std::int32_t ragdollBones(RE::hkbRagdollDriver* a_driver)
        {
            const auto* ragdoll = ragdollOf(a_driver);
            const auto* skeleton = ragdoll ? ragdoll->skeleton.get() : nullptr;
            return skeleton ? static_cast<std::int32_t>(skeleton->bones.size()) : -1;
        }

        // ---- the Init test: InitRagdollPoseAndVelocity on the probe's own dead settler, inside DriveToPose

        struct InitTest
        {
            std::atomic<RE::hkbRagdollDriver*> armed{ nullptr };
            std::atomic<bool> done{ false };
            std::mutex lock;
            std::string failure;
            std::vector<std::pair<std::string, std::string>> notes;
        };

        InitTest& initTest()
        {
            static InitTest test;
            return test;
        }

        std::vector<std::array<float, 3>> bodyPositions(RE::hknpRagdoll& a_ragdoll)
        {
            std::vector<std::array<float, 3>> positions;
            auto* world = a_ragdoll.world.get();
            for (const auto id : a_ragdoll.bodyIds) {
                const auto& body = world->GetBody(id);
                positions.push_back({ body.translation[0], body.translation[1], body.translation[2] });
            }
            return positions;
        }

        /**
         * Calls InitRagdollPoseAndVelocity twice on the context and output DriveToPose got: as they are with no time step,
         * then with the output's world-from-model (track 0) SHIFT units higher and DriveToPose's step. Every body must
         * move up by SHIFT in Havok units between the two, and get an upward velocity. Track 0 is put back after.
         */
        std::string runInitTest(RE::hkbRagdollDriver* a_driver, const float a_deltaTime, void* a_context, void* a_output)
        {
            auto& test = initTest();
            const auto note = [&](std::string a_key, std::string a_value) {
                test.notes.emplace_back(std::move(a_key), std::move(a_value));
            };
            auto* ragdoll = ragdollOf(a_driver);
            if (!ragdoll || !ragdoll->world || ragdoll->bodyIds.empty()) {
                return "the armed driver has no hknp ragdoll with bodies";
            }
            // the output's tracks (hkbGeneratorOutput::m_tracks): a count at +4, 0x10-byte headers from +0x10 (numData +2,
            // dataOffset +4, elementSizeBytes +6); track 0 is world-from-model, an hkQsTransform (Init reads it at
            // VR 0x178088E: [[output] + 0x14] + [output])
            auto* tracks = *static_cast<std::byte**>(a_output);
            const auto numTracks = tracks ? *reinterpret_cast<const std::int32_t*>(tracks + 4) : 0;
            const auto numData = tracks ? *reinterpret_cast<const std::int16_t*>(tracks + 0x12) : 0;
            const auto dataOffset = tracks ? *reinterpret_cast<const std::int16_t*>(tracks + 0x14) : 0;
            const auto elementSize = tracks ? *reinterpret_cast<const std::int16_t*>(tracks + 0x16) : 0;
            note("output track 0", std::format("{} tracks; track 0: {} element of {:#x} bytes at {:#x}", numTracks, numData, elementSize, dataOffset));
            if (numTracks < 3 || numData != 1 || elementSize != 0x30 || dataOffset < 0x10 + numTracks * 0x10) {
                return "skip: the output's track 0 isn't one hkQsTransform after the headers";
            }
            auto* worldFromModel = reinterpret_cast<RE::hkQsTransformf*>(tracks + dataOffset);
            const float step = a_deltaTime > 0.0F ? a_deltaTime : 1.0F / 60.0F;
            const bool hasLastPose = a_driver->lastPoseLocal != nullptr;
            const auto& context = *static_cast<const RE::hkbContext*>(a_context);
            const auto& output = *static_cast<const RE::hkbGeneratorOutput*>(a_output);

            const auto before = bodyPositions(*ragdoll);
            a_driver->InitRagdollPoseAndVelocity(context, output, 0.0F);
            const auto first = bodyPositions(*ragdoll);
            const float z = worldFromModel->translation.z;
            worldFromModel->translation.z = z + SHIFT;
            a_driver->InitRagdollPoseAndVelocity(context, output, step);
            worldFromModel->translation.z = z;
            const auto second = bodyPositions(*ragdoll);

            const float want = SHIFT * HAVOK_SCALE;
            float moved = 0.0F;
            float worst = 0.0F;
            float upward = 0.0F;
            std::uint32_t slower = 0;
            auto* world = ragdoll->world.get();
            for (std::size_t i = 0; i < second.size(); ++i) {
                for (std::size_t k = 0; k < 3; ++k) {
                    moved = (std::max)(moved, std::fabs(first[i][k] - before[i][k]));
                }
                const float dx = second[i][0] - first[i][0];
                const float dy = second[i][1] - first[i][1];
                const float dz = second[i][2] - first[i][2];
                worst = (std::max)({ worst, std::fabs(dx), std::fabs(dy), std::fabs(dz - want) });
                const float vz = world->GetBodyLinearVelocity(ragdoll->bodyIds[static_cast<std::int32_t>(i)]).z;
                upward += vz * step;
                if (vz * step < want * 0.5F) {
                    ++slower;
                }
            }
            upward /= static_cast<float>(second.size());
            note("bodies", std::format("{}; the first call moved them at most {:.4f}", second.size(), moved));
            note("shift", std::format("{:.4f} wanted, worst body off by {:.4f}", want, worst));
            note("velocity",
                hasLastPose ? std::format("mean upward {:.4f} per step of {:.4f} s, {} bodies below half the shift", upward, step, slower)
                            : std::string("the driver has no last pose: Init sets no velocities"));
            if (worst > 0.01F) {
                return std::format("the bodies didn't move up by {:.4f} with the output's world-from-model (worst {:.4f})", want, worst);
            }
            if (hasLastPose && slower > 0) {
                return std::format("{} of {} bodies got no upward velocity toward the raised pose", slower, second.size());
            }
            return {};
        }

        /**
         * DriveToPose's call-site hook: runs the armed Init test once, then the engine's call with this thread's frame
         * set for the checks of the helpers it calls.
         */
        template <std::size_t S>
        void driveToPoseHooked(RE::hkbRagdollDriver* a_driver, float a_deltaTime, P a_context, P a_output)
        {
            ++seen()[kDriveToPose].calls;
            auto& test = initTest();
            if (test.armed.load() == a_driver && a_driver && !test.done.exchange(true)) {
                auto why = runInitTest(a_driver, a_deltaTime, a_context, a_output);
                const std::scoped_lock guard(test.lock);
                test.failure = why.empty() ? std::string("ok") : std::move(why);
            }
            const auto previous = t_frame;
            t_frame = { a_driver, a_deltaTime };
            reinterpret_cast<void (*)(RE::hkbRagdollDriver*, float, P, P)>(originals()[kDriveToPose][S])(a_driver, a_deltaTime, a_context, a_output);
            t_frame = previous;
        }

        /**
         * MapHighResPoseLocalToLowResPoseLocal's hook: the ragdoll pose it writes has one unit-rotation transform per
         * ragdoll bone, which the driver's own ragdoll skeleton counts.
         */
        template <std::size_t S>
        void mapHighResHooked(RE::hkbRagdollDriver* a_driver, C a_high, std::int32_t a_numHigh, RE::hkQsTransformf* a_low, std::int32_t a_numLow)
        {
            reinterpret_cast<void (*)(RE::hkbRagdollDriver*, C, std::int32_t, RE::hkQsTransformf*, std::int32_t)>(
                originals()[kMapHighRes][S])(a_driver, a_high, a_numHigh, a_low, a_numLow);
            ++seen()[kMapHighRes].calls;
            std::string why;
            const auto bones = ragdollBones(a_driver);
            if (rtti(a_driver) != "hkbRagdollDriver") {
                why = "called on a " + rtti(a_driver);
            } else if (a_numLow != bones || a_numHigh <= a_numLow) {
                why = std::format("{} -> {} bones; the ragdoll skeleton has {}", a_numHigh, a_numLow, bones);
            } else {
                for (std::int32_t i = 0; i < a_numLow && why.empty(); ++i) {
                    const auto& t = a_low[i];
                    if (!unitQuaternion(&t.rotation.vec.x) || !finite(t.translation.x) || !finite(t.translation.y) || !finite(t.translation.z)) {
                        why = std::format("ragdoll bone {} isn't a transform with a unit rotation", i);
                    }
                }
            }
            judgeCall(kMapHighRes, why, std::format("{} -> {} bones (the ragdoll skeleton's)", a_numHigh, a_numLow));
        }

        /**
         * DriveControllerToPose's calls by what they did: made a controller (the bool set), drove the one the field held,
         * or neither (the bool clear and the field empty: the body, VR 0x192A6AA..0x192A6C9, then does nothing).
         */
        struct ControllerCounts
        {
            std::atomic<std::uint32_t> made{ 0 };
            std::atomic<std::uint32_t> drove{ 0 };
            std::atomic<std::uint32_t> idle{ 0 };
            std::mutex lock;
            std::string firstIdle;
        };

        ControllerCounts& controllerCounts()
        {
            static ControllerCounts counts;
            return counts;
        }

        /**
         * DriveControllerToPose's hook: the physics interface is hknp's, the bone count the ragdoll's, and the controller
         * in the driver's field (VR's DriveToPose passes &driver+0x88, then +0x80) is of that field's class. The body makes
         * one (physics slot 6) only when the bool is set (DriveToPose passes its first-frame flags +0xB5 / +0xB6) and drives
         * it only when the field holds one: a clear bool leaves the field as it was, an empty one included.
         */
        template <std::size_t S>
        void driveControllerHooked(P a_physics, P a_setup, P a_instanceSetup, P a_data, bool a_isActive, float* a_weights, std::int32_t a_numBones, float a_deltaTime, P a_pose,
            std::int32_t a_numPose, P a_worldFromModel, RE::hkbRagdollController** a_controller)
        {
            const auto* held = a_controller ? *a_controller : nullptr;
            reinterpret_cast<void (*)(P, P, P, P, bool, float*, std::int32_t, float, P, std::int32_t, P, RE::hkbRagdollController**)>(
                originals()[kDriveController]
                           [S])(a_physics, a_setup, a_instanceSetup, a_data, a_isActive, a_weights, a_numBones, a_deltaTime, a_pose, a_numPose, a_worldFromModel, a_controller);
            ++seen()[kDriveController].calls;
            std::string why;
            const auto* controller = a_controller ? *a_controller : nullptr;
            const auto made = rtti(controller);
            auto* driver = t_frame.driver;
            auto& counts = controllerCounts();
            ++(a_isActive ? counts.made : controller ? counts.drove : counts.idle);
            const auto flags = driver ? std::format("; driver flags first rigid {} first powered {} rigid on {} powered on {}",
                                            driver->firstGenerateAfterRigidBodyControllerActive,
                                            driver->firstGenerateAfterPoweredControllerActive,
                                            driver->isRigidBodyControllerEnabled,
                                            driver->isPoweredControllerEnabled)
                                      : std::string();
            if (rtti(a_physics) != "hkbnpPhysicsInterface") {
                why = "the physics interface is a " + rtti(a_physics);
            } else if (!a_controller) {
                why = "no controller field";
            } else if (!a_isActive && controller != held) {
                why = std::format("not asked to make a controller, it changed the field from {} to {}", rtti(held), made);
            } else if (!a_isActive && !controller) {
                // nothing to make or drive: the call is right to do nothing; it only counts, outside the checked ones
                const std::scoped_lock guard(counts.lock);
                if (counts.firstIdle.empty()) {
                    counts.firstIdle = std::format("{} field{}", a_controller == (driver ? &driver->ragdollPoweredController : nullptr) ? "powered" : "rigid-body", flags);
                }
                return;
            } else if (made != "hkbnpRagdollPoweredConstraintController" && made != "hkbnpRagdollRigidBodyController") {
                why = (a_isActive ? "asked to make a controller, it leaves a " : "the controller it drove is a ") + made + flags;
            } else if (driver) {
                const bool powered = a_controller == &driver->ragdollPoweredController;
                const bool rigid = a_controller == &driver->ragdollRigidBodyController;
                if (!powered && !rigid) {
                    why = "the controller isn't one of the driver's two fields";
                } else if (made != (powered ? "hkbnpRagdollPoweredConstraintController" : "hkbnpRagdollRigidBodyController")) {
                    why = std::format("the {} field got a {}", powered ? "powered" : "rigid-body", made);
                } else if (a_numBones != ragdollBones(driver)) {
                    why = std::format("{} bones; the ragdoll has {}", a_numBones, ragdollBones(driver));
                }
            }
            judgeCall(kDriveController, why, std::format("{} ({} bones, made {}, {} pose transforms)", made, a_numBones, a_isActive, a_numPose));
        }

        /**
         * ApplyHardKeyFrame's hook: an hknp physics interface, a unit rotation, and a fourth argument that is one over
         * DriveToPose's time step (VR 0x177F9DF: 1.0 / deltaTime), not the step itself.
         */
        template <std::size_t S>
        void hardKeyFrameHooked(P a_physics, const RE::hkVector4f* a_position, const RE::hkQuaternionf* a_rotation, float a_fourth, P a_body)
        {
            std::string why;
            if (rtti(a_physics) != "hkbnpPhysicsInterface") {
                why = "the physics interface is a " + rtti(a_physics);
            } else if (!a_rotation || !unitQuaternion(&a_rotation->vec.x) || !a_position || !finite(a_position->x)) {
                why = "no unit rotation or no finite position";
            } else if (t_frame.driver && t_frame.deltaTime > 0.0F && std::fabs(a_fourth * t_frame.deltaTime - 1.0F) > 0.01F) {
                why = std::format("the fourth argument {} isn't 1 / {} (DriveToPose's step)", a_fourth, t_frame.deltaTime);
            }
            const auto sample = std::format("body {}, fourth {} with step {}", rtti(a_body), a_fourth, t_frame.deltaTime);
            reinterpret_cast<void (*)(P, const RE::hkVector4f*, const RE::hkQuaternionf*, float, P)>(
                originals()[kHardKeyFrame][S])(a_physics, a_position, a_rotation, a_fourth, a_body);
            ++seen()[kHardKeyFrame].calls;
            judgeCall(kHardKeyFrame, why, sample);
        }

        template <std::size_t S>
        std::uintptr_t hookOf(const Binding a_binding)
        {
            switch (a_binding) {
            case kDriveToPose:
                return reinterpret_cast<std::uintptr_t>(&driveToPoseHooked<S>);
            case kMapHighRes:
                return reinterpret_cast<std::uintptr_t>(&mapHighResHooked<S>);
            case kDriveController:
                return reinterpret_cast<std::uintptr_t>(&driveControllerHooked<S>);
            default:
                return reinterpret_cast<std::uintptr_t>(&hardKeyFrameHooked<S>);
            }
        }

        std::uintptr_t hookAt(const Binding a_binding, const std::size_t a_site)
        {
            switch (a_site) {
            case 0:
                return hookOf<0>(a_binding);
            case 1:
                return hookOf<1>(a_binding);
            default:
                return hookOf<2>(a_binding);
            }
        }

        /**
         * Writes each binding's call-site hooks once a session, on the game thread; they stay and call on.
         */
        void installRagdollHooks()
        {
            const auto base = REL::Module::get().base();
            for (std::size_t b = 0; b < kBindingCount; ++b) {
                const auto binding = static_cast<Binding>(b);
                auto& s = seen()[b];
                if (s.tried) {
                    continue;
                }
                s.tried = true;
                const auto& sites = sitesOf(binding)[re::runtimeIndex()];
                s.sites = static_cast<std::uint32_t>(sites.size());
                for (std::size_t i = 0; i < sites.size() && i < 3; ++i) {
                    const auto original = f4cf::common::writeCallHook(base + sites[i], function(binding), hookAt(binding, i), NAMES[b]);
                    originals()[b][i] = original;
                    s.hooked += original != 0 ? 1 : 0;
                }
            }
        }

        /**
         * Notes each binding's counts; answers the first that wasn't hooked or broke a check.
         */
        std::string noteSeen(Context& ctx, const std::array<std::uint32_t, kBindingCount>& a_before)
        {
            std::string failure;
            for (std::size_t b = 0; b < kBindingCount; ++b) {
                auto& s = seen()[b];
                const std::scoped_lock guard(s.lock);
                ctx.note(NAMES[b],
                    std::format("{} calls ({} before the trigger), {} of {} checked broke a check; {} of {} sites hooked{}",
                        s.calls.load(),
                        a_before[b],
                        s.bad.load(),
                        (std::min)(s.checked.load(), CHECKED),
                        s.hooked,
                        s.sites,
                        s.sample.empty() ? "" : "; e.g. " + s.sample));
                if (failure.empty() && s.hooked < s.sites) {
                    failure = std::format("{}: {} of {} call sites hooked", NAMES[b], s.hooked, s.sites);
                }
                if (failure.empty() && s.bad > 0) {
                    failure = std::format("{}: {}", NAMES[b], s.firstBad);
                }
            }
            return failure;
        }

        std::uint32_t knockStateOf(const RE::Actor& a_actor)
        {
            std::uint32_t flags = 0;
            std::memcpy(&flags, reinterpret_cast<const std::byte*>(static_cast<const RE::ActorState*>(&a_actor)) + 0x08, sizeof(flags));
            return (flags >> (REL::Module::IsVR() ? 22 : 21)) & 0xF;
        }

        RE::hkbRagdollDriver* driverOf(RE::Actor& a_actor)
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            if (!a_actor.GetAnimationGraphManagerImpl(manager) || !manager || manager->graph.empty() || !manager->graph[0]) {
                return nullptr;
            }
            return manager->graph[0]->character.ragdollDriver.get();
        }

        // ---- R13/load-ragdoll-knock: a settler knocked down and getting up, then killed

        struct KnockRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t readyAt = 0;
            std::uint32_t knockedAt = 0;
            std::uint32_t killedAt = 0;
            std::array<std::uint32_t, kBindingCount> before{};
            std::string knockStates;
            std::uint32_t lastKnock = 99;
        };

        Step knockStep(Context& ctx)
        {
            auto& run = ctx.state<KnockRun>();
            if (ctx.step() == 0) {
                installRagdollHooks();
                run.handle = d_common::placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto finish = [&](Step a_outcome) {
                d_common::removeSettler(ctx, run.handle);
                return a_outcome;
            };
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            if (run.readyAt == 0) {
                const auto* process = actor->currentProcess;
                if (!process || !process->middleHigh || !actor->Get3D() || !driverOf(*actor)) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the settler's graph never had a ragdoll driver"));
                }
                run.readyAt = ctx.frame();
                resetSeen();
                auto& counts = controllerCounts();
                counts.made = 0;
                counts.drove = 0;
                counts.idle = 0;
                const std::scoped_lock guard(counts.lock);
                counts.firstIdle.clear();
                return Step::next();
            }
            if (run.knockedAt == 0) {
                if (ctx.frame() < run.readyAt + 60) {
                    return Step::next();
                }
                for (std::size_t b = 0; b < kBindingCount; ++b) {
                    run.before[b] = seen()[b].calls.load();
                }
                const auto origin = RE::PlayerCharacter::GetSingleton()->data.location;
                actor->currentProcess->KnockExplosion(actor, origin, 15.0F);
                run.knockedAt = ctx.frame();
                return Step::next();
            }
            if (const auto knock = knockStateOf(*actor); knock != run.lastKnock) {
                run.lastKnock = knock;
                run.knockStates += std::format("{}{}@{}", run.knockStates.empty() ? "" : " ", knock, ctx.frame() - run.knockedAt);
            }
            if (run.killedAt == 0) {
                if (ctx.frame() < run.knockedAt + KNOCK_FRAMES) {
                    return Step::next();
                }
                ctx.note("knock states (state@frame)", run.knockStates);
                for (std::size_t b = 1; b < kBindingCount; ++b) {
                    ctx.note(std::string(NAMES[b]) + " by the knock-down", std::format("{} calls", seen()[b].calls.load() - run.before[b]));
                }
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0F, true, false);
                run.killedAt = ctx.frame();
                return Step::next();
            }
            if (ctx.frame() < run.killedAt + DEAD_FRAMES) {
                return Step::next();
            }
            const auto failure = noteSeen(ctx, run.before);
            auto& counts = controllerCounts();
            {
                const std::scoped_lock guard(counts.lock);
                ctx.note("hkbRagdollUtils::DriveControllerToPose's calls",
                    std::format("{} made a controller, {} drove one, {} had none to make or drive{}",
                        counts.made.load(),
                        counts.drove.load(),
                        counts.idle.load(),
                        counts.firstIdle.empty() ? "" : " (the first: " + counts.firstIdle + ")"));
            }
            if (!failure.empty()) {
                return finish(Step::fail(failure));
            }
            std::uint32_t reached = 0;
            for (std::size_t b = 1; b < kBindingCount; ++b) {
                // a DriveControllerToPose that never had a controller did nothing to check
                const bool did = b != kDriveController || counts.made + counts.drove > 0;
                reached += did && seen()[b].calls.load() > run.before[b] ? 1 : 0;
            }
            if (seen()[kDriveToPose].calls == 0) {
                return finish(Step::fail("DriveToPose's call sites saw no call"));
            }
            return finish(
                reached ? Step::pass(std::format("{} of 3 helpers reached and checked", reached)) : Step::skip("the knock-down and the death reached none of the three helpers"));
        }

        // ---- R13/load-ragdoll-init: InitRagdollPoseAndVelocity on the probe's own dead settler's ragdoll

        struct InitRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t killedAt = 0;
            std::uint32_t inWorldAt = 0;
            std::uint32_t armedAt = 0;
        };

        Step initStep(Context& ctx)
        {
            auto& run = ctx.state<InitRun>();
            auto& test = initTest();
            if (ctx.step() == 0) {
                installRagdollHooks();
                test.armed = nullptr;
                run.handle = d_common::placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto finish = [&](Step a_outcome) {
                test.armed = nullptr;
                d_common::removeSettler(ctx, run.handle);
                return a_outcome;
            };
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            if (run.killedAt == 0) {
                if (!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the settler's 3D never loaded"));
                }
                actor->KillImpl(RE::PlayerCharacter::GetSingleton(), 1000.0F, true, true);
                run.killedAt = ctx.frame();
                return Step::next();
            }
            auto* driver = driverOf(*actor);
            auto* ragdoll = ragdollOf(driver);
            if (run.inWorldAt == 0) {
                if (!ragdoll || !ragdoll->world) {
                    return ctx.frame() < run.killedAt + DEAD_FRAMES ? Step::next() : finish(Step::fail("the killed settler's ragdoll never came into the world"));
                }
                run.inWorldAt = ctx.frame();
                return Step::next();
            }
            if (run.armedAt == 0) {
                if (ctx.frame() < run.inWorldAt + 30) {
                    return Step::next();
                }
                {
                    const std::scoped_lock guard(test.lock);
                    test.failure.clear();
                    test.notes.clear();
                }
                test.done = false;
                test.armed = driver;
                run.armedAt = ctx.frame();
                return Step::next();
            }
            std::string failure;
            {
                const std::scoped_lock guard(test.lock);
                failure = test.failure;
                if (!failure.empty()) {
                    for (const auto& [key, value] : test.notes) {
                        ctx.note(key, value);
                    }
                }
            }
            if (failure.empty()) {
                return ctx.frame() < run.armedAt + 180 ? Step::next() : finish(Step::skip("no DriveToPose call on the dead settler's driver after it was armed"));
            }
            ctx.note("DriveToPose calls seen", std::format("{}", seen()[kDriveToPose].calls.load()));
            if (failure == "ok") {
                return finish(Step::pass("InitRagdollPoseAndVelocity set the ragdoll to the output's pose, raised with its world-from-model"));
            }
            return finish(failure.starts_with("skip: ") ? Step::skip(failure.substr(6)) : Step::fail(failure));
        }

        // ---- R13/load-graph-files: IsHkxDerivativeDBData and RetrieveBindingFromContainer while a creature's clips load

        struct FileSeen
        {
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> bad{ 0 };
            std::atomic<std::uint32_t> yes{ 0 };
            std::mutex lock;
            std::string firstBad;
            std::deque<std::string> names;
            std::string folder;
            std::uint32_t inFolder = 0;
        };

        FileSeen& hkxSeen()
        {
            static FileSeen s;
            return s;
        }

        FileSeen& bindingSeen()
        {
            static FileSeen s;
            return s;
        }

        void fileBad(FileSeen& a_seen, std::string a_why)
        {
            ++a_seen.bad;
            const std::scoped_lock guard(a_seen.lock);
            if (a_seen.firstBad.empty()) {
                a_seen.firstBad = std::move(a_why);
            }
        }

        re::WatchSpec isHkxSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(866220, 2256545) };
            return { .binding = "BShkbHkxDBUtils::IsHkxDerivativeDBData", .function = at.address(), .sites = d_sites::absolute(IS_HKX_SITES) };
        }

        re::WatchSpec retrieveSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(517701, 2258079) };
            return { .binding = "BShkbUtils::RetrieveBindingFromContainer", .function = at.address(), .sites = d_sites::absolute(RETRIEVE_BINDING_SITES) };
        }

        /**
         * IsHkxDerivativeDBData's check, while the call runs: true exactly for data whose RTTI is BShkbHkxDB::hkxDBData
         * or BShkbHkxDB::ProjectDBData (the object a_data is the BSAnimationDBData part of).
         */
        void afterIsHkx(const re::WatchCall& a_call)
        {
            auto& s = hkxSeen();
            ++s.calls;
            const auto* data = reinterpret_cast<const void*>(a_call.args[0]);
            const auto name = data ? re::rttiName(data) : std::nullopt;
            const auto decorated = name ? name->decorated : std::string("?");
            const bool want = decorated == ".?AVhkxDBData@BShkbHkxDB@@" || decorated == ".?AVProjectDBData@BShkbHkxDB@@";
            const bool got = (a_call.result & 0xFF) != 0;
            s.yes += got ? 1 : 0;
            if (got != want) {
                fileBad(s, std::format("answered {} for a {}", got, decorated));
            }
        }

        /**
         * The first binding of the container's hkaAnimationContainer and its binding count, read from Havok's layouts
         * (hkRootLevelContainer: an array of {name, class name, object}; hkaAnimationContainer: bindings at +0x30, count
         * +0x38): no container is (0, 0).
         */
        std::pair<std::uintptr_t, std::int32_t> firstBinding(const std::uintptr_t a_container)
        {
            const auto variants = REL::guarded_read<std::uintptr_t>(a_container).value_or(0);
            const auto count = REL::guarded_read<std::int32_t>(a_container + 8).value_or(0);
            for (std::int32_t i = 0; variants && i < count && i < 64; ++i) {
                const auto object = REL::guarded_read<std::uintptr_t>(variants + i * 0x18 + 0x10).value_or(0);
                if (object && rtti(reinterpret_cast<const void*>(object)) == "hkaAnimationContainer") {
                    const auto bindings = REL::guarded_read<std::uintptr_t>(object + 0x30).value_or(0);
                    const auto numBindings = REL::guarded_read<std::int32_t>(object + 0x38).value_or(0);
                    const auto first = bindings && numBindings > 0 ? REL::guarded_read<std::uintptr_t>(bindings).value_or(0) : 0;
                    return { first, numBindings };
                }
            }
            return { 0, 0 };
        }

        /**
         * RetrieveBindingFromContainer's check, while the call runs: the binding it gives is the container's first one
         * (an hkaAnimationBinding) and it answers the container's binding count. Keeps the last names it was given.
         */
        void afterRetrieve(const re::WatchCall& a_call)
        {
            auto& s = bindingSeen();
            ++s.calls;
            const auto container = static_cast<std::uintptr_t>(a_call.args[0]);
            const auto given = REL::guarded_read<std::uintptr_t>(static_cast<std::uintptr_t>(a_call.args[1])).value_or(0);
            const auto count = static_cast<std::int32_t>(a_call.result & 0xFFFFFFFF);
            const auto [first, numBindings] = firstBinding(container);
            if (given != first || (first && count != numBindings)) {
                fileBad(s, std::format("gave {:#x} and {} for a container whose first binding is {:#x} of {}", given, count, first, numBindings));
            } else if (given && rtti(reinterpret_cast<const void*>(given)) != "hkaAnimationBinding") {
                fileBad(s, "gave a " + rtti(reinterpret_cast<const void*>(given)));
            }
            s.yes += given ? 1 : 0;
            const auto* text = reinterpret_cast<const char*>(a_call.args[2]);
            std::string name = text ? std::string(text) : std::string("null");
            const std::scoped_lock guard(s.lock);
            if (!s.folder.empty() && _strnicmp(name.c_str(), s.folder.c_str(), s.folder.size()) == 0) {
                ++s.inFolder;
            }
            s.names.push_back(std::move(name));
            if (s.names.size() > 4) {
                s.names.pop_front();
            }
        }

        constexpr std::array<std::string_view, 3> CREATURE_RACES{ "RadstagRace", "BrahminRace", "MoleratRace" };

        struct GraphRun
        {
            RE::ObjectRefHandle handle;
            std::uint32_t loadedAt = 0;
            std::uint32_t hkxBefore = 0;
            std::uint32_t bindingBefore = 0;
        };

        Step graphFilesStep(Context& ctx)
        {
            auto& run = ctx.state<GraphRun>();
            const auto finish = [&](Step a_outcome) {
                if (const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                run.handle = {};
                return a_outcome;
            };
            if (ctx.step() == 0) {
                const auto hkx = d_common::installAll(ctx, { isHkxSpec(), retrieveSpec() });
                if (!hkx[0]->written() || !hkx[1]->written()) {
                    return Step::fail("the call-site watches weren't written");
                }
                hkx[0]->setAfter(afterIsHkx);
                hkx[1]->setAfter(afterRetrieve);
                const auto& bases = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>();
                RE::TESNPC* base = nullptr;
                for (const auto race : CREATURE_RACES) {
                    const auto found = std::ranges::find_if(bases, [&](RE::TESNPC* a_npc) {
                        const auto* formRace = a_npc->GetFormRace();
                        return formRace && formRace->formEditorID == race && !a_npc->IsUnique() && !a_npc->IsEssential();
                    });
                    if (found != bases.end()) {
                        base = *found;
                        ctx.note("creature", std::format("{} {:08X}", race, base->GetFormID()));
                        break;
                    }
                }
                if (!base) {
                    return Step::fail("no radstag, brahmin or molerat to place");
                }
                run.hkxBefore = hkxSeen().calls.load();
                run.bindingBefore = bindingSeen().calls.load();
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 400.0F;
                position.y += std::cos(player.data.angle.z) * 400.0F;
                run.handle = f4cf::game::placeInWorld(*base, position, 0.0F);
                const auto placed = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!placed) {
                    return Step::fail("the creature wasn't placed");
                }
                ctx.ownRef(placed->GetFormID());
                return Step::next();
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return finish(Step::fail("the creature is gone"));
            }
            if (run.loadedAt == 0) {
                if (!actor->Get3D() || !driverOf(*actor)) {
                    return ctx.frame() < READY_FRAMES ? Step::next() : finish(Step::fail("the creature's graph never loaded"));
                }
                RE::BSScrapArray<RE::BSStaticStringT<260>> projects;
                if (actor->PopulateGraphProjectsToLoad(actor->Get3D(), projects) && !projects.empty()) {
                    std::string project = projects[0].c_str();
                    ctx.note("graph project", project);
                    const std::scoped_lock guard(bindingSeen().lock);
                    bindingSeen().folder = project.substr(0, project.find_last_of("\\/") + 1);
                }
                run.loadedAt = ctx.frame();
                return Step::next();
            }
            if (ctx.frame() < run.loadedAt + 180) {
                return Step::next();
            }
            auto& hkx = hkxSeen();
            auto& binding = bindingSeen();
            std::string hkxBad;
            std::string bindingBad;
            std::string names;
            std::uint32_t inFolder = 0;
            {
                const std::scoped_lock guard(hkx.lock);
                hkxBad = hkx.firstBad;
            }
            {
                const std::scoped_lock guard(binding.lock);
                bindingBad = binding.firstBad;
                inFolder = binding.inFolder;
                for (const auto& name : binding.names) {
                    names += (names.empty() ? "" : ", ") + name;
                }
            }
            const auto hkxCalls = hkx.calls.load() - run.hkxBefore;
            const auto bindingCalls = binding.calls.load() - run.bindingBefore;
            ctx.note("BShkbHkxDBUtils::IsHkxDerivativeDBData",
                std::format("{} calls while the creature loaded ({} in all, {} true, {} broke the RTTI check)", hkxCalls, hkx.calls.load(), hkx.yes.load(), hkx.bad.load()));
            ctx.note("BShkbUtils::RetrieveBindingFromContainer",
                std::format("{} calls while the creature loaded ({} in all, {} with a binding, {} broke the container check, {} named in the project's folder); last: {}",
                    bindingCalls,
                    binding.calls.load(),
                    binding.yes.load(),
                    binding.bad.load(),
                    inFolder,
                    names));
            if (!hkxBad.empty()) {
                return finish(Step::fail("IsHkxDerivativeDBData " + hkxBad));
            }
            if (!bindingBad.empty()) {
                return finish(Step::fail("RetrieveBindingFromContainer " + bindingBad));
            }
            if (hkx.calls == 0 && binding.calls == 0) {
                return finish(Step::skip("no animation file finished loading while the creature loaded"));
            }
            return finish(Step::pass("each call agreed with the data's RTTI and the container's own bindings"));
        }
    }

    REBENCH_PROBE("R13", "load-ragdoll-knock", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + 60 + KNOCK_FRAMES + DEAD_FRAMES + 60,
            .description = "a settler of the probe's own knocked down (AIProcess::KnockExplosion), getting up, then killed: call-site hooks inside "
                           "hkbRagdollDriver::DriveToPose check MapHighResPoseLocalToLowResPoseLocal (the ragdoll skeleton's bone count, unit rotations), "
                           "DriveControllerToPose (a call asked to make one leaves the field's controller class there, another leaves the field as it "
                           "was) and ApplyHardKeyFrame (1 / the step)" },
        knockStep);

    REBENCH_PROBE("R13", "load-ragdoll-init", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + DEAD_FRAMES + 30 + 180 + 30,
            .description = "hkbRagdollDriver::InitRagdollPoseAndVelocity (no caller in the exes) called inside DriveToPose on the context and output the "
                           "engine made for the probe's own dead settler: raising the output's world-from-model raises every body by as much (hknpWorld bodies)" },
        initStep);

    REBENCH_PROBE("R13", "load-graph-files", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = READY_FRAMES + 180 + 30,
            .description = "a radstag (else a brahmin or molerat) placed by the probe loads its clips: IsHkxDerivativeDBData answers as the data's RTTI, "
                           "RetrieveBindingFromContainer gives the container's first hkaAnimationBinding and its count; the creature is deleted" },
        graphFilesStep);
}

// R13 load/havokworld: Havok worlds and physics systems the engine never makes, steps or moves in a run of its own. A
// world of the probe's own made and destroyed the way bhkWorld::Init does it, and stepped the way
// hkbnpPhysicsInterface::step does it; a stimpak's physics system moved into another interior's world (byName); the
// constraint templates of a hanging chain; a pending body's deferred activation against a control; a scaled convex
// shape of the probe's own rescaled, read back by its own CalcAabb.

namespace re_bench::probe::r13_load_havokworld
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr std::uint32_t NO_BROAD_PHASE = 0xFFFFFFFF;
        // hknpBodyManager::appendToPendingAddList (VR 0x17659C0, OG 145918) sets it on a body waiting to be added
        constexpr std::uint32_t PENDING_ADD = 0x40000;

        RE::bhkWorld* playerWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        bool isActive(const RE::hknpBody& a_body)
        {
            return (a_body.flags & std::to_underlying(RE::hknpCollisionFlagsEnum::kIsActive)) != 0;
        }

        bool isNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        // ---- the world of the probe's own

        // After CL's ~hknpWorld body, which calls the game's destructor, only empty destructors run: the world's
        // members hold plain pointers, and the ones that aren't trivially destructible are so only by hkBool's and
        // hkHandle's empty destructors
        static_assert(!std::is_same_v<decltype(RE::hknpWorld::materialLibrary), RE::hkRefPtr<RE::hknpMaterialLibrary>>);

        /**
         * The persistent block stream allocator bhkWorld::Init gives every world it makes (its cinfo + 0x30): OG 309444,
         * NG/AE 2704745 (bhkWorld::Init's read of it on each exe), VR 0x65A3DA0.
         */
        RE::hkBlockStreamAllocator* persistentAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(309444, 2704745) };
            return *at.get();
        }

        /**
         * The step-local block stream allocator bhkWorld::Update hands each step in its hknpStepInput (+0x08): OG 90125,
         * NG/AE 2704744 (bhkWorld::Update's read of it, 0x80 before the next global on each exe), VR 0x65A3D98.
         */
        RE::hkBlockStreamAllocator* stepAllocator()
        {
            static const REL::Relocation<RE::hkBlockStreamAllocator**> at{ REL::RelocationID(90125, 2704744) };
            return *at.get();
        }

        /**
         * hknpStepInput as bhkWorld::Update (VR 0x1DF7675) and hkbnpPhysicsInterface::step (VR 0x1958190) fill it.
         */
        struct StepInput
        {
            float deltaTime; // 00
            RE::hkBlockStreamAllocator* stepLocalStreamAllocator; // 08
            std::int32_t numCpuThreads; // 10
            std::int32_t unk14; // 14
            std::uint64_t pad18; // 18
        };

        static_assert(sizeof(StepInput) == sizeof(RE::hknpStepInput));

        /**
         * A world of the probe's own, by the engine's cinfo constructor (OG 957170 / NG 2257390 by IDMatch, VR 0x1724500)
         * and CL's hknpWorld constructor: single-threaded, a small body buffer, a 200 m broad phase, the game's
         * persistent allocator, and no write to the unit-scaled static constants the constructor would otherwise make.
         */
        struct OwnWorld
        {
            alignas(16) std::array<std::byte, sizeof(RE::hknpWorldCinfo)> cinfoMemory{};
            RE::hknpWorldCinfo* cinfo = nullptr;
            void* memory = nullptr;
            RE::hknpWorld* world = nullptr;
            static constexpr std::int32_t MEMORY = 0x800;

            std::string make()
            {
                using CinfoCtor = void (*)(RE::hknpWorldCinfo*);
                static const REL::Relocation<CinfoCtor> cinfoCtor{ REL::RelocationID(957170, 2257390) };
                const auto* router = RE::hkMemoryRouter::GetInstancePtr();
                if (!router || !router->heap) {
                    return "the game thread has no Havok heap";
                }
                cinfo = reinterpret_cast<RE::hknpWorldCinfo*>(cinfoMemory.data());
                cinfoCtor(cinfo);
                cinfo->bodyBufferCapacity = 256;
                cinfo->motionBufferCapacity = 256;
                cinfo->constraintBufferCapacity = 64;
                cinfo->persistentStreamAllocator = persistentAllocator();
                cinfo->simulationType = RE::hknpWorldCinfo::SimulationType::kSingleThreaded;
                cinfo->gravity = { 0.0f, 0.0f, -9.81f, 0.0f };
                cinfo->broadPhaseAabb.min = { -100.0f, -100.0f, -100.0f, 0.0f };
                cinfo->broadPhaseAabb.max = { 100.0f, 100.0f, 100.0f, 0.0f };
                cinfo->applyUnitScaleToStaticConstants = false;
                memory = router->heap->BlockAlloc(MEMORY);
                if (!memory) {
                    return "no memory from the Havok heap";
                }
                std::memset(memory, 0, MEMORY);
                world = ::new (memory) RE::hknpWorld(*cinfo);
                return {};
            }

            /**
             * CL's destructor, called by name so it runs CL's binding, then the memory back to the heap.
             */
            void destroy()
            {
                if (world) {
                    world->RE::hknpWorld::~hknpWorld();
                    world = nullptr;
                }
                if (memory) {
                    RE::hkMemoryRouter::GetInstance().heap->BlockFree(memory, MEMORY);
                    memory = nullptr;
                }
                if (cinfo) {
                    std::destroy_at(cinfo);
                    cinfo = nullptr;
                }
            }
        };

        /**
         * A dynamic sphere of the probe's own in a_world at its origin, falling free; its motion through a_motionId.
         */
        RE::hknpBodyId addSphere(RE::hknpWorld& a_world, const RE::hknpShape& a_shape, RE::hknpMotionId& a_motionId)
        {
            RE::hknpMotionCinfo motionInfo;
            motionInfo.inverseMass = 1.0f;
            motionInfo.centerOfMassWorld = { 0.0f, 0.0f, 0.0f, 0.0f };
            a_motionId = a_world.CreateMotion(motionInfo);
            RE::hknpBodyCinfo bodyInfo;
            bodyInfo.shape = &a_shape;
            bodyInfo.motionId = a_motionId;
            bodyInfo.position = { 0.0f, 0.0f, 0.0f, 0.0f };
            return a_world.CreateBody(bodyInfo, std::to_underlying(RE::hknpWorld::AdditionMode::kAddBodyNow));
        }

        // ---- R13/load-own-world: hknpWorld's constructor and destructor on a world of the probe's own

        Step ownWorldStep(Context& ctx)
        {
            auto* persistent = persistentAllocator();
            if (!persistent) {
                return Step::fail("the game has no persistent stream allocator");
            }
            const bool counted = persistent->GetMemorySize() != 0;
            const auto referencesBefore = persistent->GetReferenceCount();
            OwnWorld own;
            if (const auto error = own.make(); !error.empty()) {
                own.destroy();
                return Step::fail(error);
            }
            auto& world = *own.world;
            const auto made = className(&world);
            const auto referencesWith = persistent->GetReferenceCount();
            // GetCinfo is the constructor's inverse, tested: what the world says it was made from
            alignas(16) std::array<std::byte, sizeof(RE::hknpWorldCinfo)> backMemory{};
            auto* back = reinterpret_cast<RE::hknpWorldCinfo*>(backMemory.data());
            ::new (back) RE::hknpWorldCinfo{};
            world.GetCinfo(*back);
            const bool sameCinfo = back->bodyBufferCapacity >= 256 && back->motionBufferCapacity >= 256 && isNear(back->gravity.z, -9.81f, 0.001f) &&
                                   back->persistentStreamAllocator == persistent && back->simulationType.get() == RE::hknpWorldCinfo::SimulationType::kSingleThreaded;
            ctx.note("made",
                std::format("{}, cinfo back: {} bodies, {} motions, gravity {:.2f}, simulation {}",
                    made,
                    back->bodyBufferCapacity,
                    back->motionBufferCapacity,
                    back->gravity.z,
                    std::to_underlying(back->simulationType.get())));
            std::destroy_at(back);
            // a body on a shape of the probe's own: the world holds the shape while the body is in it
            auto* sphere = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f, 0.0f }, 0.1f);
            RE::hknpMotionId motionId{};
            const auto body = sphere ? addSphere(world, *sphere, motionId) : RE::hknpBodyId{ NO_BODY };
            const auto shapeWith = sphere ? sphere->GetReferenceCount() : 0;
            own.destroy();
            const auto referencesAfter = persistent->GetReferenceCount();
            const auto shapeAfter = sphere ? sphere->GetReferenceCount() : 0;
            ctx.note("allocator references", counted ? std::format("{} -> {} -> {}", referencesBefore, referencesWith, referencesAfter) : "not counted (a static object)");
            ctx.note("shape references", std::format("body {:X}: {} in the world, {} after the destructor", body.value, shapeWith, shapeAfter));
            if (sphere) {
                sphere->RemoveReference();
            }
            if (made != "hknpWorld") {
                return Step::fail("the constructor made a " + made);
            }
            if (!sameCinfo) {
                return Step::fail("GetCinfo gives another cinfo than the world was made from");
            }
            if (counted && (referencesWith != referencesBefore + 1 || referencesAfter != referencesBefore)) {
                return Step::fail("the constructor doesn't take, or the destructor doesn't give back, the allocator's reference");
            }
            if (body.value != NO_BODY && shapeWith > 1 && shapeAfter != 1) {
                return Step::fail("the destructor keeps the body's shape");
            }
            return Step::pass();
        }

        // ---- R13/load-own-world-step (Crashy): hknpWorld::StepCollide on the world of the probe's own

        Step ownWorldStepStep(Context& ctx)
        {
            // hknpWorld::stepSolve(hknpSolverData*&, hkTaskQueue*): OG 1098623 / NG 2255677 by IDMatch (1.0 / 0.83), VR 0x1543B20
            using Solve = void (*)(RE::hknpWorld*, void*&, void*);
            static const REL::Relocation<Solve> solve{ REL::RelocationID(1098623, 2255677) };
            auto* local = stepAllocator();
            if (!local || !persistentAllocator()) {
                return Step::fail("the game has no stream allocators");
            }
            OwnWorld own;
            if (const auto error = own.make(); !error.empty()) {
                own.destroy();
                return Step::fail(error);
            }
            auto& world = *own.world;
            auto* sphere = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f, 0.0f }, 0.1f);
            RE::hknpMotionId motionId{};
            const auto body = sphere ? addSphere(world, *sphere, motionId) : RE::hknpBodyId{ NO_BODY };
            if (body.value == NO_BODY) {
                own.destroy();
                return Step::fail("no body in the world of the probe's own");
            }
            const auto& motion = world.motionManager.motions[static_cast<std::int32_t>(motionId.value)];
            const float zBefore = motion.position.z;
            const StepInput mine{ .deltaTime = 1.0f / 60.0f, .stepLocalStreamAllocator = local, .numCpuThreads = 1, .unk14 = 0, .pad18 = 0 };
            RE::hknpStepInput input;
            std::memcpy(&input, &mine, sizeof(input));
            void* solverData = nullptr;
            // single-threaded and with no task queue, as hkbnpPhysicsInterface::step calls it
            world.StepCollide(input, nullptr, solverData);
            const auto data = className(solverData);
            if (solverData) {
                solve(&world, solverData, nullptr);
            }
            const float velocity = motion.linearVelocity.z;
            const float zAfter = motion.position.z;
            ctx.note("step", std::format("solver data {}, body z {:.4f} -> {:.4f}, velocity z {:.4f}", data, zBefore, zAfter, velocity));
            own.destroy();
            if (sphere) {
                sphere->RemoveReference();
            }
            if (data != "hknpSingleThreadedSolverData") {
                return Step::fail("StepCollide hands back a " + data + ", not a single-threaded world's solver data");
            }
            // one step of 1/60 s under -9.81: the velocity is about -0.16
            return velocity < -0.05f && velocity > -1.0f ? Step::pass() : Step::fail("the body didn't fall in the step");
        }

        // ---- R13/load-change-world (byName): bhkPhysicsSystem::ChangeWorld between two interiors' worlds

        struct Changing
        {
            std::uint32_t phase = 0;
            std::uint32_t mark = 0;
            RE::TESObjectCELL* startCell = nullptr;
            RE::ObjectRefHandle handle;
            std::string outcome;
            bool failed = false;
        };

        bool loading()
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && ui->GetMenuOpen("LoadingMenu");
        }

        /**
         * The stimpak's physics system once its body is in a_world, or nullptr while it waits.
         */
        RE::bhkPhysicsSystem* placedSystem(Changing& a_state, RE::bhkWorld& a_world, RE::hknpBodyId& a_body)
        {
            const auto reference = a_state.handle ? a_state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* root = reference ? reference->Get3D() : nullptr;
            auto* collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
            a_body = collision ? collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            auto* system = collision ? collision->GetPhysicsSystem() : nullptr;
            return system && a_body.value != NO_BODY && a_world.IsBodyAdded(a_body) ? system : nullptr;
        }

        /**
         * Puts the system's new instance into the simulation and says whether its first body is added. ChangeWorld makes
         * the bodies without adding them (the hknpPhysicsSystem constructor's createBody gets kDoNotAddBody, VR 0x1565253;
         * bhkNPCollisionObject::AddToWorld, VR 0x1E07BE0, adds them after it): AddToWorld (tested) queues them with the
         * world's addition mode, next step, and CommitAddBodies (tested) adds them now, as the buffered world isn't stepped.
         */
        bool addInstance(Context& ctx, const char* a_key, RE::bhkPhysicsSystem& a_system, RE::bhkWorld& a_world)
        {
            RE::hknpBodyId body{ NO_BODY };
            a_system.GetBodyId(&body, 0);
            const bool madeAdded = body.value != NO_BODY && a_world.IsBodyAdded(body);
            const bool queued = a_system.AddToWorld();
            if (auto* havok = RE::hknpBSWorld::FromBhkWorld(&a_world)) {
                const RE::hknpBSWorld::WriteLock lock{ *havok };
                RE::hknpWorld& base = *havok;
                base.CommitAddBodies();
            }
            const bool added = body.value != NO_BODY && a_world.IsBodyAdded(body);
            ctx.note(a_key, std::format("body {:X}: added {} after ChangeWorld, AddToWorld {}, added {} after the commit", body.value, madeAdded, queued, added));
            return added;
        }

        /**
         * The three calls: into the same world (nothing to do), into the start cell's buffered world, and back. After each
         * change the instance's world is the target (GetBhkWorld, HasInstanceInWorld), and its bodies go in by AddToWorld.
         */
        std::optional<std::string> changeWorlds(Context& ctx, RE::bhkPhysicsSystem& a_system, RE::bhkWorld& a_here, RE::bhkWorld& a_there, const RE::NiPoint3& a_where)
        {
            if (className(&a_system) != "bhkPhysicsSystem") {
                return "the stimpak's system is a " + className(&a_system);
            }
            RE::hkTransformf transform;
            transform.SetIdentity();
            const auto at = RE::NI_TO_HK<RE::hkVector4f>(a_where);
            transform.translation = RE::NiPoint4(at.x, at.y, at.z, 1.0f);
            const auto* before = a_system.GetInstance();
            if (a_system.ChangeWorld(a_here, transform) || a_system.GetInstance() != before) {
                return "ChangeWorld into the world it is in changes it";
            }
            if (!a_system.ChangeWorld(a_there, transform)) {
                return "ChangeWorld into the other world says it didn't";
            }
            const bool thereWorld = a_system.GetBhkWorld() == &a_there;
            const bool thereInstance = a_system.HasInstanceInWorld(a_there) && !a_system.HasInstanceInWorld(a_here);
            const bool thereAdded = addInstance(ctx, "there", a_system, a_there);
            const bool back = a_system.ChangeWorld(a_here, transform);
            const bool hereWorld = a_system.GetBhkWorld() == &a_here;
            const bool hereInstance = a_system.HasInstanceInWorld(a_here) && !a_system.HasInstanceInWorld(a_there);
            const bool hereAdded = back && addInstance(ctx, "back", a_system, a_here);
            ctx.note("instance", std::format("there: world {} instance {}; back: {} world {} instance {}", thereWorld, thereInstance, back, hereWorld, hereInstance));
            if (!thereWorld || !thereInstance) {
                return "after ChangeWorld the system's instance isn't in the other world";
            }
            if (!thereAdded) {
                return "the instance ChangeWorld made in the other world doesn't take its bodies by AddToWorld";
            }
            if (!back || !hereWorld || !hereInstance) {
                return "ChangeWorld back doesn't put the instance in the cell's world again";
            }
            return hereAdded ? std::nullopt : std::optional<std::string>("the instance ChangeWorld made back in the cell's world doesn't take its bodies by AddToWorld");
        }

        Step changeWorldStep(Context& ctx)
        {
            auto& state = ctx.state<Changing>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player ? player->GetParentCell() : nullptr;
            auto& ctor = re::installWatch(hknpWorld_1());
            switch (state.phase) {
            case 0:
                if (!cell || !cell->IsInterior() || !cell->GetbhkWorld()) {
                    return Step::skip("needs an interior cell with a physics world to start from (qasmoke)");
                }
                state.startCell = cell;
                ctor.clear();
                // an interior the session hasn't loaded yet: Load3D -> InitHavok -> CreateWorld makes its world
                RE::Console::ExecuteCommand("coc Vault81Entry");
                state.phase = 1;
                return Step::next();
            case 1:
                if (ctx.frame() > 3000) {
                    return Step::fail("coc Vault81Entry didn't arrive");
                }
                if (loading() || cell == state.startCell || !cell || !cell->GetbhkWorld()) {
                    return Step::next();
                }
                state.mark = ctx.frame();
                state.phase = 2;
                return Step::next();
            case 2: {
                if (ctx.frame() < state.mark + 120) {
                    return Step::next();
                }
                // the world the engine made for the new cell, when it made one this session
                const auto* here = RE::hknpBSWorld::FromBhkWorld(cell->GetbhkWorld());
                const auto calls = ctor.recent();
                const bool ours = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                    return a_call.args[0] == reinterpret_cast<std::uint64_t>(here);
                });
                ctx.note("hknpWorld constructor in the coc", std::format("{} calls, the new cell's world among them: {}", ctor.calls(), ours));
                if (ctor.calls() && !ours) {
                    state.outcome = "the worlds the constructor made in the coc aren't the new cell's";
                    state.failed = true;
                }
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 120.0f;
                position.y += std::cos(player->data.angle.z) * 120.0f;
                position.z += 60.0f;
                state.handle = object ? f4cf::game::placeInWorld(*object, position, 0.0f) : RE::ObjectRefHandle{};
                if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(reference->GetFormID());
                }
                state.mark = ctx.frame();
                state.phase = 3;
                return Step::next();
            }
            case 3: {
                auto* here = cell ? cell->GetbhkWorld() : nullptr;
                RE::hknpBodyId body{ NO_BODY };
                auto* system = here ? placedSystem(state, *here, body) : nullptr;
                if (!system) {
                    if (ctx.frame() > state.mark + 300) {
                        state.outcome = "the stimpak got no body in the cell's world";
                        state.failed = true;
                        state.phase = 4;
                    }
                    return Step::next();
                }
                auto* there = state.startCell->GetbhkWorld();
                if (!there || there == here) {
                    state.outcome = "the start cell keeps no world of its own once left";
                    state.phase = 4;
                    return Step::next();
                }
                const auto reference = state.handle.get();
                if (const auto why = changeWorlds(ctx, *system, *here, *there, reference->data.location)) {
                    state.outcome = *why;
                    state.failed = true;
                }
                state.phase = 4;
                return Step::next();
            }
            case 4:
                if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                state.handle = {};
                RE::Console::ExecuteCommand("coc qasmoke");
                state.mark = ctx.frame();
                state.phase = 5;
                return Step::next();
            default:
                if (ctx.frame() < state.mark + 60 || loading() || cell == nullptr || cell->GetbhkWorld() == nullptr) {
                    return ctx.frame() < state.mark + 3000 ? Step::next() : Step::fail("coc qasmoke didn't arrive");
                }
                if (state.failed) {
                    return Step::fail(state.outcome);
                }
                return state.outcome.empty() ? Step::pass() : Step::skip(state.outcome);
            }
        }

        // ---- R13/load-constraint-cinfo: GetConstraintCinfo on a hanging chain's (or a swing's) physics system

        /**
         * Vanilla meshes whose physics system has constraints, with the constraint class their Havok data names (read
         * off Fallout4 - Meshes.ba2).
         */
        struct Constrained
        {
            std::string_view model;
            std::string_view constraint;
        };

        constexpr std::array<Constrained, 8> CONSTRAINED{ {
            { "SetDressing\\Park\\ChainHanging01.nif", "hkpRagdollConstraintData" },
            { "SetDressing\\Park\\ChainHanging02.nif", "hkpRagdollConstraintData" },
            { "SetDressing\\Park\\ChainHanging03.nif", "hkpRagdollConstraintData" },
            { "SetDressing\\LightFixtures\\FlourescentLightThinHanging01.nif", "hkpRagdollConstraintData" },
            { "SetDressing\\Park\\SwingSet01.nif", "hkpLimitedHingeConstraintData" },
            { "SetDressing\\Park\\SwingSet02.nif", "hkpLimitedHingeConstraintData" },
            { "SetDressing\\TreeSwing01.nif", "hkpLimitedHingeConstraintData" },
            { "SetDressing\\TreeSwing02.nif", "hkpLimitedHingeConstraintData" },
        } };

        bool endsWithNoCase(std::string_view a_text, std::string_view a_tail)
        {
            return a_text.size() >= a_tail.size() && _strnicmp(a_text.data() + (a_text.size() - a_tail.size()), a_tail.data(), a_tail.size()) == 0;
        }

        template <class T>
        RE::TESBoundObject* findByModel(std::string_view a_model)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                const RE::TESModel* model = form;
                const char* path = model ? model->GetModel() : nullptr;
                if (path && endsWithNoCase(path, a_model)) {
                    return form;
                }
            }
            return nullptr;
        }

        /**
         * The first base form, of the kinds that carry a model, whose model is a_model.
         */
        RE::TESBoundObject* baseWithModel(std::string_view a_model)
        {
            if (auto* form = findByModel<RE::BGSMovableStatic>(a_model)) {
                return form;
            }
            if (auto* form = findByModel<RE::TESObjectSTAT>(a_model)) {
                return form;
            }
            if (auto* form = findByModel<RE::TESObjectMISC>(a_model)) {
                return form;
            }
            return findByModel<RE::TESObjectACTI>(a_model);
        }

        struct Chain
        {
            std::size_t candidate = 0;
            std::uint32_t mark = 0;
            RE::ObjectRefHandle handle;
            std::string tried;
        };

        void removePlaced(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        /**
         * Each constraint template of a_system against what the mesh's data names: its constraint data's class, and two
         * different bodies of the system.
         */
        std::optional<std::string> checkConstraints(Context& ctx, RE::bhkPhysicsSystem& a_system, std::string_view a_class)
        {
            const auto& data = *a_system.data;
            const auto count = a_system.GetNumConstraintCinfo();
            const auto bodies = static_cast<std::int32_t>(data.bodyCinfos.size());
            std::string classes;
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto* desc = a_system.GetConstraintCinfo(i);
                if (!desc) {
                    return std::format("no template for constraint {}", i);
                }
                const auto name = className(desc->constraintData);
                classes += (classes.empty() ? "" : " ") + name;
                if (name != a_class) {
                    return std::format("constraint {} is a {}, the mesh names {}", i, name, a_class);
                }
                if (desc->bodyIndexA < 0 || desc->bodyIndexB < 0 || desc->bodyIndexA >= bodies || desc->bodyIndexB >= bodies || desc->bodyIndexA == desc->bodyIndexB) {
                    return std::format("constraint {} joins bodies {} and {} of {}", i, desc->bodyIndexA, desc->bodyIndexB, bodies);
                }
            }
            ctx.note("constraints", std::format("{} of {} bodies: {}", count, bodies, classes));
            return std::nullopt;
        }

        Step constraintStep(Context& ctx)
        {
            auto& state = ctx.state<Chain>();
            if (ctx.step() == 0 || !state.handle) {
                while (state.candidate < CONSTRAINED.size()) {
                    auto* base = baseWithModel(CONSTRAINED[state.candidate].model);
                    if (base) {
                        const auto* player = RE::PlayerCharacter::GetSingleton();
                        auto position = player->data.location;
                        position.x += std::sin(player->data.angle.z) * 300.0f;
                        position.y += std::cos(player->data.angle.z) * 300.0f;
                        state.handle = f4cf::game::placeInWorld(*base, position, 0.0f);
                        if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                            ctx.ownRef(reference->GetFormID());
                            state.tried += std::format("{:08X} ", base->GetFormID());
                            state.mark = ctx.frame();
                            return Step::next();
                        }
                    }
                    ++state.candidate;
                }
                ctx.note("tried", state.tried);
                return Step::fail("no base form with a constrained mesh could be placed");
            }
            const auto reference = state.handle.get();
            auto* root = reference ? reference->Get3D() : nullptr;
            auto* collision = root ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
            auto* system = collision ? collision->GetPhysicsSystem() : nullptr;
            if (!system || !system->data) {
                if (ctx.frame() < state.mark + 240) {
                    return Step::next();
                }
                // this one has no physics system loaded: the next mesh
                removePlaced(ctx, state.handle);
                ++state.candidate;
                return Step::next();
            }
            ctx.note("mesh", std::string(CONSTRAINED[state.candidate].model));
            if (className(system) != "bhkPhysicsSystem" || system->GetNumConstraintCinfo() == 0) {
                ctx.note("skipped " + std::string(CONSTRAINED[state.candidate].model), std::format("{}, {} constraints", className(system), system->GetNumConstraintCinfo()));
                removePlaced(ctx, state.handle);
                ++state.candidate;
                return Step::next();
            }
            const auto why = checkConstraints(ctx, *system, CONSTRAINED[state.candidate].constraint);
            removePlaced(ctx, state.handle);
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- R13/load-defer-activation: DeferActivationForPendingBody on bodies waiting to be added

        /**
         * Its start, for the engine's own call from a setter: OG 565322 / NG 2277696, prologues read off the exes.
         */
        re::WatchSpec deferSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(565322, 2277696) };
            return { .binding = "hknpBSWorld::DeferActivationForPendingBody", .function = at.address(), .prologues = { "48895C2420", "8954241053", "8954241053", "48895C2420" } };
        }

        /**
         * The watch's calls on the probe's bodies, counted as they come by its after-check: the ring keeps only the last
         * KEPT calls, and the engine's own setters on the cell's bodies push the probe's out of it.
         */
        struct DeferSeen
        {
            std::atomic<std::uint64_t> world{ 0 };
            std::atomic<std::uint32_t> a{ NO_BODY };
            std::atomic<std::uint32_t> b{ NO_BODY };
            std::atomic<std::uint32_t> onA{ 0 };
            std::atomic<std::uint32_t> onB{ 0 };
            std::atomic<std::uint32_t> bThread{ 0 };
        };

        DeferSeen& deferSeen()
        {
            static DeferSeen seen;
            return seen;
        }

        void watchDeferCalls(const re::WatchCall& a_call)
        {
            auto& seen = deferSeen();
            if (a_call.args[0] != seen.world.load()) {
                return;
            }
            const auto body = static_cast<std::uint32_t>(a_call.args[1]);
            if (body == seen.a.load()) {
                ++seen.onA;
            } else if (body == seen.b.load()) {
                ++seen.onB;
                seen.bThread = a_call.thread;
            }
        }

        struct Pending
        {
            RE::hkRefPtr<RE::hknpSphereShape> shape;
            std::array<RE::hknpBodyId, 3> ids{ RE::hknpBodyId{ NO_BODY }, RE::hknpBodyId{ NO_BODY }, RE::hknpBodyId{ NO_BODY } };
            std::uint32_t addedAt = 0;
            std::uint32_t doneAt = 0;
            std::string outcome;
            bool failed = false;
            bool skipped = false;
        };

        /**
         * Three non-colliding spheres 4 m above the player, each added with the next step and deactivated (addition flag
         * 1): A is woken by the binding, B by the engine's own setter (a non-zero velocity), C is the control. Gives what
         * went wrong.
         */
        std::string makePending(Context& ctx, RE::hknpBSWorld& a_havok, Pending& a_state)
        {
            using Mode = RE::hknpWorld::AdditionMode;
            RE::hknpWorld& base = a_havok;
            const RE::hknpBSWorld::WriteLock lock{ a_havok };
            const auto& player = RE::PlayerCharacter::GetSingleton()->data.location;
            RE::CFilter filter;
            filter.SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
            filter.SetNoCollision(true);
            std::string flags;
            for (std::size_t i = 0; i < a_state.ids.size(); ++i) {
                auto place = RE::NI_TO_HK<RE::hkVector4f>(player + RE::NiPoint3(static_cast<float>(i) * 50.0f, 0.0f, 400.0f));
                place.w = 0.0f;
                RE::hknpMotionCinfo motionInfo;
                motionInfo.inverseMass = 1.0f;
                motionInfo.centerOfMassWorld = place;
                const auto motionId = base.CreateMotion(motionInfo);
                RE::hknpBodyCinfo bodyInfo;
                bodyInfo.shape = a_state.shape.get();
                bodyInfo.motionId = motionId;
                bodyInfo.collisionFilterInfo = filter.filter;
                bodyInfo.position = place;
                bodyInfo.userData = 0;
                const auto id = base.CreateBody(bodyInfo, std::to_underlying(Mode::kDoNotAddBody));
                if (id.value == NO_BODY) {
                    return "CreateBody makes none";
                }
                a_state.ids[i] = id;
                base.AddBodies(&a_state.ids[i], 1, Mode::kAddBodyInNextStep, 1);
                const auto& body = a_havok.GetBody(id);
                flags += std::format("{:X}/{:X} ", body.flags, body.broadPhaseId);
                if ((body.flags & PENDING_ADD) == 0 || body.broadPhaseId != NO_BROAD_PHASE) {
                    return std::format("body {} isn't waiting to be added: flags {:X}, broad phase {:X}", i, body.flags, body.broadPhaseId);
                }
            }
            ctx.note("pending bodies (flags/broad phase)", flags);
            auto& seen = deferSeen();
            seen.world = reinterpret_cast<std::uint64_t>(&a_havok);
            seen.a = a_state.ids[0].value;
            seen.b = a_state.ids[1].value;
            seen.onA = 0;
            seen.onB = 0;
            seen.bThread = 0;
            a_havok.DeferActivationForPendingBody(a_state.ids[0]);
            // the setter defers an activation only for a velocity off zero (VR 0x1DF57FC: |v| <= FLT_EPSILON on x, y and z
            // skips the call; AE 2277671 the same): a slow rise, which the non-colliding body may make
            a_havok.SetBodyLinearVelocity(a_state.ids[1], { 0.0f, 0.0f, 0.1f, 0.0f });
            return {};
        }

        void destroyPending(RE::hknpBSWorld& a_havok, Pending& a_state)
        {
            const RE::hknpBSWorld::WriteLock lock{ a_havok };
            RE::hknpWorld& base = a_havok;
            for (auto& id : a_state.ids) {
                if (id.value != NO_BODY) {
                    base.DestroyBodies(&id, 1);
                    id = RE::hknpBodyId{ NO_BODY };
                }
            }
        }

        Step deferStep(Context& ctx)
        {
            auto& state = ctx.state<Pending>();
            auto* havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            const auto spec = deferSpec();
            auto& watch = re::installWatch(spec);
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            if (ctx.step() == 0) {
                if (!havok->deactivationEnabled) {
                    return Step::skip("the cell's world has deactivation off: a control body can't stay asleep");
                }
                auto* shape = RE::hknpSphereShape::CreateSphereShape({ 0.0f, 0.0f, 0.0f, 0.0f }, 0.1f);
                if (!shape) {
                    return Step::fail("no shape");
                }
                state.shape = RE::hkRefPtr<RE::hknpSphereShape>{ shape };
                shape->RemoveReference();
                watch.clear();
                watch.setAfter(watchDeferCalls);
                if (auto error = makePending(ctx, *havok, state); !error.empty()) {
                    destroyPending(*havok, state);
                    return Step::fail(error);
                }
                return Step::next();
            }
            if (state.doneAt) {
                // the shape outlives its bodies by some frames, as Havok frees those later
                if (ctx.frame() < state.doneAt + 30) {
                    return Step::next();
                }
                if (state.skipped) {
                    return Step::skip(state.outcome);
                }
                return state.failed ? Step::fail(state.outcome) : Step::pass();
            }
            std::array<bool, 3> added{};
            std::array<bool, 3> active{};
            {
                const RE::hknpBSWorld::ReadLock lock{ *havok };
                for (std::size_t i = 0; i < state.ids.size(); ++i) {
                    const auto& body = havok->GetBody(state.ids[i]);
                    added[i] = body.broadPhaseId != NO_BROAD_PHASE;
                    active[i] = isActive(body);
                }
            }
            if (!std::ranges::all_of(added, std::identity{})) {
                if (ctx.frame() > 120) {
                    state.outcome = "the pending bodies weren't added within 120 frames";
                    state.failed = true;
                    destroyPending(*havok, state);
                    state.doneAt = ctx.frame();
                }
                return Step::next();
            }
            if (!state.addedAt) {
                state.addedAt = ctx.frame();
                ctx.note("added", std::format("at frame {}: active A {} B {} C {}", ctx.frame(), active[0], active[1], active[2]));
                // an added body: the binding does nothing (VR 0x1DF6151), so the control stays asleep
                havok->DeferActivationForPendingBody(state.ids[2]);
                return Step::next();
            }
            if (ctx.frame() < state.addedAt + 3) {
                return Step::next();
            }
            // the engine's own call, from SetBodyLinearVelocity on body B, on this (the game) thread
            const auto& seen = deferSeen();
            const bool engine = seen.onB > 0;
            ctx.note("watch",
                watch.written() ? std::format("{} calls; on A {}, on B {}{}",
                                      watch.calls(),
                                      seen.onA.load(),
                                      seen.onB.load(),
                                      engine ? std::format(" (thread {}, the game thread's {})", seen.bThread.load(), GetCurrentThreadId()) : "")
                                : "no hook: " + watch.failure());
            ctx.note("after", std::format("active A {} B {} C {}", active[0], active[1], active[2]));
            if (active[2]) {
                state.outcome = "the control body was added awake: the contrast doesn't hold in this world";
                state.skipped = true;
            } else if (!active[0]) {
                state.outcome = "DeferActivationForPendingBody didn't wake the body once it was added";
                state.failed = true;
            } else if (watch.written() && !engine) {
                state.outcome = active[1] ? "body B woke, but the watch saw no DeferActivationForPendingBody call on it from the setter"
                                          : "the setter's deferred activation didn't reach the binding";
                state.failed = true;
            } else if (!active[1]) {
                state.outcome = "the setter's deferred activation reached the binding but didn't wake its body";
                state.failed = true;
            }
            destroyPending(*havok, state);
            state.doneAt = ctx.frame();
            return Step::next();
        }

        // ---- R13/load-scaled-shape: SetScaledConvexShapeScale on a scaled box of the probe's own

        struct Scaled
        {
            RE::hkRefPtr<RE::hknpConvexShape> box;
            RE::hknpScaledConvexShape* scaled = nullptr;
            RE::hknpBodyId id{ NO_BODY };
            std::uint32_t doneAt = 0;
            std::string outcome;
        };

        RE::hkVector4f halfExtents(const RE::hknpShape& a_shape)
        {
            RE::hkTransformf identity;
            identity.SetIdentity();
            RE::hkAabb aabb{};
            a_shape.CalcAabb(identity, aabb);
            return { (aabb.max.x - aabb.min.x) * 0.5f, (aabb.max.y - aabb.min.y) * 0.5f, (aabb.max.z - aabb.min.z) * 0.5f, 0.0f };
        }

        /**
         * A 1 m box, an hknpScaledConvexShape on it by the engine's constructor (OG 1491434 / NG 2257709 by IDMatch,
         * VR 0x1763360; MiddleHighProcessData's pose-bounds shape is one), a body on it in the cell's world, then the
         * scale (2, 3, 4) by the binding. Gives what went wrong.
         */
        std::string rescale(Context& ctx, RE::hknpBSWorld& a_havok, Scaled& a_state)
        {
            using Ctor = RE::hknpScaledConvexShape* (*)(void*, const RE::hknpConvexShape*, const RE::hkVector4f&, RE::hknpShape::ScaleMode);
            static const REL::Relocation<Ctor> ctor{ REL::RelocationID(1491434, 2257709) };
            auto* box = RE::hknpConvexShape::CreateFromHalfExtents({ 0.5f, 0.5f, 0.5f, 0.0f }, 0.0f);
            if (!box) {
                return "no box";
            }
            a_state.box = RE::hkRefPtr<RE::hknpConvexShape>{ box };
            box->RemoveReference();
            auto* memory = RE::hkMemoryRouter::GetInstance().heap->BlockAlloc(sizeof(RE::hknpScaledConvexShape));
            if (!memory) {
                return "no memory from the Havok heap";
            }
            std::memset(memory, 0, sizeof(RE::hknpScaledConvexShape));
            const RE::hkVector4f unit{ 1.0f, 1.0f, 1.0f, 0.0f };
            a_state.scaled = ctor(memory, box, unit, RE::hknpShape::ScaleMode::kVertices);
            const auto made = className(a_state.scaled);
            const auto before = halfExtents(*a_state.scaled);
            {
                const RE::hknpBSWorld::WriteLock lock{ a_havok };
                RE::hknpWorld& base = a_havok;
                RE::CFilter filter;
                filter.SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
                filter.SetNoCollision(true);
                auto place = RE::NI_TO_HK<RE::hkVector4f>(RE::PlayerCharacter::GetSingleton()->data.location + RE::NiPoint3(0.0f, 0.0f, 400.0f));
                place.w = 0.0f;
                RE::hknpBodyCinfo bodyInfo;
                bodyInfo.shape = a_state.scaled;
                // a static body: motion 0, the world's static motion. The cinfo constructor's 0x7FFFFFFF isn't "none":
                // createBody (VR 0x154409F, OG/AE the same) takes the static path only for 0 and hands any other ID to
                // addBodyToMotion, which indexes the motion array with it
                bodyInfo.motionId.value = 0;
                bodyInfo.collisionFilterInfo = filter.filter;
                bodyInfo.position = place;
                bodyInfo.userData = 0;
                // nothing moves a static body while the probe looks
                a_state.id = base.CreateBody(bodyInfo, std::to_underlying(RE::hknpWorld::AdditionMode::kAddBodyNow));
                if (a_state.id.value == NO_BODY) {
                    return "CreateBody makes none";
                }
                // the main thread's path: the shape changes at once (the physics threads' path queues the change)
                a_havok.SetScaledConvexShapeScale(a_state.id, a_state.scaled, { 2.0f, 3.0f, 4.0f, 0.0f }, RE::hknpShape::ScaleMode::kVertices);
            }
            const auto after = halfExtents(*a_state.scaled);
            ctx.note("scaled shape", std::format("{}: half extents {:.3f} {:.3f} {:.3f} -> {:.3f} {:.3f} {:.3f}", made, before.x, before.y, before.z, after.x, after.y, after.z));
            if (made != "hknpScaledConvexShape") {
                return "the engine's constructor made a " + made;
            }
            if (!isNear(before.x, 0.5f, 0.02f) || !isNear(before.z, 0.5f, 0.02f)) {
                return "the box at scale 1 isn't 1 m";
            }
            return isNear(after.x, 1.0f, 0.02f) && isNear(after.y, 1.5f, 0.02f) && isNear(after.z, 2.0f, 0.02f) ? ""
                                                                                                                : "the shape's own AABB doesn't have the scale the binding gave";
        }

        Step scaledStep(Context& ctx)
        {
            auto& state = ctx.state<Scaled>();
            auto* havok = RE::hknpBSWorld::FromBhkWorld(playerWorld());
            if (!havok) {
                return Step::fail("the cell has no Havok world");
            }
            if (ctx.step() == 0) {
                state.outcome = rescale(ctx, *havok, state);
                if (state.id.value != NO_BODY) {
                    const RE::hknpBSWorld::WriteLock lock{ *havok };
                    RE::hknpWorld& base = *havok;
                    base.DestroyBodies(&state.id, 1);
                    state.id = RE::hknpBodyId{ NO_BODY };
                }
                state.doneAt = ctx.frame();
                return Step::next();
            }
            // the world lets go of the shape some frames after its body is gone
            if (ctx.frame() < state.doneAt + 30) {
                return Step::next();
            }
            if (state.scaled) {
                ctx.note("scaled shape references", std::to_string(state.scaled->GetReferenceCount()));
                state.scaled->RemoveReference();
                state.scaled = nullptr;
            }
            state.box = {};
            return state.outcome.empty() ? Step::pass() : Step::fail(state.outcome);
        }
    }

    REBENCH_PROBE("R13", "load-own-world", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "hknpWorld's constructor and destructor on a world of the probe's own, made as bhkWorld::Init makes one: an hknpWorld by RTTI, GetCinfo gives back "
                           "its cinfo, the destructor gives back the allocator's reference and the body's shape" },
        ownWorldStep);

    REBENCH_PROBE("R13", "load-own-world-step", Safety::Crashy,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "CRASHY: hknpWorld::StepCollide on a single-threaded world of the probe's own with no task queue, then stepSolve: a single-threaded "
                           "solver data comes back and a body falls" },
        ownWorldStepStep);

    REBENCH_PROBE("R13", "load-change-world", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 7000,
            .byName = true,
            .description = "LEAVES THE CELL: coc Vault81Entry from an interior, coc qasmoke after: bhkPhysicsSystem::ChangeWorld moves a stimpak's system "
                           "into the buffered start cell's world and back, as GetBhkWorld and HasInstanceInWorld say, its bodies made there and added "
                           "by AddToWorld and a commit (IsBodyAdded); the coc's hknpWorld constructor "
                           "makes the new cell's world" },
        changeWorldStep);

    REBENCH_PROBE("R13", "load-constraint-cinfo", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "bhkPhysicsSystem::GetConstraintCinfo on a placed hanging chain's (or swing's) system: each template's constraint data is the "
                           "class the mesh's Havok data names, between two of its bodies" },
        constraintStep);

    REBENCH_PROBE("R13", "load-defer-activation", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "hknpBSWorld::DeferActivationForPendingBody: a body added deactivated with the next step wakes once added, as does one a "
                           "setter hands it (watched), while a control sleeps on; on an added body it does nothing" },
        deferStep);

    REBENCH_PROBE("R13", "load-scaled-shape", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .byName = true,
            .description = "hknpBSWorld::SetScaledConvexShapeScale on the main thread: a scaled box of the probe's own, on a body in the cell's world, "
                           "takes the scale (2, 3, 4), as the shape's own CalcAabb reads it" },
        scaledStep);
}
