// Functions one call and one look at a member show: the strings of a NIF's stream, a sound's speed, the sight blockers, the grid's queue,
// a light's list, a path's request and some switches.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSObjectVisibilityManager.h"
#include "RE/Bethesda/BGSTerrainManager.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSGameSound.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSPathing.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/FavoritesManager.h"
#include "RE/Bethesda/GridCellArray.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ScreenSplatter.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/TES.h"
#include "RE/Bethesda/TESAudio.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/bhkStream.h"
#include "RE/NetImmerse/NiNode.h"
#include "RE/NetImmerse/NiStream.h"

#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        // ------------------------------------------------------------------------------------------------------- a NIF's strings

        /**
         * A stream over the probe's own bytes: the two members the engine's stream has and what is written or read.
         */
        struct ByteStream
        {
            const void* const* vtable;
            std::size_t position;
            std::vector<char> bytes;
            std::size_t readAt;
        };

        std::size_t readBytes(ByteStream* a_stream, void* a_buffer, const std::size_t a_count)
        {
            const auto count = (std::min)(a_count, a_stream->bytes.size() - a_stream->readAt);
            std::memcpy(a_buffer, a_stream->bytes.data() + a_stream->readAt, count);
            a_stream->readAt += count;
            return count;
        }

        std::size_t writeBytes(ByteStream* a_stream, const void* a_buffer, const std::size_t a_count)
        {
            const auto* first = static_cast<const char*>(a_buffer);
            a_stream->bytes.insert(a_stream->bytes.end(), first, first + a_count);
            return a_count;
        }

        void doNothing(void*)
        {}

        ByteStream makeStream()
        {
            static const std::array<const void*, 7> SLOTS{
                reinterpret_cast<const void*>(&doNothing),
                reinterpret_cast<const void*>(&doNothing),
                reinterpret_cast<const void*>(&doNothing),
                reinterpret_cast<const void*>(&doNothing),
                reinterpret_cast<const void*>(&doNothing),
                reinterpret_cast<const void*>(&readBytes),
                reinterpret_cast<const void*>(&writeBytes),
            };
            return { .vtable = SLOTS.data(), .position = 0, .bytes = {}, .readAt = 0 };
        }

        std::vector<char> asWritten(const std::uint32_t a_number)
        {
            std::vector<char> bytes(sizeof(a_number));
            std::memcpy(bytes.data(), &a_number, sizeof(a_number));
            return bytes;
        }

        /**
         * A length and the letters behind it, as the format has a string.
         */
        std::vector<char> asWritten(const std::string& a_text)
        {
            auto bytes = asWritten(static_cast<std::uint32_t>(a_text.size()));
            bytes.insert(bytes.end(), a_text.begin(), a_text.end());
            return bytes;
        }

        /**
         * Strings written into and read from the probe's own bytes by a NIF stream of zeroed memory; none of these functions looks at more of
         * it than its two streams and its list of strings.
         */
        void judgeStrings(Tally& a_tally)
        {
            r38::Blank<RE::NiStream> stream;
            const auto useStream = [&](ByteStream& a_bytes) {
                stream->istr = reinterpret_cast<RE::NiBinaryStream*>(&a_bytes);
                stream->ostr = stream->istr;
            };
            // the second is longer than the buffer the engine has for the short ones
            const std::array<std::string, 3> texts{ "REBenchShort", std::string(1500, 'r'), "" };
            for (const auto& wanted : texts) {
                auto out = makeStream();
                useStream(out);
                stream->SaveCString(wanted.empty() ? nullptr : wanted.c_str());
                a_tally.check("NiStream::SaveCString", out.bytes == asWritten(wanted) && out.position == out.bytes.size(), [&] {
                    return std::format("{} bytes were written for {} letters, and {} are counted", out.bytes.size(), wanted.size(), out.position);
                });

                auto in = makeStream();
                in.bytes = asWritten(wanted);
                useStream(in);
                char* text = nullptr;
                stream->LoadCString(text);
                a_tally.check("NiStream::LoadCString", (wanted.empty() ? text == nullptr : text && wanted == text) && in.position == in.bytes.size(), [&] {
                    return std::format("{} letters became '{:.20}'", wanted.size(), text ? text : "(null)");
                });
                RE::NiFree(text);

                in.readAt = 0;
                RE::BSFixedString fixed("REBenchBefore");
                stream->LoadCStringAsFixedString(fixed);
                a_tally.check("NiStream::LoadCStringAsFixedString", wanted == fixed.c_str() && in.readAt == in.bytes.size(), [&] {
                    return std::format("{} letters became '{:.20}'", wanted.size(), fixed.c_str());
                });
            }

            std::array<RE::BSFixedString, 3> list{ RE::BSFixedString("REBenchFirst"), RE::BSFixedString("REBenchSecond"), RE::BSFixedString("REBenchThird") };
            constexpr std::size_t LIST_AT = 0x380;
            constexpr std::size_t COUNT_AT = 0x38C;
            constexpr std::uint32_t NONE = 0xFFFFFFFF;
            at<void*>(&*stream, LIST_AT) = list.data();
            at<std::uint32_t>(&*stream, COUNT_AT) = static_cast<std::uint32_t>(list.size());
            const std::array<std::pair<RE::BSFixedString, std::uint32_t>, 4> cases{ {
                { list[2], 2 },
                { list[0], 0 },
                { RE::BSFixedString(), NONE },
                { RE::BSFixedString("REBenchUnknown"), NONE },
            } };
            for (const auto& [text, index] : cases) {
                auto out = makeStream();
                useStream(out);
                stream->SaveFixedString(text);
                a_tally.check("NiStream::SaveFixedString", out.bytes == asWritten(index), [&] {
                    return std::format("'{}' isn't written as {:X}", text.c_str(), index);
                });
                auto in = makeStream();
                in.bytes = asWritten(index);
                useStream(in);
                RE::BSFixedString read("REBenchBefore");
                stream->LoadFixedString(read);
                const std::string_view wanted = index == NONE ? std::string_view() : std::string_view(text.c_str());
                a_tally.check("NiStream::LoadFixedString", wanted == read.c_str(), [&] {
                    return std::format("the number {:X} gives '{}'", index, read.c_str());
                });
            }
        }

        // ------------------------------------------------------------------------------------------------------- a sound's speed

        struct Category
        {
            const void* const* vtable;
            float frequency;
            float least;
            bool isKept;
        };

        float frequencyOf(const Category* a_category)
        {
            return a_category->frequency;
        }

        float leastOf(const Category* a_category)
        {
            return a_category->least;
        }

        bool isKept(const Category* a_category)
        {
            return a_category->isKept;
        }

        /**
         * A sound of zeroed memory: its own speed is its percentage, moved by at most its variance; the factor on it is its category's, at
         * least the category's least, and stays as it is for a sound that plays when the category says so.
         */
        void judgeSpeed(Tally& a_tally)
        {
            constexpr std::string_view OWN = "BSGameSound::CalcInitialFrequency";
            constexpr std::string_view FACTOR = "BSGameSound::UpdateFrequencyModifier";
            constexpr std::uint32_t STARTED = 1U << 8;
            r38::Blank<RE::BSGameSound> sound;
            sound->frequencyPct = 80;
            sound->CalcInitialFrequency();
            a_tally.check(OWN, isNear(sound->initialFrequency, 0.8F), [&] {
                return std::format("80 percent gave {}", sound->initialFrequency);
            });
            sound->frequencyVariancePct = 20;
            float least = 10.0F;
            float most = 0.0F;
            for (int i = 0; i < 200; ++i) {
                sound->CalcInitialFrequency();
                least = (std::min)(least, sound->initialFrequency);
                most = (std::max)(most, sound->initialFrequency);
            }
            a_tally.check(OWN, least >= 0.599F && least < 0.7F && most <= 1.001F && most > 0.9F, [&] {
                return std::format("80 percent with a variance of 20 gave {} to {}", least, most);
            });

            const auto factor = [&](const float a_wanted, const std::string_view a_about) {
                const float answered = sound->UpdateFrequencyModifier();
                a_tally.check(FACTOR, isNear(answered, a_wanted) && isNear(sound->frequencyModifier, a_wanted), [&] {
                    return std::format("{}: {} was answered and {} kept, {} expected", a_about, answered, sound->frequencyModifier, a_wanted);
                });
            };
            factor(1.0F, "no category");
            std::array<const void*, 0x20> slots{};
            slots.fill(reinterpret_cast<const void*>(&doNothing));
            slots[0x20 / 8] = reinterpret_cast<const void*>(&frequencyOf);
            slots[0x60 / 8] = reinterpret_cast<const void*>(&leastOf);
            slots[0x68 / 8] = reinterpret_cast<const void*>(&isKept);
            Category category{ .vtable = slots.data(), .frequency = 0.5F, .least = 0.25F, .isKept = false };
            sound->category = reinterpret_cast<RE::BSISoundCategory*>(&category);
            factor(0.5F, "a category at 0.5");
            category.frequency = 0.1F;
            factor(0.25F, "a category below its least");
            category.isKept = true;
            category.frequency = 0.75F;
            factor(0.75F, "a sound that hasn't started");
            sound->flags = STARTED;
            category.frequency = 0.5F;
            factor(0.75F, "a sound that has started");
        }

        // ------------------------------------------------------------------------------------------------------------ the world

        /**
         * One of the references that can block sight is taken out and put in again, with the same box.
         */
        void judgeBlockers(Tally& a_tally)
        {
            auto* manager = RE::BGSObjectVisibilityManager::GetSingleton();
            if (!manager) {
                return;
            }
            auto& boxes = manager->referenceBoxes;
            RE::NiPointer<RE::TESObjectREFR> chosen;
            for (const auto& entry : boxes) {
                chosen = entry.first.get();
                if (chosen) {
                    break;
                }
            }
            if (!chosen) {
                return;
            }
            const auto handle = chosen->GetHandle();
            const auto before = boxes.find(handle)->second;
            const auto count = boxes.size();
            manager->RemoveReference(*chosen);
            a_tally.check("BGSObjectVisibilityManager::RemoveReference", boxes.find(handle) == boxes.end() && boxes.size() == count - 1, [&] {
                return std::format("{} boxes before and {} after", count, boxes.size());
            });
            manager->AddReference(*chosen);
            const auto found = boxes.find(handle);
            const bool isBack = found != boxes.end();
            a_tally.check("BGSObjectVisibilityManager::AddReference",
                isBack && isNear(found->second.center, before.center, 0.5F) && isNear(found->second.halfExtent, before.halfExtent, 0.5F),
                [&] {
                    return isBack ? std::format("the box is at {} and was at {}", text(found->second.center), text(before.center)) : std::string("the reference isn't back");
                });
        }

        /**
         * Each call that turns the queues off counts up, each that turns them on counts down.
         */
        void judgeGrid(Tally& a_tally)
        {
            auto* grid = RE::TES::GetSingleton()->gridCells;
            if (!grid) {
                return;
            }
            const auto before = grid->cellAttachDetachQueueDisabled;
            grid->EnableQueuedCellAttachDetach(false);
            const auto off = grid->cellAttachDetachQueueDisabled;
            const bool isEmpty = grid->queuedAttach.empty() && grid->queuedDetach.empty();
            grid->EnableQueuedCellAttachDetach(true);
            const auto on = grid->cellAttachDetachQueueDisabled;
            a_tally.check("GridCellArray::EnableQueuedCellAttachDetach", off == before + 1 && on == before && (before != 0 || isEmpty), [&] {
                return std::format("{} before, {} off and {} on again; the queues are {}", before, off, on, isEmpty ? "empty" : "not empty");
            });
        }

        /**
         * The block of far land the player stands in joins the queue, with its flag, unless it is there already.
         */
        void judgeTerrain(Tally& a_tally)
        {
            constexpr std::uint32_t QUEUED = 0x1000;
            constexpr float CELL = 4096.0F;
            auto* tes = RE::TES::GetSingleton();
            auto* manager = tes->worldSpace ? tes->worldSpace->terrainManager : nullptr;
            if (!manager || !manager->rootNode || tes->interiorCell) {
                return;
            }
            const auto place = RE::PlayerCharacter::GetSingleton()->GetPosition();
            const auto x = static_cast<std::int32_t>(std::floor(place.x / CELL));
            const auto y = static_cast<std::int32_t>(std::floor(place.y / CELL));
            const auto isQueued = [&] {
                return std::ranges::any_of(manager->immediateUpdates, [&](const RE::BGSTerrainNode* a_node) {
                    return a_node && a_node->cellX <= x && a_node->cellY <= y && x < a_node->cellX + 32 && y < a_node->cellY + 32 && (a_node->flags & QUEUED) != 0;
                });
            };
            if (isQueued()) {
                return;
            }
            const auto before = manager->immediateUpdates.size();
            manager->SetNeedsImmediateUpdate(x, y);
            const auto once = manager->immediateUpdates.size();
            manager->SetNeedsImmediateUpdate(x, y);
            const auto twice = manager->immediateUpdates.size();
            a_tally.check("BGSTerrainManager::SetNeedsImmediateUpdate", once == before + 1 && once == twice && isQueued(), [&] {
                return std::format("{} blocks queued before, {} after one call and {} after two; the player's is {}",
                    before,
                    once,
                    twice,
                    isQueued() ? "one of them" : "none of them");
            });
        }

        /**
         * A light gets the player's 3D into its list once and loses it again; then it loses everything, which is put back.
         */
        void judgeLight(Tally& a_tally)
        {
            struct Entry
            {
                Entry* next;
                Entry* previous;
                RE::NiAVObject* object;
            };

            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* scene = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            auto* node = root ? root->IsFadeNode() : nullptr;
            if (!scene || !node || scene->nonShadowLights.empty() || !scene->nonShadowLights.front()) {
                return;
            }
            const RE::NiPointer<RE::BSLight> light = scene->nonShadowLights.front();
            const auto lit = [&] {
                const RE::BSAutoLock lock(light->associationLock);
                std::vector<RE::NiPointer<RE::NiAVObject>> all;
                for (const auto* one = static_cast<const Entry*>(light->associationHead); one; one = one->next) {
                    all.emplace_back(one->object);
                }
                return all;
            };
            const auto count = [&] {
                return std::ranges::count_if(lit(), [&](const auto& a_one) {
                    return a_one.get() == root;
                });
            };
            const auto before = lit();
            light->RemoveFadeNode(node);
            const auto without = count();
            light->AddFadeNode(node);
            const auto once = count();
            light->AddFadeNode(node);
            const auto twice = count();
            light->RemoveFadeNode(node);
            const auto gone = count();
            a_tally.check("BSLight::AddFadeNode", without == 0 && once == 1 && twice == 1, [&] {
                return std::format("the 3D is {} times in the list after one call and {} after two", once, twice);
            });
            a_tally.check("BSLight::RemoveFadeNode", without == 0 && once == 1 && gone == 0, [&] {
                return std::format("the 3D is {} times in the list after the call", gone);
            });
            light->AddFadeNode(node);
            const auto some = lit().size();
            light->RemoveAllObjects();
            const auto left = lit().size();
            a_tally.check("BSLight::RemoveAllObjects", some > 0 && left == 0 && light->associationCount == 0, [&] {
                return std::format("{} in the list before and {} after", some, left);
            });
            for (const auto& one : before) {
                if (auto* fade = one ? one->IsFadeNode() : nullptr) {
                    light->AddFadeNode(fade);
                }
            }
        }

        /**
         * A reference spoils the precombined meshes of a cell of its own plugin that names it, and of no other.
         */
        void judgePrecombined(Tally& a_tally)
        {
            constexpr std::string_view NAME = "TESObjectREFR::InvalidatesPreCalcDataForCell";
            constexpr std::uint32_t PLUGIN = 0xFF000000;
            constexpr std::size_t MOST = 200;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player->parentCell;
            const auto* extra = cell && cell->extraList ? static_cast<const RE::ExtraCombinedRefs*>(cell->extraList->GetByType(RE::EXTRA_DATA_TYPE::kCellCombinedRefs)) : nullptr;
            a_tally.answer(NAME, player->InvalidatesPreCalcDataForCell(nullptr), false);
            if (!extra) {
                return;
            }
            const auto& named = extra->GetReferences();
            std::array<std::size_t, 2> seen{};
            for (const auto& reference : cell->references) {
                if (!reference) {
                    continue;
                }
                const bool isNamed = ((reference->formID ^ cell->formID) & PLUGIN) == 0 && named.contains(reference->formID);
                if (seen[isNamed ? 1 : 0]++ < MOST) {
                    a_tally.answer(NAME, reference->InvalidatesPreCalcDataForCell(cell), isNamed);
                }
            }
        }

        // ---------------------------------------------------------------------------------------------------- requests and switches

        void judgeRequest(Tally& a_tally)
        {
            const auto request = RE::PathingRequest::Create();
            const auto& actor = request->actorAttributes;
            a_tally.check("PathingRequest::Create",
                className(request.get()) == "PathingRequest" && isNear(actor.radius, 35.0F) && isNear(actor.height, 128.0F) && isNear(request->goal.goalRadius, 35.0F) &&
                    request->QRefCount() == 1 && !request->defaultParameters,
                [&] {
                    return std::format("a {} for an actor {} wide and {} high, goal radius {}, {} references",
                        className(request.get()),
                        actor.radius,
                        actor.height,
                        request->goal.goalRadius,
                        request->QRefCount());
                });
        }

        /**
         * What names a layer: an object whose one function gets the place for the name.
         */
        struct Namer
        {
            const void* const* vtable;
            const void* place;
        };

        void nameLayer(Namer* a_namer, RE::BSFixedString* a_name)
        {
            a_namer->place = a_name;
            *a_name = "REBenchLayer";
        }

        /**
         * Two layers are two numbers, each held by the manager and by the probe, with everything enabled and the name asked for its place.
         */
        void judgeLayers(Tally& a_tally)
        {
            constexpr std::string_view NAME = "BSInputEnableManager::AllocateNewLayerImpl";
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            if (!manager) {
                return;
            }
            static const std::array<const void*, 2> SLOTS{ reinterpret_cast<const void*>(&nameLayer), reinterpret_cast<const void*>(&doNothing) };
            std::array<RE::BSTSmartPointer<RE::BSInputEnableLayer>, 2> layers;
            for (auto& layer : layers) {
                Namer namer{ .vtable = SLOTS.data(), .place = nullptr };
                const bool answered = manager->AllocateNewLayerImpl(layer, reinterpret_cast<RE::BSInputEnableManager::IDebugNameFunctor&>(namer));
                if (!layer) {
                    a_tally.check(NAME, !answered, [] {
                        return std::string("it says yes and gives no layer");
                    });
                    return;
                }
                const auto id = layer->layerID;
                const bool isEnabled = id < manager->layers.size() && at<std::uint64_t>(&manager->layers[id], 0) == ~0ULL;
                const bool isNamed = id >= manager->debugNames.size() || (namer.place == &manager->debugNames[id] && manager->debugNames[id] == "REBenchLayer");
                const bool isHeld = std::ranges::any_of(manager->layerWrappers, [&](const auto& a_one) {
                    return a_one.get() == layer.get();
                });
                a_tally.check(NAME, answered && layer->refCount == 2 && isHeld && isEnabled && isNamed, [&] {
                    return std::format("answered {}, layer {} with {} references, held {}, all enabled {}, named {}", answered, id, layer->refCount, isHeld, isEnabled, isNamed);
                });
            }
            a_tally.check(NAME, layers[0]->layerID != layers[1]->layerID, [] {
                return std::string("two layers have one number");
            });
        }

        /**
         * At most one of the kept counts is forgotten: the one of the favorite in the player's hands. Judged only when there is one.
         */
        void judgeAmmoCount(Tally& a_tally)
        {
            constexpr std::int32_t ODD = 7;
            auto* manager = RE::FavoritesManager::GetSingleton();
            if (!manager || manager->weaponLoadedAmmo.size() < 12) {
                return;
            }
            auto& counts = manager->weaponLoadedAmmo;
            const std::vector<std::int32_t> before(counts.begin(), counts.end());
            std::ranges::fill(counts, ODD);
            manager->ClearCurrentAmmoCount();
            const auto cleared = std::ranges::count(counts, -1);
            const auto kept = std::ranges::count(counts, ODD);
            std::ranges::copy(before, counts.begin());
            if (cleared != 0) {
                a_tally.check("FavoritesManager::ClearCurrentAmmoCount", cleared == 1 && kept == static_cast<std::ptrdiff_t>(before.size()) - 1, [&] {
                    return std::format("{} counts forgotten and {} kept", cleared, kept);
                });
            }
        }

        /**
         * Functions that set one value: each is set to two, read at the value's own place, and put back.
         */
        void judgeSwitches(Tally& a_tally)
        {
            auto* targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
#ifdef ENABLE_FALLOUT_VR
            constexpr std::size_t defaultAt = 0x1683;
#else
            const std::size_t defaultAt = REL::Module::get().version() <= REL::Version{ 1, 10, 163, 0 } ? 0xFA7 : 0xFE4;
#endif
            auto& isDefault = at<bool>(targets, defaultAt);
            const bool wasDefault = isDefault;
            for (const bool wanted : { !wasDefault, wasDefault }) {
                targets->SetUseDynamicResolutionViewportAsDefaultViewport(wanted);
                a_tally.check("BSGraphics::RenderTargetManager::SetUseDynamicResolutionViewportAsDefaultViewport", isDefault == wanted, [&] {
                    return std::format("told {} and it is {}", wanted, isDefault);
                });
            }

            static REL::Relocation<bool*> isLocked{ REL::VariantID(70882, 2697553, 0x5ACD70E, 4804928) };
            const bool wasLocked = *isLocked;
            for (const bool wanted : { !wasLocked, wasLocked }) {
                RE::TESAudio::LockAcousticSpace(wanted);
                a_tally.check("TESAudio::LockAcousticSpace", *isLocked == wanted, [&] {
                    return std::format("told {} and it is {}", wanted, *isLocked);
                });
            }

            using Layout = RE::bhkStream::SaveBinaryLayout;
            static REL::Relocation<Layout*> layout{ REL::RelocationID(426340, 2704839) };
            const auto before = *layout;
            for (const auto wanted : { Layout::k32Bit, Layout::k64Bit, before }) {
                RE::bhkStream::SetSaveTargetLayout(wanted);
                a_tally.check("bhkStream::SetSaveTargetLayout", *layout == wanted, [&] {
                    return std::format("told {} and it is {}", std::to_underlying(wanted), std::to_underlying(*layout));
                });
            }
        }

        /**
         * A node of the probe's own under the node of the blood on the screen is taken off with the blood, and none is counted any more.
         */
        void judgeSplatter(Tally& a_tally)
        {
            static REL::Relocation<RE::NiNode**> node{ REL::VariantID(141695, 2689676, 0x5940E80, 4796965) };
            static REL::Relocation<std::uint32_t*> count{ REL::VariantID(869591, 2689669, 0x5940E44, 4796958) };
            if (!RE::ScreenSplatter::GetEnabled() || !*node) {
                return;
            }
            const RE::NiPointer<RE::NiNode> own(new RE::NiNode(0));
            (*node)->AttachChild(own.get(), true);
            *count = 1;
            const bool hung = own->parent == *node;
            RE::ScreenSplatter::Clear();
            a_tally.check("ScreenSplatter::Clear", hung && !own->parent && *count == 0, [&] {
                return std::format("the node was {}under it and is {}, {} counted", hung ? "" : "not ", own->parent ? "still there" : "gone", *count);
            });
        }

        REBENCH_PROBE("R40", "stream-strings", Safety::Safe,
            {
                .kind = Kind::Call,
                .description = "the strings a NIF stream writes and reads, and how fast a sound plays, both on memory of the probe's own",
            },
            [](Context& a_ctx) -> Step {
                Tally tally;
                judgeStrings(tally);
                judgeSpeed(tally);
                return tally.result(a_ctx);
            });

        REBENCH_PROBE("R40", "world-calls", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 60,
                .description = "sight blockers, the grid's queue, far land, a light's list, precombined cells, a path's request, input layers and three switches",
            },
            [](Context& a_ctx) -> Step {
                Tally tally;
                judgeBlockers(tally);
                judgeGrid(tally);
                judgeTerrain(tally);
                judgeLight(tally);
                judgePrecombined(tally);
                judgeRequest(tally);
                judgeLayers(tally);
                judgeAmmoCount(tally);
                judgeSwitches(tally);
                judgeSplatter(tally);
                return tally.result(a_ctx);
            });
    }
}
