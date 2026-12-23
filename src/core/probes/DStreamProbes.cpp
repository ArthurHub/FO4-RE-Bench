// The D markers of streams, saves and files: NiStream's link-ID and string helpers inside the probe's own NiStream
// load and save of a vanilla model; the script VM's save string table and bound-info reader while the probe writes and
// loads its own save; ControlMap::SaveRemappings into a file name of the probe's; NiTexture::Create on streams of the
// probe's own, and (Crashy) the path overload through the engine's own wrapper.

#include <d3d11.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

#include "core/game/PlayerNodes.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"

namespace re_bench::probe::d_stream
{
    namespace
    {
        using namespace d_common;
        using namespace d_watch;

        /**
         * Every name under a_object (nodes and geometry), the strings the model's SaveBinary can write.
         */
        void collectNames(RE::NiAVObject* a_object, std::set<std::string>& a_names)
        {
            if (!a_object) {
                return;
            }
            a_names.insert(a_object->name.c_str());
            if (auto* node = a_object->IsNode()) {
                for (auto& child : node->children) {
                    collectNames(child.get(), a_names);
                }
            }
        }

        /**
         * A stream's first top object.
         */
        RE::NiAVObject* firstTop(RE::NiStream& a_stream)
        {
            const auto& tops = a_stream.topObjects;
            return tops.used_size() && tops.data() ? static_cast<RE::NiAVObject*>(tops[0].get()) : nullptr;
        }

        // the strings the string watches saw, copied while the call ran (the BSFixedString may be a temporary)
        std::mutex g_stringsLock;
        std::vector<std::string> g_loaded;
        std::vector<std::string> g_saved;

        void keepString(std::vector<std::string>& a_into, const std::uint64_t a_string)
        {
            const auto* text = reinterpret_cast<const RE::BSFixedString*>(a_string);
            const std::scoped_lock lock(g_stringsLock);
            a_into.emplace_back(text ? text->c_str() : "");
        }

        /**
         * Where a saved NIF's objects start, past its BSStreamHeader's four length-prefixed strings (author, process
         * script, export script, max file path), with those strings; null when the bytes are too short for that.
         */
        std::optional<std::pair<std::size_t, std::vector<std::string>>> nifBody(const char* a_bytes, const std::size_t a_size)
        {
            const auto* line = static_cast<const char*>(std::memchr(a_bytes, '\n', a_size));
            // past the line: version, endian byte, user version, object count, then the BS version
            auto at = line ? static_cast<std::size_t>(line - a_bytes) + 1 + 13 + 4 : a_size;
            std::vector<std::string> strings;
            for (int i = 0; i < 4 && at < a_size; ++i) {
                const auto length = static_cast<std::uint8_t>(a_bytes[at]);
                if (at + 1 + length > a_size) {
                    return std::nullopt;
                }
                const std::string_view text{ a_bytes + at + 1, length };
                strings.emplace_back(text.substr(0, text.find('\0')));
                at += 1 + length;
            }
            if (strings.size() != 4) {
                return std::nullopt;
            }
            return std::make_pair(at, std::move(strings));
        }

