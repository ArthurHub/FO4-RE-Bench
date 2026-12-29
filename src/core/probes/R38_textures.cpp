// What the game says of a texture's size, format and place, against a Direct3D texture of the probe's and the files it writes.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <d3d11.h>

#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSTextureDB.h"
#include "RE/NetImmerse/NiTexture.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R38_common.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r38_textures
{
    namespace
    {
        using namespace r38;

        constexpr std::uint32_t WIDTH = 64;
        constexpr std::uint32_t HEIGHT = 32;
        constexpr std::uint32_t MIPS = 4;

        struct Release
        {
            void operator()(IUnknown* a_object) const
            {
                a_object->Release();
            }
        };

        using TexturePtr = std::unique_ptr<ID3D11Texture2D, Release>;

        /**
         * A pixel format, the name the game has for it, and the bytes of a pixel or of a block of 4 by 4.
         */
        struct Format
        {
            DXGI_FORMAT format;
            std::string_view name;
            std::uint32_t unit;
            bool isBlocks;
        };

        constexpr std::array FORMATS{ Format{ DXGI_FORMAT_R8G8B8A8_UNORM, "RGBA", 4, false },
            Format{ DXGI_FORMAT_B8G8R8A8_UNORM, "BGRA", 4, false },
            Format{ DXGI_FORMAT_BC1_UNORM, "BC1", 8, true },
            Format{ DXGI_FORMAT_BC2_UNORM, "BC2", 16, true },
            Format{ DXGI_FORMAT_BC3_UNORM, "BC3", 16, true },
            Format{ DXGI_FORMAT_BC5_UNORM, "BC5", 16, true },
            Format{ DXGI_FORMAT_R16G16_FLOAT, "--", 4, false } };

        TexturePtr makeTexture(const f4cf::render::DrawFrame& a_frame, const DXGI_FORMAT a_format, const std::uint32_t a_width, const std::uint32_t a_height,
            const std::uint32_t a_mips, const std::uint32_t a_slices, const D3D11_SUBRESOURCE_DATA* a_data = nullptr)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = a_width;
            desc.Height = a_height;
            desc.MipLevels = a_mips;
            desc.ArraySize = a_slices;
            desc.Format = a_format;
            desc.SampleDesc.Count = 1;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ID3D11Texture2D* made = nullptr;
            a_frame.device->CreateTexture2D(&desc, a_data, &made);
            return TexturePtr(made);
        }

        /**
         * The bytes of a texture's mips, from what the format is: whole blocks for the compressed ones.
         */
        std::uint32_t bytesOf(const Format& a_format, const std::uint32_t a_mips, const std::uint32_t a_slices)
        {
            std::uint32_t bytes = 0;
            for (std::uint32_t mip = 0; mip < a_mips; ++mip) {
                const auto width = (std::max)(WIDTH >> mip, 1u);
                const auto height = (std::max)(HEIGHT >> mip, 1u);
                bytes += a_format.isBlocks ? (width + 3) / 4 * ((height + 3) / 4) * a_format.unit : width * height * a_format.unit;
            }
            return bytes * a_slices;
        }

        /**
         * A game texture of the probe's over a Direct3D one, for each format, once alone and once as an array of three. The sizes fail when
         * the mips or the slices are left out, the format's name when it reads another member, the lowest level when it gives the wanted
         * level (the byte after it) in its place.
         */
        std::optional<std::string> sizes(Tally& a_tally, const f4cf::render::DrawFrame& a_frame)
        {
            Blank<RE::NiTexture> empty;
            a_tally.check("NiTexture::GetMemorySize", empty->GetMemorySize() == 0);
            a_tally.check("NiTexture::GetTotalSize", empty->GetTotalSize() == 0);
            a_tally.check("NiTexture::GetMinLOD", empty->GetMinLOD() == 0);
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto& used = RE::BSGraphics::GetTextureMemoryUsed();
            std::uint8_t level = 1;
            for (const auto& format : FORMATS) {
                for (const std::uint32_t slices : { 1u, 3u }) {
                    const auto made = makeTexture(a_frame, format.format, WIDTH, HEIGHT, MIPS, slices);
                    if (!made) {
                        return std::format("Direct3D made no {} texture", format.name);
                    }
                    // the format's name is asked of the view
                    ID3D11ShaderResourceView* view = nullptr;
                    a_frame.device->CreateShaderResourceView(made.get(), nullptr, &view);
                    if (!view) {
                        return std::format("Direct3D made no view of a {} texture", format.name);
                    }
                    const std::unique_ptr<ID3D11ShaderResourceView, Release> ownView(view);
                    Blank<RE::BSGraphics::Texture> data;
                    data->srv = reinterpret_cast<REX::W32::ID3D11ShaderResourceView*>(view);
                    data->texture = reinterpret_cast<REX::W32::ID3D11Texture2D*>(made.get());
                    data->header.width = WIDTH;
                    data->header.height = HEIGHT;
                    data->header.mipCount = MIPS;
                    data->header.format = static_cast<std::uint8_t>(format.format);
                    data->currentMipLevel = level;
                    data->targetMipLevel = static_cast<std::uint8_t>(level + 1);
                    Blank<RE::NiTexture> texture;
                    texture->rendererTexture = &*data;

                    const auto wanted = bytesOf(format, MIPS, slices);
                    const auto seen = [&](const std::uint32_t a_given) {
                        return [&, a_given] {
                            return std::format("{} by {} {} with {} mips and {} slices: {}, not {}", WIDTH, HEIGHT, format.name, MIPS, slices, a_given, wanted);
                        };
                    };
                    // a format the game has no table for has no size here either: only its name is judged
                    if (format.name != "--") {
                        a_tally.check("NiTexture::GetMemorySize", texture->GetMemorySize() == wanted, seen(texture->GetMemorySize()));
                        a_tally.check("NiTexture::GetTotalSize", texture->GetTotalSize() == wanted, seen(texture->GetTotalSize()));
                        const auto direct = renderer->GetTextureDataSize(&*data);
                        a_tally.check("BSGraphics::Renderer::GetTextureDataSize", direct == wanted, seen(direct));

                        // the count of the memory in use goes up by the texture's bytes and down again; other threads load textures too, so the
                        // difference is asked for a few times, and one clean one is enough
                        auto* raw = reinterpret_cast<REX::W32::ID3D11Texture2D*>(made.get());
                        std::ptrdiff_t up = 0;
                        std::ptrdiff_t down = 0;
                        for (int i = 0; i < 8 && (up != wanted || down != -static_cast<std::ptrdiff_t>(wanted)); ++i) {
                            const auto before = used;
                            RE::BSGraphics::RegisterD3DTexture(raw);
                            const auto between = used;
                            RE::BSGraphics::UnregisterD3DTexture(raw);
                            up = static_cast<std::ptrdiff_t>(between - before);
                            down = static_cast<std::ptrdiff_t>(used - between);
                        }
                        a_tally.check("BSGraphics::RegisterD3DTexture", up == wanted, seen(static_cast<std::uint32_t>(up)));
                        a_tally.check("BSGraphics::UnregisterD3DTexture", down == -static_cast<std::ptrdiff_t>(wanted), seen(static_cast<std::uint32_t>(-down)));
                        a_tally.check("BSGraphics::GetTextureMemoryUsed", up == wanted && used >= wanted, seen(static_cast<std::uint32_t>(up)));
                    }
                    a_tally.check("NiTexture::GetMinLOD", texture->GetMinLOD() == level, [&] {
                        return std::format("{}, the texture's byte is {}", texture->GetMinLOD(), level);
                    });
                    const auto* name = texture->GetFormatString();
                    a_tally.check("NiTexture::GetFormatString", name && format.name == name, [&] {
                        return std::format("{} for {}", name ? name : "null", format.name);
                    });
                    level = static_cast<std::uint8_t>(level % 9 + 1);
                }
            }
            a_tally.check("BSGraphics::Renderer::GetTextureDataSize", renderer->GetTextureDataSize(nullptr) == 0);
            return std::nullopt;
        }

        // --------------------------------------------------------------------------------------------------------- the files

        Bytes readFile(const std::filesystem::path& a_file)
        {
            std::ifstream file(a_file, std::ios::binary);
            return Bytes(std::istreambuf_iterator(file), {});
        }

        /**
         * A small texture whose pixels are all different and half transparent, saved in each of the five formats that write a file. Fails when
         * a format's number is another's (the files' first bytes), when the last two arguments are swapped (a PNG with no alpha keeps three
         * parts of a pixel, a DDS with no conversion keeps the order of the parts), or when the size is wrong.
         */
        std::optional<std::string> files(Tally& a_tally, const f4cf::render::DrawFrame& a_frame)
        {
            using enum RE::BSGraphics::TextureFileFormat;
            constexpr std::string_view BINDING = "BSGraphics::SaveD3D11TextureToFile";
            constexpr std::uint32_t SIDE = 8;
            std::array<std::uint32_t, SIDE * SIDE> pixels{};
            for (std::uint32_t i = 0; i < pixels.size(); ++i) {
                pixels[i] = 0x80000000u | i << 16 | (i * 2) << 8 | (i * 3);
            }
            const D3D11_SUBRESOURCE_DATA data{ .pSysMem = pixels.data(), .SysMemPitch = SIDE * 4, .SysMemSlicePitch = 0 };
            const auto made = makeTexture(a_frame, DXGI_FORMAT_R8G8B8A8_UNORM, SIDE, SIDE, 1, 1, &data);
            if (!made) {
                return "Direct3D made no texture to save";
            }

            struct Case
            {
                RE::BSGraphics::TextureFileFormat format;
                const char* extension;
                std::string_view head;
                bool saveAlpha;
                bool noConversion;
            };

            using namespace std::string_view_literals;
            constexpr std::array CASES{ Case{ kBMP, "bmp", "BM"sv, false, false },
                Case{ kJPG, "jpg", "\xFF\xD8"sv, false, false },
                Case{ kTGA, "tga", "\0"sv, false, false },
                Case{ kPNG, "png", "\x89PNG"sv, true, false },
                Case{ kPNG, "png", "\x89PNG"sv, false, false },
                Case{ kDDS, "dds", "DDS "sv, true, true },
                Case{ kDDS, "dds", "DDS "sv, true, false } };
            std::error_code error;
            const auto folder = std::filesystem::current_path() / "Data" / "F4SE" / "Plugins" / "REBench-probe";
            std::filesystem::create_directories(folder, error);
            std::uint32_t number = 0;
            for (const auto& [format, extension, head, saveAlpha, noConversion] : CASES) {
                // a name of its own for each: a second file by the name of one just deleted doesn't appear
                const auto path = folder / std::format("texture{}.{}", number++, extension);
                const d_common::RemoveOnExit remover(path);
                // the function gives nothing back: the file is the answer
                RE::BSGraphics::SaveD3D11TextureToFile(reinterpret_cast<REX::W32::ID3D11Texture2D*>(made.get()), path.string().c_str(), format, saveAlpha, noConversion);
                const auto bytes = readFile(path);
                const auto seen = [&] {
                    return std::format("a .{} with alpha {}, no conversion {}: {} bytes, not the file asked for", extension, saveAlpha, noConversion, bytes.size());
                };
                const bool hasHead = bytes.size() > 64 && std::memcmp(bytes.data(), head.data(), head.size()) == 0;
                a_tally.check(BINDING, hasHead, seen);
                if (!hasHead) {
                    continue;
                }
                if (format == kPNG) {
                    // the first chunk holds width and height, high byte first, then the depth and the kind of color: 6 with alpha, 2 without
                    a_tally.check(BINDING, bytes[19] == SIDE && bytes[23] == SIDE && bytes[25] == (saveAlpha ? 6 : 2), seen);
                } else if (format == kTGA) {
                    a_tally.check(BINDING, detail::read<std::uint16_t>(bytes, 12) == SIDE && detail::read<std::uint16_t>(bytes, 14) == SIDE, seen);
                } else if (format == kDDS) {
                    // the mask of red: the lowest byte in the texture's own order, the third after the conversion to BGRA
                    constexpr std::size_t PIXELS = 128;
                    const auto red = detail::read<std::uint32_t>(bytes, 92);
                    a_tally.check(BINDING, detail::read<std::uint32_t>(bytes, 12) == SIDE && red == (noConversion ? 0xFFu : 0xFF0000u), seen);
                    if (noConversion) {
                        a_tally.check(BINDING, bytes.size() == PIXELS + sizeof(pixels) && std::memcmp(bytes.data() + PIXELS, pixels.data(), sizeof(pixels)) == 0, seen);
                    }
                }
            }
            return std::nullopt;
        }

        struct DrawState
        {
            Tally tally;
            bool isDone = false;
        };

        REBENCH_PROBE("R38", "texture-sizes", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "The sizes, names and levels the game gives for Direct3D textures of the probe, and the count of texture memory" },
            [](Context& ctx) -> Step {
                auto& state = ctx.state<DrawState>();
                auto step = re::runInDrawPass(ctx, [&state](const f4cf::render::DrawFrame& a_frame) {
                    return sizes(state.tally, a_frame);
                });
                return step.outcome == Step::Outcome::Pass ? state.tally.result(ctx) : step;
            });

        REBENCH_PROBE("R38", "texture-files", Safety::Mutating,
            { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 600, .description = "A texture of the probe saved as BMP, JPG, TGA, PNG and DDS, and the files read back" },
            [](Context& ctx) -> Step {
                auto& state = ctx.state<DrawState>();
                auto step = re::runInDrawPass(ctx, [&state](const f4cf::render::DrawFrame& a_frame) {
                    return files(state.tally, a_frame);
                });
                return step.outcome == Step::Outcome::Pass ? state.tally.result(ctx) : step;
            });

        // ------------------------------------------------------------------------------------------------------- the database

        /**
         * Paths the game has and paths that differ from them by a letter, a folder or a type. The ID has to be the one of the full path, made
         * from the resource system's own hash. Fails when either one leaves out the "textures\" it may be asked without, when it answers for
         * any file (a mesh), or when the ID is of another path.
         */
        REBENCH_PROBE("R38", "texture-paths", Safety::Safe, { .kind = Kind::Call, .description = "Which textures the game has, and their IDs in the resource database" },
            [](Context& ctx) -> Step {
                struct Path
                {
                    const char* path;
                    const char* full;
                    bool exists;
                };
                constexpr std::array PATHS{ Path{ "Textures\\Shared\\Black01_d.dds", "textures\\shared\\black01_d.dds", true },
                    Path{ "Shared\\Black01_d.dds", "textures\\shared\\black01_d.dds", true },
                    Path{ "Shared\\FlatFlat_n.dds", "textures\\shared\\flatflat_n.dds", true },
                    Path{ "Shared\\Black01_q.dds", nullptr, false },
                    Path{ "REBench\\Black01_d.dds", nullptr, false },
                    Path{ "Shared\\Black01_d.nif", nullptr, false } };
                Tally tally;
                for (const auto& [path, full, exists] : PATHS) {
                    const auto seen = [&] {
                        return std::string(path);
                    };
                    tally.answer("BSTextureDB::TextureExists", RE::BSTextureDB::TextureExists(path), exists, seen);
                    RE::BSResource::ID id{};
                    tally.answer("BSTextureDB::GetDBID", RE::BSTextureDB::GetDBID(path, id), exists, seen);
                    if (exists) {
                        RE::BSResource::ID wanted{};
                        wanted.GenerateFromPath(full);
                        tally.check("BSTextureDB::GetDBID", std::memcmp(&id, &wanted, sizeof(id)) == 0, [&] {
                            return std::format("{} has another path's ID", path);
                        });
                    }
                }
                return tally.result(ctx);
            });
    }
}
