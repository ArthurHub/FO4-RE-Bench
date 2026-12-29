// What the engine's own calls change in faces, and in the buffers and textures that are made and read while the game runs.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <utility>

#include <d3d11.h>

#include "RE/Bethesda/Archive2.h"
#include "RE/Bethesda/BGSCharacterTint.h"
#include "RE/Bethesda/BSD3DResourceCreator.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSTextureStreamer.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiTexture.h"
#include "RE/NetImmerse/NiUpdateData.h"

#include "core/probes/R42_common.h"

namespace re_bench::probe::r42
{
    namespace
    {
        // ---- faces

        using TintEntry = RE::BGSCharacterTint::Entry;

        const TintEntry* tintOf(const RE::BGSCharacterTint::Entries* a_entries, const std::uint16_t a_id)
        {
            for (const auto* entry : a_entries->entriesA) {
                // the ID of the template entry it is made from
                if (entry && at<std::uint16_t>(entry, 0x10) == a_id) {
                    return entry;
                }
            }
            return nullptr;
        }

        Rows faceRows()
        {
            return {
                row(
                    "BGSCharacterTint::Entries::SetEntryData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* entries = arg<RE::BGSCharacterTint::Entries>(a_call, 0);
                        const auto id = number<std::uint16_t>(a_call, 2);
                        const auto* entry = tintOf(entries, id);
                        const std::uint32_t before = entry ? 1U + at<std::uint8_t>(entry, 0x12) : 0U;
                        return [entries, id, before](const Call& a_done, EffectTally& a_tally) {
                            const float strength = a_done.floats[0];
                            const auto* now = tintOf(entries, id);
                            if (!now) {
                                // a strength or a color that is the template's own has no entry
                                return;
                            }
                            // the strength is kept in hundredths, and a mask that is only on or off has all of them
                            const auto kept = at<std::uint8_t>(now, 0x12);
                            a_tally.check(kept == static_cast<std::uint8_t>(strength * 100.0F) || (kept == 100 && strength > 0.0F), [&] {
                                return std::format("the entry {} keeps {} hundredths of the strength {:.3f}", id, kept, strength);
                            });
                            const auto color = number<std::uint32_t>(a_done, 4);
                            const auto name = className(now);
                            a_tally.check(!name.contains("Palette") || at<std::uint32_t>(now, 0x18) == color, [&] {
                                return std::format("the entry {} keeps another color than {:#x}", id, color);
                            });
                            if (before != 1U + kept) {
                                a_tally.changed();
                            }
                        };
                    },
                    re::WatchShape::ThreeIntsFloat),
                row("BSFaceGenNiNode::UpdateMorphing",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* face = arg<RE::BSFaceGenNiNode>(a_call, 0);
                        const auto* data = face->faceGenAnimationData;
                        // without bit 2 of the face's flags its animation makes no step, and without a request the whole call may be left out
                        const bool asked = data && (data->forceUpdate || (at<std::uint8_t>(arg<void>(a_call, 1), 0x10) & 1) != 0);
                        if (!asked || (face->faceGenFlags & 4) == 0 || face->GetAppCulled()) {
                            return {};
                        }
                        const auto shown = [data] {
                            return std::to_array(data->currentMorphs);
                        };
                        return [face, data, shown, before = shown(), time = at<float>(arg<RE::NiUpdateData>(a_call, 1), 0)](const Call&, EffectTally& a_tally) {
                            a_tally.check(!differs(face->lastTime, time) && !data->forceUpdate,
                                "the face has another time than the update's, or its animation still waits for a step");
                            // a blink, a word or another emotion
                            if (!std::ranges::equal(before, shown(), [](const float a_one, const float a_other) {
                                    return !differs(a_one, a_other);
                                })) {
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSFaceGenNiNode::UpdateAllChildrenMorphData",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* face = arg<RE::BSFaceGenNiNode>(a_call, 0);
                        if ((face->faceGenFlags & 1) == 0) {
                            return {};
                        }
                        return [face](const Call&, EffectTally& a_tally) {
                            // a head without a shape that has morphs leaves the flag for later
                            if ((face->faceGenFlags & 1) == 0) {
                                a_tally.check(true, "");
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSFaceGenUtils::PrepareHeadPart",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* head = arg<RE::BSFaceGenNiNode>(a_call, 0);
                        const auto* part = arg<RE::BGSHeadPart>(a_call, 1);
                        if (!part) {
                            return {};
                        }
                        const auto named = [head, part] {
                            std::size_t found = 0;
                            for (const auto& child : head->children) {
                                found += child && child->name == part->formEditorID ? 1 : 0;
                            }
                            return found;
                        };
                        const auto held = [head] {
                            std::size_t found = 0;
                            for (const auto& child : head->children) {
                                found += child ? 1 : 0;
                            }
                            return found;
                        };
                        return [held, named, before = held(), same = named()](const Call&, EffectTally& a_tally) {
                            const auto now = held();
                            a_tally.check(now == before || now == before + 1, [&] {
                                return std::format("the head has {} children after {}", now, before);
                            });
                            if (now == before + 1) {
                                a_tally.check(named() == same + 1, "the new child doesn't have the head part's name");
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        // ---- buffers and textures

        using Buffer = RE::BSGraphics::Buffer;
        using Texture = RE::BSGraphics::Texture;

        D3D11_TEXTURE2D_DESC describe(const Texture* a_texture)
        {
            D3D11_TEXTURE2D_DESC desc{};
            if (a_texture && a_texture->texture) {
                reinterpret_cast<ID3D11Texture2D*>(a_texture->texture)->GetDesc(&desc);
            }
            return desc;
        }

        Rows bufferRows()
        {
            return {
                row("BSD3DResourceCreator::AddBufferToCreate", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* buffer = reinterpret_cast<const Buffer*>(a_done.result);
                    if (!buffer) {
                        a_tally.check(false, "no buffer is returned");
                        return;
                    }
                    // whole numbers of four bytes for the size at 0C of the request, and the request holds the buffer until the resource thread has made it
                    const auto asked = at<std::uint32_t>(arg<void>(a_done, 1), 0xC);
                    a_tally.check(buffer->dataSize == ((asked + 3) & ~3U) && buffer->refCount >= 1, [&] {
                        return std::format("the buffer has {} bytes for {} and {} references", buffer->dataSize, asked, buffer->refCount);
                    });
                    a_tally.changed();
                })),
                row("BSD3DResourceCreator::CreateBufferRequested",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        // the request starts with the buffer; one that only the queue still holds isn't made
                        const auto* buffer = *arg<const Buffer*>(a_call, 1);
                        if (!buffer || buffer->refCount <= 1 || buffer->buffer) {
                            return {};
                        }
                        return [buffer, holders = buffer->refCount](const Call&, EffectTally& a_tally) {
                            auto* made = reinterpret_cast<ID3D11Buffer*>(buffer->buffer);
                            if (!made && buffer->refCount + 1 < holders) {
                                // its other holder let it go before the call looked
                                return;
                            }
                            a_tally.check(made != nullptr, "the buffer has no Direct3D buffer");
                            if (made) {
                                D3D11_BUFFER_DESC desc{};
                                made->GetDesc(&desc);
                                a_tally.check(desc.ByteWidth >= buffer->dataSize, [&] {
                                    return std::format("{} bytes are made for {}", desc.ByteWidth, buffer->dataSize);
                                });
                                a_tally.changed();
                            }
                        };
                    }),
                row("BSD3DResourceCreator::CreateSRVRequested",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* texture = arg<Texture>(a_call, 1);
                        if (texture->srv || texture->refCount <= 1 || !texture->texture) {
                            return {};
                        }
                        return [texture, holders = texture->refCount](const Call&, EffectTally& a_tally) {
                            if (!texture->srv && texture->refCount + 1 < holders) {
                                // its other holder let it go before the call looked
                                return;
                            }
                            a_tally.check(texture->srv != nullptr, "the texture has no shader view");
                            a_tally.changed();
                        };
                    }),
                row("BSD3DResourceCreator::ReleaseBufferRequested",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* buffer = arg<Buffer>(a_call, 1);
                        const bool had = buffer->shaderResource || buffer->unorderedAccess || buffer->data;
                        return [buffer, had](const Call&, EffectTally& a_tally) {
                            // the memory is a pool's: only the first pointer of a free block is written again, and a block with holders is a new buffer
                            if (buffer->refCount != 0) {
                                return;
                            }
                            a_tally.check(!buffer->shaderResource && !buffer->unorderedAccess && !buffer->data, "the buffer keeps a view or its data");
                            if (had) {
                                a_tally.changed();
                            }
                        };
                    }),
            };
        }

        /**
         * Whether a texture's file is to be read to its last chunk, into no buffer yet, with the number, the count and the sizes of its chunks.
         */
        bool readsChunks(const RE::BSTextureStreamer::ChunkReadDesc* a_read, RE::BSTextureStreamer::TextureDescHeader* a_file)
        {
            const std::uint32_t chunks = a_file->GetChunkCount();
            if (a_read->buffer || a_read->chunkCount != chunks || a_read->dataFileIndex != a_file->GetDataFileIndex() || a_read->lastChunk + 1U != chunks) {
                return false;
            }
            for (std::uint32_t i = 0; i < chunks; ++i) {
                if (a_read->sizes[i] != a_file->QChunkA()[i].uncompressedSize) {
                    return false;
                }
            }
            return true;
        }

        /**
         * Whether a texture may start with its smaller mips: one of several chunks, 512 wide or high and no cube, where the call and the game's
         * switch for it allow that.
         */
        bool startsSmaller(const RE::BSGraphics::TextureHeader& a_file, const std::uint32_t a_chunks, const bool a_allowed)
        {
            constexpr std::uint8_t CUBE = 1;
            static REL::Relocation<bool*> degrading{ REL::RelocationID(830238, 2666767) };
            return a_allowed && *degrading && a_chunks > 1 && (a_file.width >= 512 || a_file.height >= 512) && a_file.mipCount != 1 && (a_file.flags & CUBE) == 0;
        }

        /**
         * Whether a mod keeps the archives' streams in arrays of its own, as Addictol does: the index counts files and has the name of none.
         */
        bool keptElsewhere(RE::BSResource::Archive2::Index* a_index)
        {
            using Index = RE::BSResource::Archive2::Index;
            const auto& names = a_index->GetMember(&Index::dataFileNameIDs);
            const auto known = (std::min<std::size_t>)(a_index->GetMember(&Index::dataFileCount), std::size(names));
            return known > 0 && std::none_of(std::begin(names), std::begin(names) + known, [](const auto& a_name) {
                return a_name != RE::BSResource::ID{};
            });
        }

        Rows textureRows()
        {
            return {
                row("BSGraphics::CreateStreamingDDSTexture", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    using Desc = RE::BSTextureStreamer::NativeDesc<RE::BSGraphics::TextureHeader>;
                    const auto* texture = *arg<Texture*>(a_done, 1);
                    if (!answer(a_done)) {
                        return;
                    }
                    // the graphics card's texture is made later, when the chunks are there
                    const auto& file = arg<Desc>(a_done, 0)->GetInfo();
                    a_tally.check(texture && texture->header.width == file.width && texture->header.height == file.height && texture->header.mipCount == file.mipCount,
                        "true is answered without a texture of the file's size and mips");
                    auto* chunks = arg<Desc>(a_done, 0);
                    const auto* read = arg<RE::BSTextureStreamer::ChunkReadDesc>(a_done, 3);
                    a_tally.check(readsChunks(read, chunks), "the chunks to be read aren't the file's");
                    const std::uint32_t count = chunks->GetChunkCount();
                    // the first chunk stays out then, and the second of four as well; the memory in use can leave out more
                    const bool smaller = startsSmaller(file, count, flag(a_done, 4));
                    const std::uint32_t least = smaller ? (count == 4 ? 2U : 1U) : 0U;
                    a_tally.check(smaller ? read->firstChunk >= least && read->firstChunk <= count : read->firstChunk == 0, [&] {
                        return std::format("it starts at chunk {} of {}, not at {}", read->firstChunk, count, least);
                    });
                    a_tally.changed();
                })),
                row("BSGraphics::Renderer::CreateTextureArrayLike", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto wanted = number<std::uint32_t>(a_done, 2);
                    const auto* made = reinterpret_cast<const Texture*>(a_done.result);
                    if (wanted == 0) {
                        a_tally.check(!made, "an array of no textures is made");
                        return;
                    }
                    const auto one = describe(arg<Texture>(a_done, 1));
                    const auto array = describe(made);
                    a_tally.check(array.ArraySize == one.ArraySize * wanted && array.Width == one.Width && array.Height == one.Height && array.Format == one.Format &&
                                      array.MipLevels == one.MipLevels,
                        [&] {
                            return std::format("the array has {} textures of {} by {}, not {} of {} by {}",
                                array.ArraySize,
                                array.Width,
                                array.Height,
                                wanted,
                                one.Width,
                                one.Height);
                        });
                    a_tally.changed();
                })),
                row("BSGraphics::Renderer::StreamingTextureUpgrade",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        const auto* texture = arg<Texture>(a_call, 1);
                        return [texture](const Call& a_done, EffectTally& a_tally) {
                            a_tally.check(*arg<Texture*>(a_done, 4) == texture, "the texture that is handed out isn't the one that was given");
                            if (!answer(a_done)) {
                                return;
                            }
                            // what the texture keeps of its file: the file's number, how many chunks, the chunks and their sizes
                            const void* file = texture->unk18;
                            const bool wide = REL::Module::IsAE();
                            const std::uint32_t index = wide ? at<std::uint16_t>(file, 4) : at<std::uint8_t>(file, 4);
                            const std::uint32_t chunks = at<std::uint8_t>(file, wide ? 6 : 5);
                            const auto* read = arg<RE::BSTextureStreamer::ChunkReadDesc>(a_done, 6);
                            a_tally.check(read->chunkCount == chunks && read->dataFileIndex == index && read->firstChunk <= read->lastChunk && read->lastChunk < chunks &&
                                              !read->buffer,
                                [&] {
                                    return std::format("chunks {} to {} of {} are to be read, and the texture has {}", read->firstChunk, read->lastChunk, read->chunkCount, chunks);
                                });
                            const std::size_t length = chunks * sizeof(RE::BSTextureStreamer::ChunkDesc);
                            a_tally.check(std::memcmp(arg<void>(a_done, 5), static_cast<const std::byte*>(file) + (wide ? 0xC : 8), length) == 0,
                                "the chunks that are handed out aren't the texture's");
                            a_tally.changed();
                        };
                    }),
                row("BSGraphics::Renderer::CreateStreamingTextureArraySlice", Needs::Change, after([](const Call& a_done, EffectTally& a_tally) {
                    if (!answer(a_done)) {
                        // 1.11.x answers false without a texture
                        a_tally.check(REL::Module::IsAE() && a_done.args[1] == 0, "false is answered with a texture");
                        return;
                    }
                    const auto* read = arg<RE::BSTextureStreamer::ChunkReadDesc>(a_done, 3);
                    a_tally.check(read->firstChunk == 0 && readsChunks(read, arg<RE::BSTextureStreamer::TextureDescHeader>(a_done, 2)), "the chunks to be read aren't the file's");
                    a_tally.changed();
                })),
                row("BSGraphics::Renderer::CreateTextureStreamData", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    using Chunk = RE::BSTextureStreamer::ChunkDesc;
                    const auto* data = reinterpret_cast<const std::byte*>(a_done.result);
                    const auto* chunks = arg<Chunk>(a_done, 1);
                    const auto* sizes = arg<std::uint32_t>(a_done, 2);
                    const auto wanted = number<std::uint32_t>(a_done, 3);
                    const auto file = number<std::uint32_t>(a_done, 4);
                    if (!data || wanted == 0) {
                        return;
                    }
                    const bool wide = REL::Module::IsAE();
                    const std::uint32_t index = wide ? readAt<std::uint16_t>(data, 4) : readAt<std::uint8_t>(data, 4);
                    const std::uint32_t made = wide ? readAt<std::uint8_t>(data, 6) : readAt<std::uint8_t>(data, 5);
                    const std::size_t first = wide ? 0xC : 8;
                    a_tally.check(readAt<std::uint32_t>(data, 0) == 1 && index == file && made == wanted, [&] {
                        return std::format("the data is of file {} with {} chunks, not {} with {}", index, made, file, wanted);
                    });
                    const auto last = wanted - 1;
                    a_tally.check(std::memcmp(data + first + last * sizeof(Chunk), chunks + last, 0x14) == 0 &&
                                      readAt<std::uint32_t>(data, first + wanted * sizeof(Chunk) + last * 4) == sizes[last],
                        "the last chunk or its size isn't what was given");
                })),
                row("NiTexture::CreateStreaming", Needs::Check, after([](const Call& a_done, EffectTally& a_tally) {
                    const auto* texture = reinterpret_cast<const RE::NiTexture*>(a_done.result);
                    const auto* name = arg<char>(a_done, 2);
                    if (!texture) {
                        return;
                    }
                    a_tally.check(className(texture) == "NiTexture" && texture->rendererTexture, "it makes no NiTexture, or one without a texture of the renderer's");
                    a_tally.check(!name || _stricmp(texture->name.c_str(), name) == 0, [&] {
                        return std::format("the texture is named {}", texture->name.c_str());
                    });
                })),
                row("BSResource::Archive2::Index::AddDataFile",
                    Needs::Change,
                    [](const Call& a_call) -> Judge {
                        auto* index = arg<RE::BSResource::Archive2::Index>(a_call, 0);
                        const auto* stream = *arg<const void*>(a_call, 1);
                        const auto place = number<std::uint32_t>(a_call, 3);
                        if (place >= 256) {
                            return {};
                        }
                        return [index, stream, place, before = index->GetMember(&RE::BSResource::Archive2::Index::dataFileCount)](const Call&, EffectTally& a_tally) {
                            if (keptElsewhere(index)) {
                                return;
                            }
                            const auto now = index->GetMember(&RE::BSResource::Archive2::Index::dataFileCount);
                            const void* kept = index->GetMember(&RE::BSResource::Archive2::Index::dataFiles)[place].get();
                            a_tally.check(kept == stream, "the stream isn't at its place in the index");
                            a_tally.check(now == before + (place == before ? 1 : 0), [&] {
                                return std::format("{} data files are {} after number {}", before, now, place);
                            });
                            a_tally.changed();
                        };
                    }),
            };
        }

        re::EffectWatches& watches()
        {
            static re::EffectWatches all(together(faceRows, bufferRows, textureRows));
            return all;
        }

        REBENCH_PROBE("R42", "looks-effects", Safety::Safe,
            {
                .kind = Kind::Load,
                .description = "what the engine's own calls change in faces, buffers and textures: run it after a town, the looks menu and a walk through several cells",
                .atLoad =
                    [] {
                        watches().install(true);
                    },
            },
            [](Context& a_ctx) -> Step {
                return watches().judge(a_ctx);
            });
    }
}