        /**
         * Save(path) and Load(path) on a file of the probe's: past the stream header's strings the file must hold the
         * bytes Save(buffer) gave for the same tree (read back by std::ifstream), and a stream that loads it must give
         * the tree's names. The header's strings carry the stream's own state (1.11.240's max file path differs): noted.
         */
        std::optional<std::string> fileRoundTrip(Context& ctx, RE::NiNode* a_tree, const char* a_buffer, const std::uint64_t a_size, const std::set<std::string>& a_names)
        {
            const auto folder = std::filesystem::current_path() / "Data" / "F4SE" / "Plugins" / "REBench-probe";
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            const auto file = folder / "stream.nif";
            std::filesystem::remove(file, error);
            const RemoveOnExit cleanup{ file };
            const auto path = file.string();

            auto* saver = RE::NiStream::Create();
            saver->InsertObject(a_tree);
            const bool saved = saver->Save(path.c_str());
            saver->Destroy();
            std::string bytes;
            if (std::ifstream in{ file, std::ios::binary }) {
                bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            }
            const auto fileBody = nifBody(bytes.data(), bytes.size());
            const auto bufferBody = nifBody(a_buffer, a_size);
            const bool same = fileBody && bufferBody && bytes.size() - fileBody->first == a_size - bufferBody->first &&
                              std::memcmp(bytes.data() + fileBody->first, a_buffer + bufferBody->first, a_size - bufferBody->first) == 0;
            const auto quoted = [](const auto& a_body) {
                std::string text;
                for (const auto& string : a_body ? a_body->second : std::vector<std::string>{}) {
                    text += std::format("'{}' ", string);
                }
                return text;
            };

            auto* loader = RE::NiStream::Create();
            const bool loaded = loader->Load(path.c_str());
            std::set<std::string> names;
            if (loaded) {
                collectNames(firstTop(*loader), names);
            }
            loader->Destroy();
            ctx.note("file round trip",
                std::format("Save(path) {}: {} bytes in the file, {} from Save(buffer), the objects the same {}; header strings: file {}, buffer {}; "
                            "Load(path) {}, names equal {}",
                    saved,
                    bytes.size(),
                    a_size,
                    same,
                    quoted(fileBody),
                    quoted(bufferBody),
                    loaded,
                    names == a_names));
            if (!saved || !same) {
                return "NiStream::Save(path) didn't write the bytes Save(buffer) gives for the same tree";
            }
            if (!loaded || names != a_names) {
                return "NiStream::Load(path) didn't give the saved tree back";
            }
            return std::nullopt;
        }

        // ---- D/nistream-helpers

