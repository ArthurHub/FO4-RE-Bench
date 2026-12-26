// Direct calls of older bindings that only a watch had covered, and that the engine never called while it watched: the video
// player's Movie, the size of a renderer texture, a draw with another index buffer, a skin's bone matrices, culling one object,
// the choice between exploding and cutting off a limb, the kind of an animation file's data, and a FaceGen file.

#include <Windows.h>

#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BSAudioUtil.h"
#include "RE/Bethesda/BSCullingProcess.h"
#include "RE/Bethesda/BSFaceGenDB.h"
#include "RE/Bethesda/BSResource.h"
#include "RE/Bethesda/BSShader.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/BSSkin.h"
#include "RE/Bethesda/BShkbHkxDB.h"
#include "RE/Bethesda/Events.h"
#include "RE/Bethesda/MoviePlayer.h"
#include "RE/NetImmerse/NiCamera.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/DrawPass.h"

#undef near
#undef far

namespace re_bench::probe::r31_older_calls
{
    namespace
    {
        using namespace d_common;

        // ------------------------------------------------------------------------------------------- the movie

        struct VolumeCall
        {
            void* bink = nullptr;
            std::uint32_t track = 0;
            std::int32_t volume = -1;
            std::uint32_t calls = 0;
        };

        VolumeCall& volumeCall()
        {
            static VolumeCall call;
            return call;
        }

        void recordVolume(void* a_bink, const std::uint32_t a_track, const std::int32_t a_volume)
        {
            auto& call = volumeCall();
            call = { a_bink, a_track, a_volume, call.calls + 1 };
        }

