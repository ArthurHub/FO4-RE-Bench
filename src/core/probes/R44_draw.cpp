// Calls of the renderer on the bench's own graphics objects, inside a frame's draw: buffers, textures, shaders, the depth states and the
// viewport.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include "RE/Bethesda/BSD3DResourceCreator.h"
#include "RE/Bethesda/BSGraphics.h"

#include "core/probes/R44_common.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r44
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        using Frame = f4cf::render::DrawFrame;

        ComPtr<ID3D11Buffer> makeBuffer(ID3D11Device* a_device, const D3D11_BUFFER_DESC& a_desc)
        {
            ComPtr<ID3D11Buffer> made;
            a_device->CreateBuffer(&a_desc, nullptr, &made);
            return made;
        }

        /**
         * What is in a buffer, read through a copy. Empty when the graphics card gives nothing.
         */
        std::vector<std::byte> read(const Frame& a_frame, ID3D11Buffer* a_buffer)
        {
            D3D11_BUFFER_DESC desc{};
            a_buffer->GetDesc(&desc);
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.MiscFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            const auto copy = makeBuffer(a_frame.device, desc);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (!copy) {
                return {};
            }
            a_frame.context->CopyResource(copy.Get(), a_buffer);
            if (FAILED(a_frame.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
                return {};
            }
            const auto* data = static_cast<const std::byte*>(mapped.pData);
            std::vector all(data, data + desc.ByteWidth);
            a_frame.context->Unmap(copy.Get(), 0);
            return all;
        }

        std::uint32_t numberAt(const std::vector<std::byte>& a_data, const std::size_t a_index)
        {
            return (a_index + 1) * sizeof(std::uint32_t) <= a_data.size() ? readAt<std::uint32_t>(a_data.data(), a_index * sizeof(std::uint32_t)) : 0;
        }

        // ---- a buffer the CPU writes

        /**
         * An own structured buffer of 8 elements: three with a count given, then all of them with a count of 0. The write starts the buffer
         * anew, so only the elements that were given count.
         */
        void judgeStructured(Checks& a_tally, const Frame& a_frame)
        {
            constexpr auto BINDING = "BSGraphics::Renderer::UpdateStructuredBuffer";
            constexpr std::uint32_t STRIDE = 16;
            constexpr std::uint32_t ELEMENTS = 8;
            const auto buffer = makeBuffer(a_frame.device,
                { .ByteWidth = STRIDE * ELEMENTS,
                    .Usage = D3D11_USAGE_DYNAMIC,
                    .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                    .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
                    .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                    .StructureByteStride = STRIDE });
            if (!buffer) {
                return a_tally.leave({ BINDING }, "the buffer can't be made");
            }
            Blank<RE::BSGraphics::StructuredBuffer> own;
            own->buffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(buffer.Get());
            own->elementCount = ELEMENTS;
            for (const std::uint32_t count : { 3U, 0U }) {
                std::array<std::uint32_t, std::size_t{ STRIDE } * ELEMENTS / sizeof(std::uint32_t)> data{};
                for (std::uint32_t i = 0; i < data.size(); ++i) {
                    data[i] = 0xBE000000 + count * 0x100 + i;
                }
                RE::BSGraphics::Renderer::GetSingleton()->UpdateStructuredBuffer(&*own, data.data(), STRIDE, count);
                const auto now = read(a_frame, buffer.Get());
                const std::size_t given = std::size_t{ STRIDE } * (count == 0 ? ELEMENTS : count);
                a_tally.check(BINDING, now.size() >= given && std::memcmp(now.data(), data.data(), given) == 0, [&] {
                    return std::format("with a count of {} the buffer of {} bytes starts with {:#x}, not {:#x}", count, now.size(), numberAt(now, 0), data[0]);
                });
            }
        }

        // ---- buffers the resource thread has made, whose data waits for the frame

        /**
         * An own resource creator, as much of it as the frame's copies use, with two own buffers. FO4VR has the same members 0x4C0 before the
         * flat games'.
         */
        class Copier
        {
        public:
            explicit Copier(ID3D11Device* a_device)
                : _between(makeBuffer(a_device, { .ByteWidth = 0x10000,
                                                    .Usage = D3D11_USAGE_DYNAMIC,
                                                    .BindFlags = D3D11_BIND_VERTEX_BUFFER,
                                                    .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE,
                                                    .MiscFlags = 0,
                                                    .StructureByteStride = 0 }))
            {
                at<ID3D11Buffer*>(_memory.get(), _list + 0x10) = _between.Get();
            }

            /**
             * Puts both buffers in the list, with their data and the places in their graphics objects it goes to.
             */
            bool fill(ID3D11Device* a_device)
            {
                for (std::size_t i = 0; i < _data.size(); ++i) {
                    auto& buffer = *_buffers[i];
                    _objects[i] = makeBuffer(a_device,
                        { .ByteWidth = SIZE, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER, .CPUAccessFlags = 0, .MiscFlags = 0, .StructureByteStride = 0 });
                    if (!_objects[i]) {
                        return false;
                    }
                    for (std::size_t j = 0; j < _data[i].size(); ++j) {
                        _data[i][j] = static_cast<std::uint32_t>(0xBE0000 + i * 0x100 + j);
                    }
                    buffer.buffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(_objects[i].Get());
                    buffer.data = _data[i].data();
                    buffer.dataSize = static_cast<std::uint32_t>(sizeof(_data[i]) / (i + 1));
                    buffer.dataOffset = static_cast<std::uint32_t>(0x20 * (i + 1));
                    buffer.refCount = HOLDERS;
                    buffer.pendingCopy = true;
                }
                _buffers[0]->next = &*_buffers[1];
                at<void*>(_memory.get(), _list) = &*_buffers[0];
                at<void*>(_memory.get(), _list + 0x8) = &_buffers[1]->next;
                return _between != nullptr;
            }

            /**
             * What is wrong after the copies, or nothing: each object has its data at its place, and the list is empty.
             */
            std::string wrong(const Frame& a_frame)
            {
                for (std::size_t i = 0; i < _data.size(); ++i) {
                    const auto& buffer = *_buffers[i];
                    const auto now = read(a_frame, _objects[i].Get());
                    const bool there = now.size() == SIZE && std::memcmp(now.data() + buffer.dataOffset, _data[i].data(), buffer.dataSize) == 0;
                    if (!there || buffer.pendingCopy || buffer.refCount != HOLDERS - 1 || buffer.next) {
                        return std::format("buffer {}: its data is there {}, waits {}, {} references", i, there, static_cast<bool>(buffer.pendingCopy), buffer.refCount);
                    }
                }
                const bool empty = !at<void*>(_memory.get(), _list) && at<void*>(_memory.get(), _list + 0x8) == _memory.get() + _list;
                return empty && at<std::uint32_t>(_memory.get(), _list + LOCK) == 0 ? std::string() : "the list isn't empty, or still locked";
            }

            RE::BSD3DResourceCreator* operator->()
            {
                return reinterpret_cast<RE::BSD3DResourceCreator*>(_memory.get());
            }

            void lock(const bool a_locked)
            {
                at<std::uint32_t>(_memory.get(), _list + LOCK) = a_locked ? 1 : 0;
            }

            [[nodiscard]] bool waits()
            {
                return at<void*>(_memory.get(), _list) == &*_buffers[0] && _buffers[0]->pendingCopy;
            }

        private:
            static constexpr std::uint32_t SIZE = 0x100;
            static constexpr std::uint32_t HOLDERS = 5;
            static constexpr std::size_t LOCK = 0x30;
            std::size_t _list = REL::Module::IsVR() ? 0x98C70 : 0x99130;
            std::unique_ptr<std::byte[]> _memory = std::make_unique<std::byte[]>(0x99200);
            ComPtr<ID3D11Buffer> _between;
            std::array<Blank<RE::BSGraphics::Buffer>, 2> _buffers;
            std::array<ComPtr<ID3D11Buffer>, 2> _objects;
            std::array<std::array<std::uint32_t, 8>, 2> _data{};
        };

        /**
         * Two buffers wait for their data. Both functions copy it, but Flush leaves it when another thread has the list.
         */
        void judgeCopies(Checks& a_tally, const Frame& a_frame)
        {
            constexpr auto FLUSH = "BSD3DResourceCreator::Flush";
            constexpr auto FRAME = "BSD3DResourceCreator::FrameUpdate";
            auto* context = reinterpret_cast<REX::W32::ID3D11DeviceContext*>(a_frame.context);
            Copier own(a_frame.device);
            if (!own.fill(a_frame.device)) {
                return a_tally.leave({ FLUSH, FRAME }, "the buffers can't be made");
            }
            own.lock(true);
            own->Flush(context);
            a_tally.check(FLUSH, own.waits(), "a list that another thread has is copied");
            own.lock(false);
            own->Flush(context);
            auto wrong = own.wrong(a_frame);
            a_tally.check(FLUSH, wrong.empty(), wrong.c_str());
            if (own.fill(a_frame.device)) {
                own->FrameUpdate(context);
                wrong = own.wrong(a_frame);
                a_tally.check(FRAME, wrong.empty(), wrong.c_str());
            }
        }

        // ---- textures

        constexpr std::uint32_t SIDE = 8;
        using Texels = std::array<std::uint32_t, std::size_t{ SIDE } * SIDE>;
        constexpr std::size_t ROW = SIDE * sizeof(std::uint32_t);

        ComPtr<ID3D11Texture2D> makeTexture(ID3D11Device* a_device, const D3D11_USAGE a_usage, const UINT a_access)
        {
            const D3D11_TEXTURE2D_DESC desc{ .Width = SIDE,
                .Height = SIDE,
                .MipLevels = 1,
                .ArraySize = 1,
                .Format = DXGI_FORMAT_R32_UINT,
                .SampleDesc = { .Count = 1, .Quality = 0 },
                .Usage = a_usage,
                .BindFlags = a_usage == D3D11_USAGE_STAGING ? 0U : D3D11_BIND_SHADER_RESOURCE,
                .CPUAccessFlags = a_access,
                .MiscFlags = 0 };
            ComPtr<ID3D11Texture2D> made;
            a_device->CreateTexture2D(&desc, nullptr, &made);
            return made;
        }

        Texels texels(const Frame& a_frame, ID3D11Texture2D* a_texture)
        {
            Texels all{};
            const auto copy = makeTexture(a_frame.device, D3D11_USAGE_STAGING, D3D11_CPU_ACCESS_READ);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (copy) {
                a_frame.context->CopyResource(copy.Get(), a_texture);
                if (SUCCEEDED(a_frame.context->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
                    for (std::size_t y = 0; y < SIDE; ++y) {
                        std::memcpy(&all[y * SIDE], static_cast<const std::byte*>(mapped.pData) + y * mapped.RowPitch, ROW);
                    }
                    a_frame.context->Unmap(copy.Get(), 0);
                }
            }
            return all;
        }

        /**
         * An own texture is written through the engine's Map and reaches the graphics card with UnmapTexture. Then a part of it goes to the
         * same place of another one: the first of CopyTexture's two textures is the one it comes from.
         */
        void judgeTextures(Checks& a_tally, const Frame& a_frame)
        {
            constexpr auto UNMAP = "BSGraphics::Renderer::UnmapTexture";
            constexpr auto COPY = "BSGraphics::Renderer::CopyTexture";
            constexpr std::uint32_t BEFORE = 7;
            const auto from = makeTexture(a_frame.device, D3D11_USAGE_DYNAMIC, D3D11_CPU_ACCESS_WRITE);
            const auto to = makeTexture(a_frame.device, D3D11_USAGE_DEFAULT, 0);
            if (!from || !to) {
                return a_tally.leave({ UNMAP, COPY }, "the textures can't be made");
            }
            Texels old{};
            old.fill(BEFORE);
            a_frame.context->UpdateSubresource(to.Get(), 0, nullptr, old.data(), static_cast<UINT>(ROW), 0);

            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            Blank<RE::BSGraphics::Texture> source;
            Blank<RE::BSGraphics::Texture> target;
            source->texture = reinterpret_cast<REX::W32::ID3D11Texture2D*>(from.Get());
            target->texture = reinterpret_cast<REX::W32::ID3D11Texture2D*>(to.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (!renderer->MapTexture(&*source, REX::W32::D3D11_MAP_WRITE_DISCARD, reinterpret_cast<REX::W32::D3D11_MAPPED_SUBRESOURCE&>(mapped)) || !mapped.pData) {
                return a_tally.leave({ UNMAP, COPY }, "MapTexture doesn't give the texture's memory");
            }
            Texels wanted{};
            for (std::uint32_t i = 0; i < wanted.size(); ++i) {
                wanted[i] = 1000 + i;
            }
            for (std::size_t y = 0; y < SIDE; ++y) {
                std::memcpy(static_cast<std::byte*>(mapped.pData) + y * mapped.RowPitch, &wanted[y * SIDE], ROW);
            }
            renderer->UnmapTexture(&*source);
            a_tally.check(UNMAP, texels(a_frame, from.Get()) == wanted, "what was written into the texture isn't there");

            constexpr std::uint32_t LEFT = 1;
            constexpr std::uint32_t TOP = 2;
            constexpr std::uint32_t WIDTH = 5;
            constexpr std::uint32_t HEIGHT = 3;
            renderer->CopyTexture(&*source, &*target, LEFT, TOP, WIDTH, HEIGHT);
            const auto now = texels(a_frame, to.Get());
            std::uint32_t wrong = 0;
            for (std::uint32_t i = 0; i < now.size(); ++i) {
                const auto x = i % SIDE;
                const auto y = i / SIDE;
                const bool inside = x >= LEFT && x < LEFT + WIDTH && y >= TOP && y < TOP + HEIGHT;
                wrong += now[i] == (inside ? wanted[i] : BEFORE) ? 0 : 1;
            }
            a_tally.check(COPY, wrong == 0, [&] {
                return std::format("{} of {} texels are wrong", wrong, now.size());
            });
        }

        // ---- shaders from a file

        ComPtr<ID3DBlob> compile(const std::string_view a_source, const char* a_target)
        {
            auto* module = LoadLibraryW(L"d3dcompiler_47.dll");
            auto* compiler = module ? reinterpret_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
            ComPtr<ID3DBlob> code;
            if (compiler) {
                compiler(a_source.data(), a_source.size(), "REBench", nullptr, nullptr, "main", a_target, 0, 0, &code, nullptr);
            }
            return code;
        }

        // the text a shader file's stream gives, and how far it was read
        std::vector<std::byte> t_text;
        std::size_t t_at = 0;

        std::uint32_t readText(const void*, void* a_to, const std::uint64_t a_size, std::uint64_t& a_read)
        {
            const auto size = (std::min)(static_cast<std::size_t>(a_size), t_text.size() - t_at);
            std::memcpy(a_to, t_text.data() + t_at, size);
            t_at += size;
            a_read = size;
            return 0;
        }

        /**
         * A stream over the bench's own text: the engine's reader has the resource's stream at 08, and whether the last read went well at 10.
         */
        class ShaderFile
        {
        public:
            static constexpr std::uint32_t MAGIC = 0x11223344;

            explicit ShaderFile(ID3DBlob* a_code)
                : _code(a_code)
            {
                constexpr std::size_t READ = 6;
                _stream.answer(READ, &readText);
                at<void*>(_reader.data(), 0x8) = _stream.as<void>();
                for (std::size_t i = 0; i < _table.size(); ++i) {
                    _table[i] = static_cast<std::int8_t>(i + 3);
                }
            }

            /**
             * Starts the text anew: the magic number, the size, the ID, the description, the table of constants, how many numbers each
             * group of constants has, and the code.
             */
            RE::BSIStream* open(const std::uint32_t a_magic, const bool a_good)
            {
                constexpr std::array<std::uint8_t, 4> COUNTS{ 5, 0, 9, 0 };
                t_text.clear();
                t_at = 0;
                const auto add = [](const void* a_from, const std::size_t a_size) {
                    const auto* bytes = static_cast<const std::byte*>(a_from);
                    t_text.insert(t_text.end(), bytes, bytes + a_size);
                };
                const auto size = static_cast<std::uint32_t>(_code->GetBufferSize());
                add(&a_magic, sizeof(a_magic));
                add(&size, sizeof(size));
                add(&ID, sizeof(ID));
                add(&DESC, sizeof(DESC));
                add(_table.data(), _table.size());
                add(COUNTS.data(), COUNTS.size());
                add(_code->GetBufferPointer(), size);
                at<bool>(_reader.data(), 0x10) = a_good;
                return reinterpret_cast<RE::BSIStream*>(_reader.data());
            }

            /**
             * What is wrong with a shader made from the text, or nothing. A group of constants has their number in place of its buffer for
             * now, and one that is empty has memory that nobody reads.
             */
            template <class Interface, class Shader>
            std::string wrong(const Shader* a_shader) const
            {
                if (!a_shader || !a_shader->shader) {
                    return "there is no shader";
                }
                ComPtr<Interface> found;
                reinterpret_cast<IUnknown*>(a_shader->shader)->QueryInterface(IID_PPV_ARGS(&found));
                const bool code = std::memcmp(a_shader + 1, _code->GetBufferPointer(), _code->GetBufferSize()) == 0;
                const bool table = std::ranges::equal(_table, a_shader->constantTable);
                const auto& groups = a_shader->constantBuffers;
                const bool constants = at<std::uint64_t>(&groups[0], 0) == 5 && at<std::uint64_t>(&groups[1], 0) == 0 && groups[1].data && at<std::uint64_t>(&groups[2], 0) == 9;
                const bool numbers = a_shader->id == ID && a_shader->shaderDesc == DESC && a_shader->byteCodeSize == _code->GetBufferSize();
                if (found && code && table && constants && numbers) {
                    return {};
                }
                return std::format("of its kind {}, its code {}, its table {}, its constants {}, ID {:#x}, description {:#x}, {} bytes",
                    found != nullptr,
                    code,
                    table,
                    constants,
                    a_shader->id,
                    a_shader->shaderDesc,
                    a_shader->byteCodeSize);
            }

        private:
            static constexpr std::uint32_t ID = 0xBE01;
            static constexpr std::uint64_t DESC = 0x1122334455667788;
            ID3DBlob* _code;
            std::array<std::int8_t, 32> _table{};
            Fake<0x40, 0x20> _stream;
            alignas(8) std::array<std::byte, 0x20> _reader{};
        };

        /**
         * Runs a compute shader once and reads what it wrote, four numbers. What was bound before goes back.
         */
        std::vector<std::byte> dispatch(const Frame& a_frame, ID3D11ComputeShader* a_shader)
        {
            const auto target = makeBuffer(a_frame.device,
                { .ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .CPUAccessFlags = 0, .MiscFlags = 0, .StructureByteStride = 0 });
            D3D11_UNORDERED_ACCESS_VIEW_DESC desc{};
            desc.Format = DXGI_FORMAT_R32_UINT;
            desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            desc.Buffer.NumElements = 4;
            ComPtr<ID3D11UnorderedAccessView> view;
            if (!target || FAILED(a_frame.device->CreateUnorderedAccessView(target.Get(), &desc, &view))) {
                return {};
            }
            auto* context = a_frame.context;
            ComPtr<ID3D11ComputeShader> shaderBefore;
            ComPtr<ID3D11UnorderedAccessView> viewBefore;
            context->CSGetShader(&shaderBefore, nullptr, nullptr);
            context->CSGetUnorderedAccessViews(0, 1, &viewBefore);
            context->CSSetShader(a_shader, nullptr, 0);
            context->CSSetUnorderedAccessViews(0, 1, view.GetAddressOf(), nullptr);
            context->Dispatch(1, 1, 1);
            context->CSSetUnorderedAccessViews(0, 1, viewBefore.GetAddressOf(), nullptr);
            context->CSSetShader(shaderBefore.Get(), nullptr, 0);
            return read(a_frame, target.Get());
        }

        /**
         * A vertex shader and a compute shader from texts of the bench's own; the second one runs and writes what it was written to.
         */
        void judgeShaders(Checks& a_tally, const Frame& a_frame)
        {
            constexpr auto VERTEX = "BSGraphics::Renderer::CreateVertexShaderFromStream";
            constexpr auto COMPUTE = "BSGraphics::Renderer::CreateComputeShaderFromStream";
            constexpr auto MAGIC = ShaderFile::MAGIC;
            const auto vertexCode = compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id, 0, 0, 1); }", "vs_5_0");
            const auto computeCode =
                compile("RWBuffer<uint> target : register(u0); [numthreads(4, 1, 1)] void main(uint3 id : SV_DispatchThreadID) { target[id.x] = id.x * 3 + 41; }", "cs_5_0");
            if (!vertexCode || !computeCode) {
                return a_tally.leave({ VERTEX, COMPUTE }, "d3dcompiler_47.dll didn't compile the shaders");
            }
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            const auto release = [](auto* a_shader) {
                // the code stays in the engine's pool, as each shader's does
                if (a_shader && a_shader->shader) {
                    reinterpret_cast<IUnknown*>(a_shader->shader)->Release();
                }
            };
            ShaderFile vertexFile(vertexCode.Get());
            auto* vertex = renderer->CreateVertexShaderFromStream(vertexFile.open(MAGIC, true));
            auto wrong = vertexFile.wrong<ID3D11VertexShader>(vertex);
            a_tally.check(VERTEX, wrong.empty(), wrong.c_str());
            release(vertex);
            const bool noVertex =
                !renderer->CreateVertexShaderFromStream(vertexFile.open(MAGIC + 1, true)) && !renderer->CreateVertexShaderFromStream(vertexFile.open(MAGIC, false));
            a_tally.check(VERTEX, noVertex, "a text that is no shader, or a stream that isn't good, gives a shader");

            ShaderFile computeFile(computeCode.Get());
            auto* made = renderer->CreateComputeShaderFromStream(computeFile.open(MAGIC, true));
            wrong = computeFile.wrong<ID3D11ComputeShader>(made);
            a_tally.check(COMPUTE, wrong.empty(), wrong.c_str());
            if (wrong.empty()) {
                const auto now = dispatch(a_frame, reinterpret_cast<ID3D11ComputeShader*>(made->shader));
                a_tally.check(COMPUTE, numberAt(now, 0) == 41 && numberAt(now, 3) == 50, [&] {
                    return std::format("the shader writes {} and {}, not 41 and 50", numberAt(now, 0), numberAt(now, 3));
                });
            }
            release(made);
            const bool noCompute =
                !renderer->CreateComputeShaderFromStream(computeFile.open(MAGIC + 1, true)) && !renderer->CreateComputeShaderFromStream(computeFile.open(MAGIC, false));
            a_tally.check(COMPUTE, noCompute, "a text that is no shader, or a stream that isn't good, gives a shader");
            t_text = {};
        }

        // ---- the depth states

        bool sameSide(const D3D11_DEPTH_STENCILOP_DESC& a_one, const D3D11_DEPTH_STENCILOP_DESC& a_other)
        {
            return a_one.StencilFailOp == a_other.StencilFailOp && a_one.StencilDepthFailOp == a_other.StencilDepthFailOp && a_one.StencilPassOp == a_other.StencilPassOp &&
                   a_one.StencilFunc == a_other.StencilFunc;
        }

        bool sameState(ID3D11DepthStencilState* a_one, ID3D11DepthStencilState* a_other)
        {
            if (!a_one || !a_other) {
                return false;
            }
            D3D11_DEPTH_STENCIL_DESC one{};
            D3D11_DEPTH_STENCIL_DESC other{};
            a_one->GetDesc(&one);
            a_other->GetDesc(&other);
            const bool stencil = !one.StencilEnable || (one.StencilReadMask == other.StencilReadMask && one.StencilWriteMask == other.StencilWriteMask &&
                                                           sameSide(one.FrontFace, other.FrontFace) && sameSide(one.BackFace, other.BackFace));
            return one.DepthEnable == other.DepthEnable && one.DepthWriteMask == other.DepthWriteMask && one.DepthFunc == other.DepthFunc &&
                   one.StencilEnable == other.StencilEnable && stencil;
        }

        /**
         * The renderer's table of depth states, 7 ways to test the depth by the ways to use the stencil, is emptied and filled anew: each
         * state is what it was, and the seven test the depth as they should. The game's own states go back.
         */
        void judgeDepthStates(Checks& a_tally)
        {
            constexpr auto BINDING = "BSGraphics::CreateDepthStencilStateObjects";
            constexpr std::size_t DEPTH_MODES = 7;
            const std::size_t stencilModes = REL::Module::IsVR() ? 0x2B : 0x27;
            const std::size_t count = DEPTH_MODES * stencilModes;
            static const REL::Relocation<ID3D11DepthStencilState**> table{ REL::VariantID(969201, 2704436, 0x6233D80) };
            const std::vector before(table.get(), table.get() + count);
            if (std::ranges::find(before, nullptr) != before.end()) {
                return a_tally.leave({ BINDING }, "the renderer's table has gaps");
            }
            std::fill_n(table.get(), count, nullptr);
            RE::BSGraphics::CreateDepthStencilStateObjects();
            const std::vector now(table.get(), table.get() + count);
            std::ranges::copy(before, table.get());
            std::size_t wrong = 0;
            for (std::size_t i = 0; i < count; ++i) {
                wrong += sameState(now[i], before[i]) ? 0 : 1;
                if (now[i]) {
                    now[i]->Release();
                }
            }
            a_tally.check(BINDING, wrong == 0, [&] {
                return std::format("{} of {} states aren't the ones that were there", wrong, count);
            });

            // of each depth mode from the second on: the test, and whether the depth is written
            constexpr std::array<std::pair<D3D11_COMPARISON_FUNC, bool>, DEPTH_MODES - 1> TESTS{ { { D3D11_COMPARISON_LESS_EQUAL, false },
                { D3D11_COMPARISON_ALWAYS, true },
                { D3D11_COMPARISON_LESS_EQUAL, true },
                { D3D11_COMPARISON_EQUAL, false },
                { D3D11_COMPARISON_GREATER_EQUAL, false },
                { D3D11_COMPARISON_GREATER, false } } };
            for (std::size_t mode = 0; mode < DEPTH_MODES; ++mode) {
                D3D11_DEPTH_STENCIL_DESC desc{};
                before[mode * stencilModes]->GetDesc(&desc);
                const bool writes = desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
                const bool holds = mode == 0 ? !desc.DepthEnable : desc.DepthEnable && desc.DepthFunc == TESTS[mode - 1].first && writes == TESTS[mode - 1].second;
                a_tally.check(BINDING, holds && !desc.StencilEnable, [&] {
                    return std::format("depth mode {}: on {}, function {}, writes {}, stencil {}",
                        mode,
                        desc.DepthEnable,
                        std::to_underlying(desc.DepthFunc),
                        writes,
                        desc.StencilEnable);
                });
            }
        }

        // ---- the viewport

        /**
         * With the current target set to two of the game's in turn, and dynamic resolution at a half and a quarter: the viewport is the
         * camera's part of the whole target all the same.
         */
        void judgeViewport(Checks& a_tally)
        {
            constexpr auto BINDING = "BSGraphics::RenderTargetManager::SetCurrentViewportForceToRenderTargetDimensions";
            constexpr std::uint32_t VIEWPORT_CHANGED = 2;
            using Manager = RE::BSGraphics::RenderTargetManager;
            auto* manager = Manager::GetSingleton();
            auto& state = RE::BSGraphics::GetCurrentContext()->shadowState;
            const auto port = state.GetViewData()->viewPort;
            const Swapped width(manager->GetMember(&Manager::dynamicWidthRatio), 0.5F);
            const Swapped height(manager->GetMember(&Manager::dynamicHeightRatio), 0.25F);
            const Swapped cube(state.cubeMapRenderTarget, -1);
            // the logical target whose size counts
            const Swapped target(state.unk084[0], 1);
            const Swapped viewport(state.viewport, state.viewport);
            const Swapped dirty(state.dirty, state.dirty);
            for (const std::int32_t logical : { 1, 3 }) {
                const auto platform = manager->GetPlatformTargetFromRenderTarget(logical);
                auto* texture = reinterpret_cast<ID3D11Texture2D*>(platform < 100 ? RE::BSGraphics::RendererData::GetSingleton()->renderTargets[platform].texture : nullptr);
                if (!texture) {
                    a_tally.leave({ BINDING }, std::format("target {} has no texture", logical));
                    continue;
                }
                D3D11_TEXTURE2D_DESC desc{};
                texture->GetDesc(&desc);
                state.unk084[0] = logical;
                std::memset(&state.viewport, 0, sizeof(state.viewport));
                state.dirty = 0;
                Manager::SetCurrentViewportForceToRenderTargetDimensions();
                const auto wide = static_cast<float>(desc.Width);
                const auto high = static_cast<float>(desc.Height);
                const std::array wanted{ port.left * wide, (1.0F - port.top) * high, (port.right - port.left) * wide, (port.top - port.bottom) * high };
                const auto now = readAt<std::array<float, 4>>(&state.viewport, 0);
                a_tally.check(BINDING, sameNumbers(now, wanted) && state.dirty == VIEWPORT_CHANGED && now[2] > 0.0F, [&] {
                    return std::format("target {} of {} by {}: the viewport is {}, not {}", logical, desc.Width, desc.Height, numbers(now), numbers(wanted));
                });
            }
        }

        struct State
        {
            Checks tally;
            bool drawn = false;
        };

        Step ownGraphics(Context& ctx)
        {
            auto& state = ctx.state<State>();
            if (!state.drawn) {
                auto step = re::runInDrawPass(ctx, [&state](const Frame& a_frame) -> std::optional<std::string> {
                    judgeStructured(state.tally, a_frame);
                    judgeCopies(state.tally, a_frame);
                    judgeTextures(state.tally, a_frame);
                    judgeShaders(state.tally, a_frame);
                    judgeDepthStates(state.tally);
                    judgeViewport(state.tally);
                    return std::nullopt;
                });
                if (step.outcome != Step::Outcome::Pass) {
                    return step;
                }
                state.drawn = true;
            }
            return state.tally.result(ctx);
        }

        REBENCH_PROBE("R44", "own-graphics", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 300,
                .description = "own buffers, textures and shaders get what the renderer is given for them, the depth states are made as they were, and the viewport takes the "
                               "whole target",
            },
            ownGraphics);

        // ---- a view the resource thread makes

        struct Asked
        {
            ComPtr<ID3D11Buffer> object;
            RE::BSGraphics::Buffer* buffer = nullptr;
        };

        /**
         * An own buffer without a shader view is given to AddSRVToCreate: some frames later it has a view of its raw data, from its offset on,
         * and nothing waits any more.
         */
        Step askedView(Context& ctx)
        {
            constexpr std::uint32_t LONGEST = 200;
            constexpr std::uint32_t OFFSET = 64;
            constexpr std::uint32_t SIZE = 128;
            auto& state = ctx.state<Asked>();
            auto* data = RE::BSGraphics::RendererData::GetSingleton();
            if (!state.buffer) {
                state.object = makeBuffer(reinterpret_cast<ID3D11Device*>(data->device),
                    { .ByteWidth = 256,
                        .Usage = D3D11_USAGE_DEFAULT,
                        .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                        .CPUAccessFlags = 0,
                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
                        .StructureByteStride = 0 });
                if (!state.object) {
                    return Step::fail("the buffer can't be made");
                }
                // on the heap, and left there when the thread never comes to it: it would write into what is there then
                state.buffer = new RE::BSGraphics::Buffer{};
                state.buffer->buffer = reinterpret_cast<REX::W32::ID3D11Buffer*>(state.object.Get());
                state.buffer->dataOffset = OFFSET;
                state.buffer->maxDataSize = SIZE;
                state.buffer->dataSize = SIZE;
                state.buffer->refCount = 2;
                // the queue holds no reference of its own: this one goes only once the thread is done with the buffer
                state.object->AddRef();
                data->resourceCreator->AddSRVToCreate(state.buffer);
                return state.buffer->requestEventToWait ? Step::next() : Step::fail("the buffer gets no event to wait for");
            }
            const auto waiting = at<std::uint32_t>(&state.buffer->pendingRequests, 0);
            if (waiting != 0) {
                return ctx.frame() < LONGEST ? Step::next() : Step::fail(std::format("{} requests still wait", waiting));
            }
            ComPtr<ID3D11ShaderResourceView> view;
            view.Attach(reinterpret_cast<ID3D11ShaderResourceView*>(state.buffer->shaderResource));
            const auto acquired = at<std::uint32_t>(&state.buffer->SRAcquire, 0);
            delete std::exchange(state.buffer, nullptr);
            state.object->Release();
            D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
            ComPtr<ID3D11Resource> of;
            if (view) {
                view->GetDesc(&desc);
                view->GetResource(&of);
            }
            const bool isIts = of && of.Get() == state.object.Get();
            const bool holds = isIts && desc.Format == DXGI_FORMAT_R32_TYPELESS && desc.ViewDimension == D3D11_SRV_DIMENSION_BUFFEREX && desc.BufferEx.FirstElement == OFFSET / 4 &&
                               desc.BufferEx.NumElements == SIZE / 4 && acquired == 1;
            Checks tally;
            tally.check("BSD3DResourceCreator::AddSRVToCreate", holds, [&] {
                return std::format("a view of the buffer {}, format {}, from {} on {} numbers, acquired {} times",
                    isIts,
                    std::to_underlying(desc.Format),
                    desc.BufferEx.FirstElement,
                    desc.BufferEx.NumElements,
                    acquired);
            });
            return tally.result(ctx);
        }

        REBENCH_PROBE("R44", "own-view", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 300,
                .description = "AddSRVToCreate has the resource thread make a shader view of an own buffer, from the buffer's offset on and of its size",
            },
            askedView);
    }
}