        Step nistreamStep(Context& ctx)
        {
            const std::vector<re::WatchSpec> specs{ NiStream__ReadLinkID(),
                NiStream__ReadMultipleLinkIDs(),
                NiStream__ResolveLinkID(),
                NiStream__GetObjectFromLinkID(),
                NiStream__GetNumberOfLinkIDs(),
                NiStream__LoadFixedString(),
                NiStream__SaveFixedString(),
                NiStream__LoadCString(),
                NiStream__LoadCStringAsFixedString(),
                NiStream__SaveCString() };
            const auto watches = installAll(ctx, specs);
            for (auto* watch : watches) {
                watch->clear();
            }
            watches[5]->setAfter([](const re::WatchCall& a_call) {
                keepString(g_loaded, a_call.args[1]);
            });
            watches[8]->setAfter([](const re::WatchCall& a_call) {
                keepString(g_loaded, a_call.args[1]);
            });
            watches[6]->setAfter([](const re::WatchCall& a_call) {
                keepString(g_saved, a_call.args[1]);
            });
            watches[9]->setAfter([](const re::WatchCall& a_call) {
                const auto* text = reinterpret_cast<const char*>(a_call.args[1]);
                const std::scoped_lock lock(g_stringsLock);
                g_saved.emplace_back(text ? text : "");
            });
            {
                const std::scoped_lock lock(g_stringsLock);
                g_loaded.clear();
                g_saved.clear();
            }
            // save: a node tree of the probe's own (a plain NiStream doesn't load the game's BS-versioned models) into a
            // memory buffer, then loaded back by a second stream; then the same through a file (fileRoundTrip)
            RE::NiPointer<RE::NiNode> made{ RE::NiNode::Create(1) };
            RE::NiPointer<RE::NiNode> child{ RE::NiNode::Create(0) };
            made->name = "REBenchStreamRoot";
            child->name = "REBenchStreamChild";
            made->AttachChild(child.get(), true);
            std::set<std::string> names;
            collectNames(made.get(), names);
            auto* saver = RE::NiStream::Create();
            if (!saver) {
                return Step::fail("NiStream::Create made no stream");
            }
            saver->InsertObject(made.get());
            char* buffer = nullptr;
            std::uint64_t bufferSize = 0;
            const bool saved = saver->Save(buffer, bufferSize) && buffer && bufferSize;
            ctx.note("saved bytes", std::to_string(bufferSize));
            std::optional<std::string> why =
                saved ? judgeSeen(ctx, specs[6], *watches[6], argIs(0, saver, "the saving stream")) : std::optional<std::string>("the probe's NiStream didn't save its node tree");
            {
                const std::scoped_lock lock(g_stringsLock);
                ctx.note("saved strings", std::to_string(g_saved.size()));
                if (!why && std::ranges::none_of(g_saved, [&](const std::string& a_name) {
                        return names.contains(a_name);
                    })) {
                    why = "the save wrote none of the tree's names through SaveFixedString / SaveCString";
                }
            }
            ctx.note("SaveCString", std::format("{} calls", watches[9]->calls()));
            // load: the file back through a second stream
            auto* stream = RE::NiStream::Create();
            const bool loaded = saved && stream->Load(buffer, bufferSize);
            const auto self = reinterpret_cast<std::uint64_t>(stream);
            const auto onStream = [self](const re::WatchCall& a_call) -> std::optional<std::string> {
                return a_call.args[0] == self ? std::nullopt : std::optional<std::string>("called on another stream");
            };
            auto* root = loaded ? firstTop(*stream) : nullptr;
            if (!why && !root) {
                why = std::format("the probe's NiStream didn't load its saved tree back: Load {}, top objects {} used / {} set",
                    loaded,
                    stream->topObjects.used_size(),
                    stream->topObjects.size());
            }
            if (!why) {
                why = firstOf({
                    judgeSeen(ctx, specs[0], *watches[0], onStream),
                    watches[1]->calls() ? judgeSeen(ctx, specs[1], *watches[1], onStream) : std::nullopt,
                    judgeSeen(ctx,
                        specs[2],
                        *watches[2],
                        [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                            const auto* object = reinterpret_cast<const void*>(a_call.result);
                            return !object || className(object) != "?" ? onStream(a_call) : std::optional<std::string>("resolved to no Ni object");
                        }),
                    watches[3]->calls() ? judgeSeen(ctx,
                                              specs[3],
                                              *watches[3],
                                              [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                                                  const auto* object = reinterpret_cast<const void*>(a_call.result);
                                                  return !object || className(object) != "?" ? onStream(a_call) : std::optional<std::string>("gave no Ni object");
                                              })
                                        : std::nullopt,
                    watches[4]->calls() ? judgeSeen(ctx,
                                              specs[4],
                                              *watches[4],
                                              [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                                                  return static_cast<std::uint32_t>(a_call.result) < 0x10000 ? onStream(a_call)
                                                                                                             : std::optional<std::string>("an impossible link count");
                                              })
                                        : std::nullopt,
                    judgeSeen(ctx, specs[5], *watches[5], onStream),
                });
            }
            std::set<std::string> again;
            if (root) {
                collectNames(root, again);
            }
            {
                const std::scoped_lock lock(g_stringsLock);
                ctx.note("loaded strings", std::to_string(g_loaded.size()));
            }
            // the helpers a tree this small may not use: noted with their calls
            for (const auto index : { 1, 3, 4, 7, 8 }) {
                ctx.note(std::string(specs[index].binding), std::format("{} calls", watches[index]->calls()));
            }
            if (!why && again != names) {
                why = "the tree saved and loaded back has other names";
            }
            if (!why) {
                why = fileRoundTrip(ctx, made.get(), buffer, bufferSize, names);
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/save-roundtrip: AddToStringTable while the probe saves, LoadFromBoundInfoBuffer while it loads that save

        Step saveStep(Context& ctx)
        {
            enum class Phase : std::uint8_t
            {
                Saving,
                Loading,
            };

            struct State
            {
                std::string name;
                Phase phase = Phase::Saving;
                int settled = 0;
            };

            const std::vector<re::WatchSpec> specs{ BSScript__Internal__WritableStringTable__AddToStringTable(), BSScript__ObjectBindPolicy__LoadFromBoundInfoBuffer() };
            const auto watches = installAll(ctx, specs);
            auto& state = ctx.state<State>();
            auto* manager = RE::BGSSaveLoadManager::GetSingleton();
            if (ctx.step() == 0) {
                watches[0]->clear();
                watches[1]->clear();
                {
                    const std::scoped_lock lock(g_stringsLock);
                    g_saved.clear();
                }
                watches[0]->setAfter([](const re::WatchCall& a_call) {
                    keepString(g_saved, a_call.args[1]);
                });
                state.name = ctx.makeSaveName();
                RE::Console::ExecuteCommand(std::format("save \"{}\"", state.name).c_str());
                return Step::next();
            }
            if (state.phase == Phase::Saving) {
                const auto* recent = manager->mostRecentSaveGame;
                state.settled = recent && std::string_view(recent).contains(state.name) ? state.settled + 1 : 0;
                if (state.settled < 60) {
                    return ctx.frame() < 1800 ? Step::next() : Step::fail("the save wasn't written");
                }
                watches[0]->setAfter({});
                state.phase = Phase::Loading;
                state.settled = 0;
                RE::Console::ExecuteCommand(std::format("load \"{}\"", state.name).c_str());
                return Step::next();
            }
            const auto* ui = RE::UI::GetSingleton();
            const bool inWorld = f4cf::game::getPlayer() && f4cf::game::getPlayer()->GetParentCell() && !(ui && ui->GetMenuOpen("LoadingMenu"));
            state.settled = inWorld && watches[1]->calls() > 0 ? state.settled + 1 : 0;
            if (state.settled < 60) {
                return ctx.frame() < 12000 ? Step::next() : Step::fail("the save didn't load");
            }
            ctx.destroySave(state.name, [&] {
                manager->DeleteSaveFile(state.name.c_str());
            });
            // the strings: each added once; the VM's handles: each names an object with scripts bound now
            std::optional<std::string> why;
            {
                const std::scoped_lock lock(g_stringsLock);
                ctx.note("strings", std::to_string(g_saved.size()));
                if (g_saved.empty()) {
                    why = "the save added no string through AddToStringTable";
                }
            }
            if (!why) {
                why = judge(ctx, specs[0], *watches[0], [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return a_call.args[0] ? std::nullopt : std::optional<std::string>("no table");
                });
            }
            auto vm = RE::GameVM::GetSingleton()->GetVM();
            auto& policy = vm->GetObjectBindPolicy();
            if (!why) {
                why = judge(ctx, specs[1], *watches[1], argIs(0, &policy, "the VM's ObjectBindPolicy"));
            }
            return why ? Step::fail(*why) : Step::pass();
        }

        // ---- D/control-remap-file: SaveRemappings into a file name of the probe's (sControlsRemapFile)

        Step remapStep(Context& ctx)
        {
            auto* setting = RE::INISettingCollection::GetSingleton()->GetSetting("sControlsRemapFile");
            if (!setting) {
                return Step::fail("no INI setting sControlsRemapFile (SaveRemappings appends it to the My Games folder)");
            }
            // SetString keeps the pointer: the probe's name lives in static storage, and the setting gets its own back
            auto* kept = const_cast<char*>(setting->GetString().data());
            static char name[] = "REBenchProbe_ControlMap.txt";
            ctx.note("setting", kept);
            setting->SetString(name);
            RE::ControlMap::GetSingleton()->SaveRemappings();
            setting->SetString(kept);
            // the file: in the folder the user's ControlMap_Custom.txt is in (Documents\My Games\<game>)
            std::filesystem::path folder;
            if (char* home = nullptr; _dupenv_s(&home, nullptr, "USERPROFILE") == 0 && home) {
                folder = std::filesystem::path(home) / "Documents" / "My Games" / (REL::Module::IsVR() ? "Fallout4VR" : "Fallout4");
                free(home);
            }
            const auto file = folder / name;
            std::ifstream in{ file };
            std::string line;
            std::size_t lines = 0;
            while (std::getline(in, line)) {
                lines += line.empty() ? 0 : 1;
            }
            in.close();
            std::filesystem::remove(file);
            ctx.note("file", std::format("{}: {} lines", file.string(), lines));
            return lines > 0 ? Step::pass() : Step::fail("SaveRemappings wrote no remapping file under the probe's name");
        }

        // ---- D/texture-create-stream: the two stream overloads on a vanilla DDS of the probe's own stream

        /**
         * The first texture set's diffuse map, under Textures\, with the width and height its DDS header gives (read by
         * the probe through a stream of its own).
         */
        struct Dds
        {
            std::string path;
            std::uint32_t width = 0;
            std::uint32_t height = 0;
        };

        /**
         * A DDS of the probe's own, written as a loose file (texture archives aren't open to BSResource streams): 8 x 4,
         * R8G8B8A8, one mip. The width and height are the probe's, so a texture made from it has a size to check.
         */
        std::filesystem::path ddsFile()
        {
            return std::filesystem::current_path() / "Data" / "Textures" / "REBenchProbe" / "probe.dds";
        }

        /**
         * Writes ddsFile() (the caller deletes it: RemoveOnExit) and opens it as the engine would.
         */
        std::optional<Dds> findDds()
        {
            constexpr std::uint32_t WIDTH = 8;
            constexpr std::uint32_t HEIGHT = 4;
            const auto folder = ddsFile().parent_path();
            std::filesystem::create_directories(folder);
            std::array<std::uint32_t, 32> header{};
            header[0] = 0x20534444; // "DDS "
            header[1] = 124; // the header's size
            header[2] = 0x1 | 0x2 | 0x4 | 0x1000; // caps, height, width, pixel format
            header[3] = HEIGHT;
            header[4] = WIDTH;
            header[5] = WIDTH * 4; // pitch
            header[7] = 1; // mips
            header[19] = 32; // the pixel format's size
            header[20] = 0x41; // RGB with alpha
            header[22] = 32; // bits
            header[23] = 0x000000FF; // red, green, blue, alpha masks
            header[24] = 0x0000FF00;
            header[25] = 0x00FF0000;
            header[26] = 0xFF000000;
            header[27] = 0x1000; // a texture
            std::ofstream out{ ddsFile(), std::ios::binary };
            out.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
            const std::vector<std::uint8_t> pixels(WIDTH * HEIGHT * 4, 0x80);
            out.write(reinterpret_cast<const char*>(pixels.data()), static_cast<std::streamsize>(pixels.size()));
            out.close();
            Dds dds{ "Textures\\REBenchProbe\\probe.dds", WIDTH, HEIGHT };
            if (RE::BSResourceNiBinaryStream file{ dds.path }; !file.good()) {
                return std::nullopt;
            }
            return dds;
        }

        std::optional<std::string> checkTexture(Context& ctx, const char* a_which, RE::NiTexture* a_texture, const Dds& a_dds)
        {
            if (!a_texture) {
                return std::format("{} made no texture", a_which);
            }
            const auto name = className(a_texture);
            D3D11_TEXTURE2D_DESC desc{};
            auto* renderer = a_texture->rendererTexture;
            if (renderer && renderer->texture) {
                reinterpret_cast<ID3D11Texture2D*>(renderer->texture)->GetDesc(&desc);
            }
            ctx.note(a_which, std::format("{} '{}' {}x{}", name, a_texture->name.c_str(), desc.Width, desc.Height));
            if (name != "NiTexture" && name != "BSTextureArray::Texture") {
                return std::format("{} made a {}", a_which, name);
            }
            // a degradable texture may load a lower mip: the size is the header's shifted by the same mips
            if (desc.Width == 0 || a_dds.width % desc.Width != 0 || a_dds.width / desc.Width != a_dds.height / std::max<std::uint32_t>(desc.Height, 1)) {
                return std::format("{}: the texture's size isn't the DDS header's {}x{}", a_which, a_dds.width, a_dds.height);
            }
            return std::nullopt;
        }

        Step textureStreamStep(Context& ctx)
        {
            const RemoveOnExit cleanup{ ddsFile() };
            const auto dds = findDds();
            if (!dds) {
                return Step::fail("the probe's own DDS (Data\\Textures\\REBenchProbe\\probe.dds) doesn't open as a loose file");
            }
            RE::BSResourceNiBinaryStream first{ dds->path };
            RE::NiPointer<RE::NiTexture> fromNi{ RE::NiTexture::Create(&first, dds->path.c_str(), false, false, false) };
            if (const auto why = checkTexture(ctx, "Create(BSResourceNiBinaryStream*)", fromNi.get(), *dds)) {
                return Step::fail(*why);
            }
            RE::BSResourceNiBinaryStream second{ dds->path };
            RE::BSTSmartPointer<RE::BSResource::Stream> resource{ second.stream };
            RE::NiPointer<RE::NiTexture> fromResource{ RE::NiTexture::Create(resource, dds->path.c_str(), false, false, false) };
            if (const auto why = checkTexture(ctx, "Create(BSTSmartPointer<Stream>&)", fromResource.get(), *dds)) {
                return Step::fail(*why);
            }
            return Step::pass();
        }

        // ---- D/texture-create-path (Crashy): Create(path) through the engine's own wrapper (OG 591812, VR 0x1D177E0),
        //      which calls Create(path, false, true) and then hands the texture on (OG 1258208)

        Step texturePathStep(Context& ctx)
        {
            const RemoveOnExit cleanup{ ddsFile() };
            const auto dds = findDds();
            if (!dds) {
                return Step::fail("the probe's own DDS (Data\\Textures\\REBenchProbe\\probe.dds) doesn't open as a loose file");
            }
            auto& watch = re::installWatch(NiTexture__Create_1());
            watch.clear();
            using Wrapper = void (*)(const char*, RE::NiPointer<RE::NiTexture>&);
            // NG 2274891: IDMatch match --from vr --to ng 0x1D177E0 (similarity 0.83, callees 4/4); AE by the same ID
            static const REL::Relocation<Wrapper> wrapper{ REL::VariantID(591812, 2274891, 0x1D177E0) };
            RE::NiPointer<RE::NiTexture> texture;
            wrapper(dds->path.c_str(), texture);
            const auto why = judge(ctx, NiTexture__Create_1(), watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                return a_call.result == reinterpret_cast<std::uint64_t>(texture.get()) ? std::nullopt
                                                                                       : std::optional<std::string>("returned another texture than the wrapper kept");
            });
            if (why) {
                return Step::fail(*why);
            }
            if (const auto bad = checkTexture(ctx, "Create(path)", texture.get(), *dds)) {
                return Step::fail(*bad);
            }
            return Step::pass();
        }
    }