        /**
         * The game's import cell of a function of another library, or null.
         */
        void** findImport(const std::string& a_library, const std::string_view a_function)
        {
            const auto base = REL::Module::get().base();
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
            const auto& folder = headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
            if (!folder.VirtualAddress) {
                return nullptr;
            }
            for (const auto* library = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + folder.VirtualAddress); library->Name; ++library) {
                if (_stricmp(reinterpret_cast<const char*>(base + library->Name), a_library.c_str()) != 0 || !library->OriginalFirstThunk) {
                    continue;
                }
                const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA64*>(base + library->OriginalFirstThunk);
                auto* cells = reinterpret_cast<void**>(base + library->FirstThunk);
                for (; names->u1.AddressOfData; ++names, ++cells) {
                    if (!IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal) && a_function == reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name) {
                        return cells;
                    }
                }
            }
            return nullptr;
        }

        void writeCell(void** a_cell, void* a_value)
        {
            DWORD old = 0;
            VirtualProtect(a_cell, sizeof(void*), PAGE_READWRITE, &old);
            *a_cell = a_value;
            VirtualProtect(a_cell, sizeof(void*), old, &old);
        }

        /**
         * The name of the smallest video in Data\Video, which is the shortest to play.
         */
        std::string smallestVideo(std::uintmax_t& a_size)
        {
            std::string found;
            std::error_code error;
            for (const auto& entry : std::filesystem::directory_iterator("Data/Video", error)) {
                const auto size = entry.file_size(error);
                if (!error && entry.path().extension() == ".bk2" && (found.empty() || size < a_size)) {
                    found = entry.path().filename().string();
                    a_size = size;
                }
            }
            return found;
        }

        /**
         * On the player's own movie, stopped first: PlayBackground, SetSoundVolume with Bink's function replaced by a recorder, then
         * Play of a whole short video, and Play again with a stop already asked for.
         */
        Step movie(Context& ctx)
        {
            auto* player = RE::MoviePlayer::GetSingleton();
            if (!player) {
                return Step::fail("no movie player");
            }
            if (player->GetCurrentMovie() || player->IsPlayingSequence()) {
                return Step::skip("a movie plays already");
            }
            std::uintmax_t size = 0;
            const auto name = smallestVideo(size);
            if (name.empty()) {
                return Step::skip("no video in Data\\Video");
            }
            ctx.note("video", std::format("{}, {} bytes", name, size));
            auto** cell = findImport("bink2w64.dll", "BinkSetVolume");
            if (!cell) {
                return Step::fail("the game doesn't import BinkSetVolume");
            }
            RE::Movie::PlaybackSettings settings;
            settings.language = 1;
            settings.name = name.c_str();
            if (!player->PlayBackground(settings) || className(player->GetCurrentMovie()) != "Movie") {
                player->Stop();
                return Step::skip(name + " didn't open");
            }
            auto* own = player->GetCurrentMovie();
            const auto handle = [own] {
                return REL::RelocateMember<void*>(own, 0x08, 0x08);
            };
            own->Stop();
            const bool isClosed = !handle() && own->GetState() != RE::Movie::State::kPlayingInBackground;
            const bool isOpen = own->PlayBackground(settings) && own->GetState() == RE::Movie::State::kPlayingInBackground && handle();
            std::string wrong = !isClosed ? "Stop left the movie open" : !isOpen ? "PlayBackground didn't open the movie in the background" : "";
            if (wrong.empty()) {
                volumeCall() = {};
                auto* bink = *cell;
                writeCell(cell, reinterpret_cast<void*>(&recordVolume));
                own->SetSoundVolume(0.25f);
                writeCell(cell, bink);
                const auto& call = volumeCall();
                const auto expected = static_cast<std::int32_t>(RE::BSAudioUtil::AudioVolumeToSlider(0.25f) * 32768.0f);
                const auto track = REL::RelocateMember<std::uint32_t>(own, 0x20, 0x20);
                ctx.note("BinkSetVolume", std::format("{} calls, track {}, volume {}, expected {}", call.calls, call.track, call.volume, expected));
                if (call.calls != 1 || call.bink != handle() || call.track != track || std::abs(call.volume - expected) > 1) {
                    wrong = "SetSoundVolume didn't give Bink the movie's handle, its track and the volume on Bink's scale";
                }
            }
            own->Stop();
            if (wrong.empty()) {
                const auto started = GetTickCount64();
                const bool isPlayed = own->Play(settings);
                ctx.note("Play", std::format("{} after {} ms", isPlayed ? "true" : "false", GetTickCount64() - started));
                if (!isPlayed || handle()) {
                    wrong = "Play didn't play the video to its end and close it";
                }
            }
            if (wrong.empty()) {
                player->RequestStop();
                if (own->Play(settings) || handle()) {
                    wrong = "Play said it reached the end although a stop was asked for";
                }
            }
            player->Stop();
            if (wrong.empty() && player->GetCurrentMovie()) {
                wrong = "the player still has the movie";
            }
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R31", "older-movie", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description =
                    "Movie::PlayBackground, SetSoundVolume (what Bink gets) and Play, of the smallest video to its end and with a stop asked for; blocks the game while it plays",
            },
            movie);

        // ------------------------------------------------------------------------------------------- textures

        /**
         * A Direct3D texture array of the probe's, whose numbers all differ, behind a renderer texture.
         */
        std::optional<std::string> textureSizeJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = 64;
            desc.Height = 32;
            desc.MipLevels = 3;
            desc.ArraySize = 5;
            desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.SampleDesc.Count = 1;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            ID3D11Texture2D* own = nullptr;
            ID3D11ShaderResourceView* view = nullptr;
            if (FAILED(a_frame.device->CreateTexture2D(&desc, nullptr, &own)) || FAILED(a_frame.device->CreateShaderResourceView(own, nullptr, &view))) {
                return "Direct3D made no texture";
            }
            alignas(RE::BSGraphics::Texture) std::array<std::byte, sizeof(RE::BSGraphics::Texture)> bytes{};
            auto* texture = reinterpret_cast<RE::BSGraphics::Texture*>(bytes.data());
            texture->srv = reinterpret_cast<REX::W32::ID3D11ShaderResourceView*>(view);
            std::uint32_t width = 0, height = 0, third = 0, fourth = 0;
            RE::BSGraphics::Renderer::GetSingleton()->GetTextureDimensionsAndMips(texture, width, height, third, fourth);
            view->Release();
            own->Release();
            ctx.note("64 x 32, 3 mip levels, 5 slices", std::format("{} {} {} {}", width, height, third, fourth));
            return width == 64 && height == 32 && third == 3 && fourth == 5 ? std::nullopt : std::optional<std::string>("it gave other numbers");
        }

        REBENCH_PROBE("R31", "older-texture-size", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "Renderer::GetTextureDimensionsAndMips on a texture array of the probe's: width, height, mip levels, slices",
            },
            [](Context& ctx) -> Step {
                return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                    return textureSizeJob(ctx, a_frame);
                });
            });

        // ------------------------------------------------------------------------------------------- draws

        /**
         * Calls a_visit for each geometry of the world until it answers true.
         */
        void eachGeometry(const std::function<bool(RE::BSGeometry*)>& a_visit)
        {
            bool isDone = false;
            const std::function<void(RE::NiAVObject*)> walk = [&](RE::NiAVObject* a_object) {
                if (!a_object || isDone) {
                    return;
                }
                if (auto* geometry = a_object->IsGeometry()) {
                    isDone = a_visit(geometry);
                }
                if (auto* node = a_object->IsNode()) {
                    for (auto& child : node->children) {
                        walk(child.get());
                    }
                }
            };
            walk(RE::Main::GetWorldRootNode());
        }

        struct Drawable
        {
            RE::BSGraphics::TriShape* shape = nullptr;
            RE::BSGraphics::VertexShader* vertex = nullptr;
            RE::BSGraphics::PixelShader* pixel = nullptr;
        };

        /**
         * A shape of the world with an effect shader, and shaders that fit its first pass.
         */
        std::optional<Drawable> findDrawable()
        {
            std::optional<Drawable> found;
            eachGeometry([&](RE::BSGeometry* a_geometry) {
                auto& data = a_geometry->GetRuntimeData();
                auto* property = static_cast<RE::NiProperty*>(data.properties[1].get());
                if (data.rendererData && className(property) == "BSEffectShaderProperty") {
                    if (const auto* pass = reinterpret_cast<const std::byte*>(static_cast<RE::BSEffectShaderProperty*>(property)->renderPassList.passList)) {
                        auto* shader = *reinterpret_cast<RE::BSShader* const*>(pass + 0x08);
                        const auto& vertices = shader->GetMember(&RE::BSShader::vertexShaders);
                        const auto& pixels = shader->GetMember(&RE::BSShader::pixelShaders);
                        if (!vertices.empty() && !pixels.empty()) {
                            found = Drawable{ reinterpret_cast<RE::BSGraphics::TriShape*>(data.rendererData), *vertices.begin(), *pixels.begin() };
                        }
                    }
                }
                return found.has_value();
            });
            return found;
        }

        /**
         * The current context's shadow state, copied back and marked as changed at the end.
         */
        class ShadowKeep
        {
        public:
            ShadowKeep()
                : _context(RE::BSGraphics::GetCurrentContext()),
                  _bytes(sizeof(RE::BSGraphics::RendererShadowState))
            {
                std::memcpy(_bytes.data(), &_context->shadowState, _bytes.size());
            }

            ~ShadowKeep()
            {
                std::memcpy(&_context->shadowState, _bytes.data(), _bytes.size());
                _context->shadowState.Invalidate();
            }

            ShadowKeep(const ShadowKeep&) = delete;
            ShadowKeep& operator=(const ShadowKeep&) = delete;

        private:
            RE::BSGraphics::Context* _context;
            std::vector<std::byte> _bytes;
        };

        /**
         * Draws 7 triangles from index 3 of an index buffer of the probe's. All its indices are 0, so nothing shows; Direct3D's own
         * counter says how many triangles it read.
         */
        std::optional<std::string> drawIndexedJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            constexpr std::uint32_t START = 3;
            constexpr std::uint32_t TRIANGLES = 7;
            const auto drawable = findDrawable();
            if (!drawable) {
                return "no shape with an effect shader in the world";
            }
            constexpr std::array<std::uint16_t, START + TRIANGLES * 3> INDICES{};
            const D3D11_BUFFER_DESC desc{ .ByteWidth = sizeof(INDICES), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER };
            const D3D11_SUBRESOURCE_DATA data{ .pSysMem = INDICES.data() };
            const D3D11_QUERY_DESC queryDesc{ .Query = D3D11_QUERY_PIPELINE_STATISTICS };
            ID3D11Buffer* own = nullptr;
            ID3D11Query* query = nullptr;
            if (FAILED(a_frame.device->CreateBuffer(&desc, &data, &own)) || FAILED(a_frame.device->CreateQuery(&queryDesc, &query))) {
                return "Direct3D made no buffer or no query";
            }
            RE::BSGraphics::IndexBuffer indices{};
            indices.buffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(own);
            ID3D11Buffer* bound = nullptr;
            D3D11_QUERY_DATA_PIPELINE_STATISTICS counted{};
            {
                const ShadowKeep keep;
                auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
                renderer->SetShaders(drawable->vertex, nullptr, nullptr, drawable->pixel);
                a_frame.context->Begin(query);
                renderer->DrawTriShapeIndexed(drawable->shape, START, TRIANGLES, &indices);
                a_frame.context->End(query);
                DXGI_FORMAT format{};
                UINT offset = 0;
                a_frame.context->IAGetIndexBuffer(&bound, &format, &offset);
                const auto started = GetTickCount64();
                while (a_frame.context->GetData(query, &counted, sizeof(counted), 0) == S_FALSE && GetTickCount64() - started < 2000) {
                    Sleep(0);
                }
            }
            const bool isBound = bound == own;
            if (bound) {
                bound->Release();
            }
            query->Release();
            own->Release();
            ctx.note("Direct3D", std::format("{} triangles of {} vertices, {} index buffer", counted.IAPrimitives, counted.IAVertices, isBound ? "the probe's" : "another"));
            // FO4VR draws once for each eye while its stereo drawing is on
            const bool isCounted = counted.IAPrimitives == TRIANGLES || (REL::Module::IsVR() && counted.IAPrimitives == TRIANGLES * 2);
            return isBound && isCounted ? std::nullopt : std::optional<std::string>("Direct3D didn't draw that many triangles from the given index buffer");
        }

        /**
         * The bytes of a buffer, through a copy the processor can read.
         */
        std::vector<std::byte> readBuffer(const f4cf::render::DrawFrame& a_frame, ID3D11Buffer* a_buffer, const std::size_t a_size)
        {
            D3D11_BUFFER_DESC desc{};
            a_buffer->GetDesc(&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            std::vector<std::byte> bytes;
            ID3D11Buffer* copy = nullptr;
            if (desc.ByteWidth < a_size || FAILED(a_frame.device->CreateBuffer(&desc, nullptr, &copy))) {
                return bytes;
            }
            a_frame.context->CopyResource(copy, a_buffer);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(a_frame.context->Map(copy, 0, D3D11_MAP_READ, 0, &mapped))) {
                const auto* from = static_cast<const std::byte*>(mapped.pData);
                bytes.assign(from, from + a_size);
                a_frame.context->Unmap(copy, 0);
            }
            copy->Release();
            return bytes;
        }

        /**
         * Binds the bones of a skin of the world, then reads the vertex shader's constant buffers 10 and 9 back from Direct3D: the
         * skin's matrices of now, and those of the frame before.
         */
        std::optional<std::string> boneJob(Context& ctx, const f4cf::render::DrawFrame& a_frame)
        {
            RE::BSGeometry* skinned = nullptr;
            RE::BSSkin::Instance* skin = nullptr;
            RE::BSShader* shader = nullptr;
            eachGeometry([&](RE::BSGeometry* a_geometry) {
                auto& data = a_geometry->GetRuntimeData();
                auto* instance = reinterpret_cast<RE::BSSkin::Instance*>(data.skinInstance.get());
                auto* property = static_cast<RE::BSShaderProperty*>(static_cast<RE::NiProperty*>(data.properties[1].get()));
                if (!instance || className(instance) != "BSSkin::Instance" || !instance->boneWorldTransforms || !instance->secondaryBuffer || !property) {
                    return false;
                }
                const auto* pass = reinterpret_cast<const std::byte*>(property->renderPassList.passList);
                if (!pass || instance->GetBoneWorldTransforms().empty()) {
                    return false;
                }
                skinned = a_geometry;
                skin = instance;
                shader = *reinterpret_cast<RE::BSShader* const*>(pass + 0x08);
                return true;
            });
            if (!skinned) {
                return "no skin with its matrices in the world";
            }
            const std::size_t bones = skin->GetBoneWorldTransforms().size();
            const std::size_t size = bones * 3 * 16;
            ctx.note("skin", std::format("\"{}\", {} bones", skinned->name.c_str(), bones));
            constexpr std::array<ID3D11Buffer*, 2> NONE{};
            a_frame.context->VSSetConstantBuffers(9, 2, NONE.data());
            std::vector<std::byte> now(size), last(size);
            std::array<ID3D11Buffer*, 2> bound{};
            {
                const ShadowKeep keep;
                std::memcpy(now.data(), skin->boneWorldTransforms, size);
                std::memcpy(last.data(), skin->secondaryBuffer, size);
                shader->SetBoneMatrices(skinned);
                a_frame.context->VSGetConstantBuffers(9, 2, bound.data());
            }
            const auto nine = bound[0] ? readBuffer(a_frame, bound[0], size) : std::vector<std::byte>{};
            const auto ten = bound[1] ? readBuffer(a_frame, bound[1], size) : std::vector<std::byte>{};
            for (auto* buffer : bound) {
                if (buffer) {
                    buffer->Release();
                }
            }
            ctx.note("constant buffers", std::format("10 {}, 9 {}", ten == now ? "has the matrices" : "hasn't", nine == last ? "has the frame before's" : "hasn't"));
            const bool hasNumbers = std::ranges::any_of(now, [](const std::byte a_byte) {
                return a_byte != std::byte{};
            });
            return hasNumbers && ten == now && nine == last ? std::nullopt : std::optional<std::string>("the vertex shader didn't get the skin's matrices");
        }

        REBENCH_PROBE("R31", "older-draw-indexed", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "in the frame's draw: Renderer::DrawTriShapeIndexed with an index buffer of the probe's; Direct3D counts the triangles",
            },
            [](Context& ctx) -> Step {
                return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                    return drawIndexedJob(ctx, a_frame);
                });
            });

        REBENCH_PROBE("R31", "older-bone-matrices", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "in the frame's draw: BSShader::SetBoneMatrices for a skin of the world; its matrices are in the vertex shader's constant buffers",
            },
            [](Context& ctx) -> Step {
                return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& a_frame) {
                    return boneJob(ctx, a_frame);
                });
            });

        // ------------------------------------------------------------------------------------------- culling

        std::uint32_t& visibleCalls()
        {
            static std::uint32_t calls = 0;
            return calls;
        }

        /**
         * Stands in for an object's OnVisible, which culling calls for what it sees.
         */
        void countVisible(RE::NiAVObject*, RE::NiCullingProcess*)
        {
            ++visibleCalls();
        }

        /**
         * A node of the probe's in front of a camera of its own, behind it and beyond its far end, and with culling that lets
         * everything or nothing through. The node's vtable is a copy that counts OnVisible.
         */
        Step culling(Context& ctx)
        {
            const RE::NiPointer<RE::NiCamera> camera{ RE::NiCamera::Create() };
            const RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
            auto* process = RE::BSCullingProcess::Create();
            if (!camera || !node || className(process) != "BSCullingProcess") {
                return Step::fail("no camera, node or culling process");
            }
            RE::NiFrustum frustum{};
            frustum.left = frustum.bottom = -1.0f;
            frustum.right = frustum.top = 1.0f;
            frustum.near = 10.0f;
            frustum.far = 10000.0f;
            camera->local = RE::Main::WorldRootCamera()->world;
            camera->SetViewFrustum(frustum);
            RE::NiUpdateData update;
            camera->UpdateWorldData(&update);
            process->camera = camera.get();
            process->SetFrustum(frustum);
            RE::NiPoint3 origin, direction;
            camera->ViewPointToRay(0.0f, 0.0f, origin, direction);

            constexpr std::size_t SLOTS = 0x50;
            std::array<void*, SLOTS> slots{};
            auto** const vtable = *reinterpret_cast<void***>(node.get());
            std::memcpy(slots.data(), vtable, sizeof(slots));
            slots[REL::Module::IsVR() ? 0x3C : 0x39] = reinterpret_cast<void*>(&countVisible);
            *reinterpret_cast<void***>(node.get()) = slots.data();

            const auto seen = [&](const float a_distance, const RE::BSCullingProcess::CullingType a_type) {
                node->worldBound.center = origin + direction * a_distance;
                node->worldBound.fRadius = 10.0f;
                process->cullMode = a_type;
                visibleCalls() = 0;
                process->Process(node.get());
                return visibleCalls();
            };
            using enum RE::BSCullingProcess::CullingType;
            const auto front = seen(500.0f, kNormal);
            const auto behind = seen(-500.0f, kNormal);
            const auto beyond = seen(50000.0f, kNormal);
            const auto allPass = seen(-500.0f, kAllPass);
            const auto allFail = seen(500.0f, kAllFail);
            *reinterpret_cast<void***>(node.get()) = vtable;
            process->camera = nullptr;
            process->Destroy();
            ctx.note("seen", std::format("in front {}, behind {}, too far {}; all pass, behind {}; all fail, in front {}", front, behind, beyond, allPass, allFail));
            return front == 1 && behind == 0 && beyond == 0 && allPass == 1 && allFail == 0 ? Step::pass() : Step::fail("it doesn't see exactly what is in front of the camera");
        }

        REBENCH_PROBE("R31", "older-culling", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "BSCullingProcess::Process of a node of the probe's: in front, behind and beyond a camera of its own, and with culling set to all or nothing",
            },
            culling);

        // ------------------------------------------------------------------------------------------- limbs

        /**
         * The function on parts of the probe's own, for the player, who has all limbs. A part's flags say whether it may be cut off
         * (1), may explode (8), or explodes by its own chance alone (40); both answers go in as a wish and come back as the decision.
         */
        Step limbs(Context& ctx)
        {
            constexpr std::uint8_t SEVERABLE = 0x01, EXPLODABLE = 0x08, ABSOLUTE_CHANCE = 0x40;

            struct Case
            {
                const char* name;
                std::uint8_t flags;
                std::uint8_t explosionChance;
                bool wish;
                bool sixth;
                bool seventh;
            };

            constexpr std::array CASES{
                Case{ "severable, both wished", SEVERABLE, 0, true, true, false },
                Case{ "explodable, both wished", EXPLODABLE, 0, true, false, true },
                Case{ "both, both wished", SEVERABLE | EXPLODABLE, 0, true, true, true },
                Case{ "neither, both wished", 0, 0, true, false, false },
                Case{ "explodes for certain, nothing wished", EXPLODABLE | ABSOLUTE_CHANCE, 100, false, false, true },
                Case{ "neither, nothing wished", 0, 0, false, false, false },
            };
            alignas(16) std::array<std::byte, sizeof(RE::BGSBodyPart)> partBytes{};
            alignas(16) std::array<std::byte, sizeof(RE::HitData)> hitBytes{};
            auto* part = reinterpret_cast<RE::BGSBodyPart*>(partBytes.data());
            auto* hit = reinterpret_cast<RE::HitData*>(hitBytes.data());
            RE::BGSObjectInstance weapon{ nullptr, nullptr };
            part->data.type = static_cast<std::uint8_t>(RE::BGSBodyPartData::LeftArm1);
            std::string wrong;
            for (const auto& test : CASES) {
                part->data.flags = test.flags;
                part->data.explosionChance = test.explosionChance;
                bool sixth = test.wish, seventh = test.wish;
                RE::Actor::CheckLimbExplodeOrDismember(RE::PlayerCharacter::GetSingleton(), part, *hit, weapon, false, sixth, seventh);
                ctx.note(test.name, std::format("sixth argument {}, seventh {}", sixth, seventh));
                if (sixth != test.sixth || seventh != test.seventh) {
                    wrong += std::format("{}{}", wrong.empty() ? "wrong for: " : "; ", test.name);
                }
            }
            return wrong.empty() ? Step::pass("the sixth argument is cutting off, the seventh is exploding") : Step::fail(wrong);
        }

        REBENCH_PROBE("R31", "older-limbs", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "Actor::CheckLimbExplodeOrDismember on body parts of the probe's, each allowed to be cut off, to explode, both or neither",
            },
            limbs);

        // ------------------------------------------------------------------------------------------- animation files

        /**
         * Objects of nothing but a vtable of the engine's: the function asks for the data's type and reads no more.
         */
        Step hkxKinds(Context& ctx)
        {
            const auto isHkx = [](const std::uintptr_t a_vtable) {
                std::array<std::uintptr_t, 4> object{ a_vtable };
                return RE::BShkbHkxDBUtils::IsHkxDerivativeDBData(*reinterpret_cast<RE::BSAnimationDBData*>(object.data()));
            };
            // the BSAnimationDBData part of the two comes second, at +20
            const bool hkx = isHkx(REL::Relocation<std::uintptr_t>{ RE::VTABLE::BShkbHkxDB__hkxDBData[1] }.address());
            const bool project = isHkx(REL::Relocation<std::uintptr_t>{ RE::VTABLE::BShkbHkxDB__ProjectDBData[1] }.address());
            const bool stance = isHkx(REL::Relocation<std::uintptr_t>{ RE::VTABLE::AnimationStanceDataSingletonDBData[0] }.address());
            ctx.note("answers", std::format("hkxDBData {}, ProjectDBData {}, AnimationStanceDataSingletonDBData {}", hkx, project, stance));
            return hkx && project && !stance ? Step::pass() : Step::fail("it doesn't tell the two .hkx kinds from the stance data");
        }

        REBENCH_PROBE("R31", "older-hkx-kinds", Safety::Safe,
            {
                .kind = Kind::Call,
                .frameBudget = 10,
                .description = "BShkbHkxDBUtils::IsHkxDerivativeDBData on objects with the vtables of two .hkx kinds and of another kind",
            },
            hkxKinds);

        // ------------------------------------------------------------------------------------------- FaceGen files

        struct Face
        {
            std::array<std::uint32_t, 2> basis{ 2001, 60901 };
            std::array<std::vector<std::int16_t>, 4> modes{ std::vector<std::int16_t>{ 1000, -2500, 500 },
                std::vector<std::int16_t>{ 250 },
                std::vector<std::int16_t>{ 4000, 125 },
                std::vector<std::int16_t>{ -750 } };
        };

        /**
         * Writes a FaceGen file: its header, the two basis versions, the number of modes of each kind, no residuals and no detail
         * texture, then the modes in thousandths.
         */
        void writeFace(const std::filesystem::path& a_path, const std::string_view a_header, const Face& a_face)
        {
            std::ofstream file(a_path, std::ios::binary);
            const auto put = [&file](const auto& a_value) {
                file.write(reinterpret_cast<const char*>(&a_value), sizeof(a_value));
            };
            file.write(a_header.data(), static_cast<std::streamsize>(a_header.size()));
            for (const auto version : a_face.basis) {
                put(version);
            }
            for (const auto& modes : a_face.modes) {
                put(static_cast<std::uint32_t>(modes.size()));
            }
            put(std::uint32_t{ 0 });
            put(std::uint32_t{ 0 });
            for (const auto& modes : a_face.modes) {
                for (const auto mode : modes) {
                    put(mode);
                }
            }
        }

        /**
         * Opens a_name and has Create read it; the data it made, or null.
         */
        std::byte* createFace(const std::string& a_name, std::string& a_why)
        {
            RE::BSTSmartPointer<RE::BSResource::Stream> stream;
            if (RE::BSResource::GetOrCreateStream(a_name.c_str(), stream) != RE::BSResource::ErrorCode::kNone || !stream) {
                a_why = "the probe's file didn't open";
                return nullptr;
            }
            std::byte* data = nullptr;
            RE::BSFaceGenDB::FG::DBTraits::Create(stream, "REBenchProbe.fg", true, reinterpret_cast<RE::BSTSmartPointer<RE::BSFaceGenDB::FG::CoordData>&>(data));
            return data;
        }

        /**
         * A FaceGen file of the probe's own comes back as it was written, and one with another header gives nothing.
         */
        Step faceFile(Context& ctx)
        {
            const std::filesystem::path folder{ "Data/REBenchProbe" };
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            const Face face;
            writeFace(folder / "older_face.fg", "FRFG0001", face);
            writeFace(folder / "older_face_bad.fg", "FRXX0001", face);
            std::string wrong;
            auto* data = createFace("REBenchProbe\\older_face.fg", wrong);
            if (data) {
                // a reference count, the name, then the versions at 10 and four lists of modes (a vector, rows, columns) from 18 on
                const auto references = *reinterpret_cast<const std::uint32_t*>(data);
                const auto* name = reinterpret_cast<const RE::BSFixedString*>(data + 0x08);
                const auto* basis = reinterpret_cast<const std::uint32_t*>(data + 0x10);
                ctx.note("data", std::format("{} references, \"{}\", basis {} {}", references, name->c_str(), basis[0], basis[1]));
                if (references != 1 || std::string_view(name->c_str()) != "REBenchProbe.fg" || basis[0] != face.basis[0] || basis[1] != face.basis[1]) {
                    wrong = "the data hasn't one reference, the name and the file's versions";
                }
                for (std::size_t i = 0; i < face.modes.size() && wrong.empty(); ++i) {
                    const auto* const* list = reinterpret_cast<const float* const*>(data + 0x18 + i * 0x20);
                    const auto count = static_cast<std::size_t>(list[1] - list[0]);
                    std::string text;
                    bool isRight = count == face.modes[i].size();
                    for (std::size_t k = 0; k < count && isRight; ++k) {
                        text += std::format("{} ", list[0][k]);
                        isRight = std::abs(list[0][k] - static_cast<float>(face.modes[i][k]) * 0.001f) < 0.0001f;
                    }
                    ctx.note(std::format("modes {}", i), text);
                    if (!isRight) {
                        wrong = std::format("list {} of modes isn't the file's", i);
                    }
                }
                RE::BSFaceGenDB::FG::DBTraits::Destroy(reinterpret_cast<RE::BSTSmartPointer<RE::BSFaceGenDB::FG::CoordData>&>(data));
                if (wrong.empty() && data) {
                    wrong = "Destroy left the pointer";
                }
            } else if (wrong.empty()) {
                wrong = "it read nothing from the file";
            }
            if (wrong.empty() && createFace("REBenchProbe\\older_face_bad.fg", wrong)) {
                wrong = "it took a file with another header";
            }
            std::filesystem::remove(folder / "older_face.fg", error);
            std::filesystem::remove(folder / "older_face_bad.fg", error);
            std::filesystem::remove(folder, error);
            return wrong.empty() ? Step::pass() : Step::fail(wrong);
        }

        REBENCH_PROBE("R31", "older-face-file", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "BSFaceGenDB::FG::DBTraits::Create on a FaceGen file of the probe's own, and on one with a wrong header",
            },
            faceFile);
    }
}
