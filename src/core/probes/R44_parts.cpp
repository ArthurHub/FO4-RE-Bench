// What the engine shows, hides, loads and takes off a model's parts: on stand-ins, and on nodes of the bench's own that are in no scene.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/AnimationSpeedContour.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSGeometrySegmentData.h"
#include "RE/Bethesda/BSPreCulledObjects.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        // ---- the pieces of a skin that armor covers

        /**
         * A model that only knows its file.
         */
        class FakeModel : public Fake<0x40>
        {
        public:
            explicit FakeModel(const char* a_path)
            {
                answer(7, &pathOf);
                member<const char*>(PATH) = a_path;
            }

        private:
            static constexpr std::size_t PATH = 0x38;

            static const char* pathOf(const void* a_model)
            {
                return at<const char*>(a_model, PATH);
            }
        };

        // where a stand-in for a shape keeps its segments, past what the engine reads of one
        constexpr std::size_t SEGMENTS = 0x2F0;

        void* segmentsOf(const void* a_shape)
        {
            return at<void*>(a_shape, SEGMENTS);
        }

        /**
         * A skin of two segments. The pieces of the slot itself and of a slot with the same model are shown, those of a slot with another
         * model or with none are hidden, the ones for a cut (100 to 102) too, and any other keeps what it had. A segment with a hidden
         * piece is hidden once.
         */
        void judgeSkinParts(Checks& a_tally)
        {
            constexpr auto BINDING = "BipedAnim::HideShowSkinParts";
            constexpr std::uint32_t FIRST_PART = 30;
            constexpr std::uint32_t SLOT = 6;
            constexpr std::uint32_t SAME_MODEL = 9;
            constexpr std::uint32_t OTHER_MODEL = 11;
            constexpr std::uint32_t NO_MODEL = 7;

            struct Piece
            {
                std::uint32_t part;
                std::uint8_t before;
                std::uint8_t with;
                std::uint8_t without;
            };

            // "with": the slot has a model; "without": it has none, so that only its own piece stays
            constexpr std::array<Piece, 9> FIRST{ { { FIRST_PART + SLOT, 3, 0, 0 },
                { FIRST_PART + SAME_MODEL, 2, 0, 1 },
                { FIRST_PART + OTHER_MODEL, 0, 1, 1 },
                { FIRST_PART + NO_MODEL, 4, 1, 1 },
                { 99, 5, 5, 5 },
                { 100, 0, 1, 1 },
                { 102, 7, 1, 1 },
                { 103, 6, 6, 6 },
                { 62, 2, 2, 2 } } };
            constexpr std::array<Piece, 2> SECOND{ { { FIRST_PART + SLOT, 1, 0, 0 }, { 200, 1, 1, 1 } } };
            constexpr std::size_t PLACES = FIRST.size() + SECOND.size() + 2;
            constexpr std::uint32_t NO_PARENT = static_cast<std::uint32_t>(-1);

            FakeModel own("actors\\Bench\\Body.nif");
            FakeModel same("Actors\\bench\\body.NIF");
            FakeModel other("actors\\bench\\arms.nif");
            const auto biped = std::make_unique<Blank<RE::BipedAnim>>();
            auto& slots = (**biped).object;
            slots[SAME_MODEL].part = same.as<RE::BGSModelMaterialSwap>();
            slots[OTHER_MODEL].part = other.as<RE::BGSModelMaterialSwap>();

            for (const bool hasModel : { true, false }) {
                slots[SLOT].part = hasModel ? own.as<RE::BGSModelMaterialSwap>() : nullptr;
                std::array<RE::BSGeometrySegmentData::Segment, PLACES> segments{};
                std::array<RE::BSGeometrySegmentData::SharedData::PerSegment, PLACES> parts{};
                std::array<std::uint8_t, PLACES> wanted{};
                std::array<std::uint32_t, 2> starts{ 0, static_cast<std::uint32_t>(FIRST.size() + 1) };
                const auto fill = [&](const std::uint32_t a_segment, const auto& a_pieces) {
                    const auto start = starts[a_segment];
                    segments[start].parent = NO_PARENT;
                    segments[start].numSubSegments = static_cast<std::uint32_t>(a_pieces.size());
                    parts[start].userIndex = 0xFF;
                    for (std::uint32_t i = 0; i < a_pieces.size(); ++i) {
                        const auto place = start + 1 + i;
                        segments[place].parent = a_segment;
                        segments[place].disableCount = a_pieces[i].before;
                        parts[place].userIndex = a_pieces[i].part;
                        wanted[place] = hasModel ? a_pieces[i].with : a_pieces[i].without;
                    }
                };
                fill(0, FIRST);
                fill(1, SECOND);
                wanted[0] = 1;

                Blank<RE::BSGeometrySegmentData::SharedData> shared;
                shared->numSegments = 2;
                shared->totalSegments = static_cast<std::uint32_t>(PLACES);
                shared->segmentStarts = starts.data();
                shared->perSegment = parts.data();
                Blank<RE::BSGeometrySegmentData> data;
                data->sharedData = &*shared;
                data->segments = segments.data();
                data->numSegments = 2;
                data->totalSegments = static_cast<std::uint32_t>(PLACES);
                data->segmentAsZero = NO_PARENT;

                Fake<0x300> skin;
                skin.answer(REL::Module::IsVR() ? 0x3E : 0x3B, &segmentsOf);
                skin.member<void*>(SEGMENTS) = &*data;
                (**biped).HideShowSkinParts(skin.as<RE::BSTriShape>(), static_cast<RE::BIPED_OBJECT>(SLOT), false);
                for (std::size_t i = 0; i < PLACES; ++i) {
                    a_tally.check(BINDING, segments[i].disableCount == wanted[i], [&] {
                        return std::format("place {} (part {}) is hidden {} times, not {}, with{} a model in the slot",
                            i,
                            parts[i].userIndex,
                            segments[i].disableCount,
                            wanted[i],
                            hasModel ? "" : "out");
                    });
                }
            }
        }

        // ---- textures

        /**
         * A lighting material that only notes which texture set it is told to load. The engine does it in one step or in two, by a setting.
         */
        class FakeMaterial : public Fake<0x200>
        {
        public:
            FakeMaterial()
            {
                answer(14, &request);
                answer(15, &finish);
                answer(16, &load);
            }

            RE::BSLightingShaderMaterialBase& fields()
            {
                return *as<RE::BSLightingShaderMaterialBase>();
            }

            void*& loaded()
            {
                return member<void*>(LOADED);
            }

        private:
            static constexpr std::size_t LOADED = 0x180;
            static constexpr std::size_t REQUESTED = 0x188;

            static void request(void* a_material, void*, void* a_set)
            {
                at<void*>(a_material, REQUESTED) = a_set;
            }

            static void finish(void* a_material, void* a_set, void*)
            {
                if (at<void*>(a_material, REQUESTED) == a_set) {
                    at<void*>(a_material, LOADED) = a_set;
                }
            }

            static void load(void* a_material, void* a_set)
            {
                at<void*>(a_material, LOADED) = a_set;
            }
        };

        /**
         * A material takes the set it is given in place of its own, or keeps its own when it is given none, and loads it. One that has its
         * texture already changes nothing. A property has its material load the set the material holds.
         */
        void judgeTextureSets(Checks& a_tally)
        {
            constexpr auto MATERIAL = "BSLightingShaderMaterialBase::LoadTextureSet";
            constexpr auto PROPERTY = "BSLightingShaderProperty::LoadTextureSet";
            constexpr std::int32_t REFERENCES = 1000;

            struct Case
            {
                bool hasOwn;
                bool givesOne;
                bool hasTexture;
            };

            constexpr std::array<Case, 5> CASES{ { { true, true, false }, { false, true, false }, { true, false, false }, { false, false, false }, { true, true, true } } };
            for (const auto& one : CASES) {
                Fake<0x60> own;
                Fake<0x60> given;
                Fake<0x100> texture;
                own.member<std::int32_t>(8) = REFERENCES;
                given.member<std::int32_t>(8) = REFERENCES;
                texture.member<std::int32_t>(8) = REFERENCES;
                FakeMaterial material;
                auto& heldSet = at<void*>(&material.fields().textureSet, 0);
                heldSet = one.hasOwn ? own.as<void>() : nullptr;
                at<void*>(&material.fields().diffuseTexture, 0) = one.hasTexture ? texture.as<void>() : nullptr;
                material.fields().LoadTextureSet(nullptr, one.givesOne ? given.as<RE::BSTextureSet>() : nullptr, false);
                const bool takes = one.givesOne && !one.hasTexture;
                void* wantedSet = takes ? given.as<void>() : (one.hasOwn ? own.as<void>() : nullptr);
                void* wantedLoad = one.hasTexture ? nullptr : wantedSet;
                a_tally.check(MATERIAL, heldSet == wantedSet && material.loaded() == wantedLoad, [&] {
                    return std::format("with a set {}, given one {}, with a texture {}: it holds the {} set and loads {}",
                        one.hasOwn,
                        one.givesOne,
                        one.hasTexture,
                        heldSet == wantedSet ? "right" : "wrong",
                        material.loaded() == wantedLoad ? "the right one" : "another");
                });
                const auto givenCount = given.member<std::int32_t>(8);
                const auto ownCount = own.member<std::int32_t>(8);
                a_tally.check(MATERIAL, givenCount == REFERENCES + (takes ? 1 : 0) && ownCount == REFERENCES - (takes && one.hasOwn ? 1 : 0), [&] {
                    return std::format("the given set has {} references and its own {}, after {} each", givenCount, ownCount, REFERENCES);
                });
                a_tally.check(MATERIAL, material.fields().loadTextureSetLock.lock == 0, "the material stays locked");
            }

            for (const bool hasTexture : { false, true }) {
                Fake<0x60> own;
                Fake<0x100> texture;
                own.member<std::int32_t>(8) = REFERENCES;
                texture.member<std::int32_t>(8) = REFERENCES;
                FakeMaterial material;
                at<void*>(&material.fields().textureSet, 0) = own.as<void>();
                at<void*>(&material.fields().diffuseTexture, 0) = hasTexture ? texture.as<void>() : nullptr;
                FakeProperty property(1.0F, material.as<void>());
                property.as<RE::BSLightingShaderProperty>()->LoadTextureSet(nullptr);
                a_tally.answer(PROPERTY, material.loaded() == own.as<void>(), !hasTexture, [&] {
                    return std::format("the material's set is loaded {}, with a texture {}", material.loaded() == own.as<void>(), hasTexture);
                });
                a_tally.check(PROPERTY, at<void*>(&material.fields().textureSet, 0) == own.as<void>(), "the material's set changed");
            }
        }

        // ---- shapes to cull

        /**
         * The shapes of a fade node go into a group's culler one by one, each with its bound and what is to be done about its blending, but
         * for one that is marked to be left out. With a part of the group they go into the part's culler.
         */
        void judgeCulling(Checks& a_tally)
        {
            constexpr auto BINDING = "BSCullingGroup::AddP1FadeNode";
            constexpr std::uint32_t LEFT_OUT = 1U << 0;
            constexpr std::uint32_t STARTS_ALPHA = 1U << 2;
            constexpr std::uint32_t UNSORTED_ALPHA = 1U << 4;
            constexpr std::size_t PART_CULLER = 0x38;
            std::array<FakeGeometry, 3> shapes;
            Fake<0x300> node;
            auto& list = node.as<RE::BSFadeNode>()->GetFadeNodeRuntimeData().geomArray;
            const std::array<std::uint32_t, 3> flags{ 0, LEFT_OUT, STARTS_ALPHA | UNSORTED_ALPHA };
            for (std::size_t i = 0; i < shapes.size(); ++i) {
                RE::BSFadeNode::FlattenedGeometryData entry{};
                const auto number = static_cast<float>(i);
                entry.bound.center = { 10.0F + number, 20.0F + number, 30.0F + number };
                entry.bound.fRadius = 40.0F + number;
                entry.geometry.reset(shapes[i].as<RE::BSGeometry>());
                entry.flags = flags[i];
                list.push_back(entry);
            }
            for (const bool withPart : { false, true }) {
                const auto group = std::make_unique<Blank<RE::BSCullingGroup>>();
                const auto groupCuller = std::make_unique<Blank<RE::BSCuller>>();
                const auto partCuller = std::make_unique<Blank<RE::BSCuller>>();
                Fake<0x80> part;
                part.member<void*>(PART_CULLER) = &**partCuller;
                (**group).currentGeometryCuller = &**groupCuller;
                (**group).AddP1FadeNode(node.as<RE::BSFadeNode>(), withPart ? part.as<RE::CullingJob::SubGroup>() : nullptr);
                auto& filled = withPart ? **partCuller : **groupCuller;
                auto& empty = withPart ? **groupCuller : **partCuller;
                a_tally.check(BINDING, filled.size == 2 && empty.size == 0, [&] {
                    return std::format("{} shapes are in the culler and {} in the other, not 2 and 0", filled.size, empty.size);
                });
                a_tally.check(BINDING,
                    filled.objects[0] == shapes[0].as<RE::NiAVObject>() && filled.objects[1] == shapes[2].as<RE::NiAVObject>(),
                    "the culler has other shapes than the first and the last");
                // the numbers of four entries lie together: four times x, then y, z and the radius
                const auto& four = filled.sphereBounds[0];
                const std::array<float, 8> bounds{ four[0][0], four[1][0], four[2][0], four[3][0], four[0][1], four[1][1], four[2][1], four[3][1] };
                const std::array<float, 8> wanted{ 10.0F, 20.0F, 30.0F, 40.0F, 12.0F, 22.0F, 32.0F, 42.0F };
                a_tally.check(BINDING, sameNumbers(bounds, wanted), [&] {
                    return std::format("the bounds are {}, not {}", numbers(bounds), numbers(wanted));
                });
                a_tally.check(BINDING, filled.flags[0][2] == 0 && filled.flags[0][4] == 0 && filled.flags[1][2] == 1 && filled.flags[1][4] == 1, [&] {
                    return std::format("the first shape starts a blended group {} (unsorted {}), the last {} ({})",
                        filled.flags[0][2],
                        filled.flags[0][4],
                        filled.flags[1][2],
                        filled.flags[1][4]);
                });
            }
            list.clear();
            list.shrink_to_fit();
        }

        // ---- the speed of an animation

        using Adjustment = RE::AnimationSpeedInformationTypes::AnimationStateAdjustment;
        using Adjustments = RE::BSTObjectArena<Adjustment, RE::BSTObjectArenaScrapAlloc, 16>;

        /**
         * What the contour's own function was called with.
         */
        struct Asked
        {
            const void* speed;
            float direction;
            const void* last;
            const void* input;
            const void* adjustments;
        };

        Asked asked{};

        std::uint32_t speedOf(const void*, const void* a_speed, const float a_direction, const void* a_last, void* a_input, void* a_adjustments)
        {
            asked = { a_speed, a_direction, a_last, a_input, a_adjustments };
            return 0x1234;
        }

        /**
         * A contour with a variable and an event puts both into the list, the variable with its value, and hands everything on to its own
         * function, whose answer it gives. Without a name, or with a value below 0, a thing stays out.
         */
        void judgeContour(Checks& a_tally)
        {
            constexpr auto BINDING = "AnimationSpeedContour::GetGraphSpeedForRequestedSpeedAndDirection";

            struct Case
            {
                std::string_view variable;
                std::int32_t value;
                std::string_view event;
                std::uint32_t entries;
            };

            constexpr std::array<Case, 5> CASES{ { { "REBenchVariable", 3, "REBenchEvent", 2 },
                { "REBenchVariable", 0, "", 1 },
                { "REBenchVariable", -1, "REBenchEvent", 1 },
                { "", 3, "REBenchEvent", 1 },
                { "", 0, "", 0 } } };
            for (const auto& one : CASES) {
                Fake<sizeof(RE::AnimationSpeedContour)> stand;
                stand.answer(1, &speedOf);
                auto* contour = stand.as<RE::AnimationSpeedContour>();
                contour->stateVariableToSet = RE::BSFixedString(one.variable);
                contour->stateToSet = one.value;
                contour->eventToReachNode = RE::BSFixedString(one.event);
                const RE::AnimationSpeedInformationTypes::RequestedSpeed speed{ 123.0F };
                RE::AnimationSpeedInformationTypes::GraphSpeedInput input{};
                Adjustments last;
                Adjustments adjustments;
                asked = {};
                const auto answered = contour->GetGraphSpeedForRequestedSpeedAndDirection(speed, 0.5F, last, input, adjustments);
                a_tally.check(BINDING,
                    answered == 0x1234 && asked.speed == &speed && isNear(asked.direction, 0.5F) && asked.last == &last && asked.input == &input &&
                        asked.adjustments == &adjustments,
                    [&] {
                        return std::format("the contour's own function isn't asked with the same things, or its answer isn't given ({:#x})", answered);
                    });
                std::string found;
                std::string wanted;
                for (const auto& entry : adjustments) {
                    found += std::format("{}={} ({}) ", entry.adjustmentName.c_str(), entry.adjustmentVariable.variableIntValue, entry.isVariable && !entry.useFloat);
                }
                if (!one.variable.empty() && one.value >= 0) {
                    wanted += std::format("{}={} (true) ", one.variable, one.value);
                }
                if (!one.event.empty()) {
                    wanted += std::format("{}=0 (false) ", one.event);
                }
                a_tally.check(BINDING, found == wanted && adjustments.size() == one.entries, [&] {
                    return std::format("the list has {}, not {}", found, wanted);
                });
                contour->stateVariableToSet = RE::BSFixedString();
                contour->eventToReachNode = RE::BSFixedString();
            }
        }

        // ---- the nodes a part of an object brings along

        /**
         * A model with a node of a name twice, and one with another name. The part taken off has points of the first name, and of one that
         * isn't there.
         */
        struct State
        {
            Phase phase;
            RE::NiPointer<RE::NiNode> root;
            RE::NiPointer<RE::NiNode> middle;
            RE::NiPointer<RE::NiNode> wanted;
            RE::NiPointer<RE::NiNode> twin;
            RE::NiPointer<RE::NiNode> stranger;
        };

        RE::NiPointer<RE::NiNode> makeNode(const char* a_name, RE::NiNode* a_parent)
        {
            RE::NiPointer<RE::NiNode> node(new RE::NiNode(2));
            node->name = a_name;
            if (a_parent) {
                a_parent->AttachChild(node.get(), true);
            }
            return node;
        }

        /**
         * Takes the part's nodes off the model. The part is a node below another, so that the walk has to find it.
         */
        void detachParents(State& a_state)
        {
            static const REL::Relocation<const RE::BSFixedString*> pointsName{ REL::RelocationID(355947, 2704741) };
            constexpr auto NAME = "REBenchPoint";
            a_state.root = makeNode("REBenchRoot", nullptr);
            a_state.stranger = makeNode("REBenchOther", a_state.root.get());
            a_state.middle = makeNode("REBenchMiddle", a_state.root.get());
            a_state.wanted = makeNode(NAME, a_state.middle.get());
            a_state.twin = makeNode(NAME, a_state.root.get());

            std::array<Blank<RE::BSConnectPoint::Parent>, 2> points;
            points[0]->name = "REBenchNoSuchPoint";
            points[1]->name = NAME;
            Fake<sizeof(RE::BSConnectPoint::Parents)> stand;
            stand.member<std::uint32_t>(8) = 1000;
            auto* extra = stand.as<RE::BSConnectPoint::Parents>();
            extra->name = *pointsName;
            auto& list = reinterpret_cast<RE::BSTArray<void*>&>(extra->points);
            list.push_back(&*points[0]);
            list.push_back(&*points[1]);
            RE::NiExtraDataContainer extras;
            extras.push_back(extra);

            RE::NiPointer<RE::NiAVObject> part(new RE::NiNode(1));
            const auto inner = makeNode("REBenchPart", static_cast<RE::NiNode*>(part.get()));
            inner->extra = &extras;
            RE::BGSMod::DetachParentsAddedByNode(part, *a_state.root);
            inner->extra = nullptr;
            list.clear();
            list.shrink_to_fit();
            extra->name = RE::BSFixedString();
            points[0]->name = RE::BSFixedString();
            points[1]->name = RE::BSFixedString();
        }

        void judgeDetached(Checks& a_tally, const State& a_state)
        {
            a_tally.check("BGSMod::DetachParentsAddedByNode",
                !a_state.wanted->parent && a_state.twin->parent == a_state.root.get() && a_state.stranger->parent == a_state.root.get() &&
                    a_state.middle->parent == a_state.root.get(),
                [&] {
                    return std::format("the first node of the name is still there {}, the second {}, one of another name {}",
                        a_state.wanted->parent != nullptr,
                        a_state.twin->parent != nullptr,
                        a_state.stranger->parent != nullptr);
                });
        }

        /**
         * The game's task queue may take the node off a little later, so the last judgement waits for it.
         */
        Step judgeParts(Context& a_ctx)
        {
            constexpr std::uint32_t LONGEST = 60;
            auto& state = a_ctx.state<State>();
            if (!state.root) {
                detachParents(state);
                return state.phase.to(a_ctx, 1);
            }
            if (state.wanted->parent && state.phase.waited(a_ctx) < LONGEST) {
                return Step::next();
            }
            Checks tally;
            judgeSkinParts(tally);
            judgeTextureSets(tally);
            judgeCulling(tally);
            judgeContour(tally);
            judgeDetached(tally, state);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-parts", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 120,
                .description = "own calls on stand-ins: the pieces of a skin that armor covers, a material's texture set, the shapes of a fade node in a culler, what an "
                               "animation needs for a speed, and the nodes that go with a part" },
            judgeParts);
    }
}