    REBENCH_PROBE("D", "nistream-helpers", Safety::Mutating,
        { .kind = Kind::Hook,
            .frameBudget = 5,
            .description = "NiStream's link-ID and string helpers, watched while the probe's NiStream saves a node tree of its own into memory and loads it back; then "
                           "Save(path) and Load(path) on a file of its own (the bytes Save(buffer) gave, names equal, file deleted)" },
        nistreamStep);

    REBENCH_PROBE("D", "save-roundtrip", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 14000,
            .byName = true,
            .description =
                "SAVES AND LOADS: AddToStringTable while the probe saves its own game, LoadFromBoundInfoBuffer on the VM's bind policy while it loads it; the save is deleted" },
        saveStep);

    REBENCH_PROBE("D", "control-remap-file", Safety::Mutating,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ControlMap::SaveRemappings with sControlsRemapFile pointed at a file of the probe's: the file is written, read and deleted; the setting put back" },
        remapStep);

    REBENCH_PROBE("D", "texture-create-stream", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "NiTexture::Create on a BSResourceNiBinaryStream and on a BSResource::Stream of the probe's own, on a vanilla DDS: the texture has the header's size" },
        textureStreamStep);

    REBENCH_PROBE("D", "texture-create-path", Safety::Crashy,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 5,
            .byName = true,
            .description = "CRASHY: NiTexture::Create(path) as the engine's own wrapper calls it, on a vanilla DDS (the sweep crashed calling it alone)" },
        texturePathStep);
}
