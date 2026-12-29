// What the engine does with a settler of the bench's own: the parts of its head it hides, and the list of people the HUD shows.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <memory>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BSGeometry.h"
#include "RE/Bethesda/BSGeometrySegmentData.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R38_people.h"
#include "core/probes/R44_common.h"

namespace re_bench::probe::r44
{
    namespace
    {
        // ---- the parts of a head

        /**
         * The segments of a shape, and how often each of them and of their pieces is hidden now.
         */
        struct Segments
        {
            RE::NiPointer<RE::BSGeometrySegmentData> data;
            std::vector<std::uint8_t> disableCounts;
            bool isDirty;

            [[nodiscard]] std::uint32_t userIndex(const std::uint32_t a_place) const
            {
                return data->sharedData->perSegment[a_place].userIndex;
            }
        };

        /**
         * The segments of all shapes under a node.
         */
        void collect(RE::NiAVObject* a_object, std::vector<Segments>& a_all)
        {
            if (!a_object) {
                return;
            }
            if (auto* node = a_object->IsNode()) {
                for (const auto& child : node->GetRuntimeData().children) {
                    collect(child.get(), a_all);
                }
                return;
            }
            auto* shape = a_object->IsGeometry();
            auto* data = shape ? shape->GetSegmentData() : nullptr;
            if (!data || !data->sharedData) {
                return;
            }
            Segments one{ .data = RE::NiPointer<RE::BSGeometrySegmentData>(data), .disableCounts = {}, .isDirty = data->dirty };
            for (std::uint32_t i = 0; i < data->totalSegments; ++i) {
                one.disableCounts.push_back(data->segments[i].disableCount);
            }
            a_all.push_back(std::move(one));
        }

        /**
         * What the counts have to be when the pieces for a body part are hidden: the first piece of each segment that has the part's number
         * is hidden once more, and with it its segment, when that is still shown. The engine takes one segment's number for the first
         * segment's, and a shape with the byte behind its dirty mark for one of a single segment.
         */
        std::vector<std::uint8_t> withHidden(const Segments& a_segments, const std::uint32_t a_part)
        {
            auto counts = a_segments.disableCounts;
            const auto& data = *a_segments.data;
            const auto segments = data.pad3D[0] != 0 ? (std::min)(data.numSegments, 1U) : data.numSegments;
            for (std::uint32_t i = 0; i < segments; ++i) {
                const auto whole = data.sharedData->segmentStarts[i == data.segmentAsZero ? 0 : i];
                for (auto piece = whole + 1; piece <= whole + data.segments[whole].numSubSegments; ++piece) {
                    if (a_segments.userIndex(piece) == a_part) {
                        ++counts[piece];
                        counts[whole] = (std::max)(counts[whole], std::uint8_t{ 1 });
                        break;
                    }
                }
            }
            return counts;
        }

        /**
         * Each body part that a piece of the settler's head is for gets hidden by its slot, which is thirty less. The counts come back.
         */
        void judgeHeadParts(Checks& a_tally, RE::Actor& a_actor, const RE::ObjectRefHandle& a_handle)
        {
            constexpr auto BINDING = "BipedAnim::HideHeadExtraGeometry";
            constexpr std::uint32_t FIRST_PART = 30;
            constexpr std::uint32_t PARTS = 32;
            std::vector<Segments> all;
            collect(reinterpret_cast<RE::NiAVObject*>(a_actor.GetFaceNodeSkinned()), all);
            const auto biped = std::make_unique<Blank<RE::BipedAnim>>();
            (**biped).actorRef = a_handle;
            bool anyPart = false;
            for (auto part = FIRST_PART; part < FIRST_PART + PARTS; ++part) {
                if (std::ranges::all_of(all, [&](const Segments& a_one) {
                        return withHidden(a_one, part) == a_one.disableCounts;
                    })) {
                    continue;
                }
                anyPart = true;
                (**biped).HideHeadExtraGeometry(static_cast<RE::BIPED_OBJECT>(part - FIRST_PART));
                for (const auto& one : all) {
                    const auto wanted = withHidden(one, part);
                    auto* segments = one.data->segments;
                    std::uint32_t i = 0;
                    while (i < wanted.size() && segments[i].disableCount == wanted[i]) {
                        ++i;
                    }
                    a_tally.check(BINDING, i == wanted.size(), [&] {
                        return std::format("with part {} hidden, place {} (for {}) is hidden {} times, not {}", part, i, one.userIndex(i), segments[i].disableCount, wanted[i]);
                    });
                    for (i = 0; i < one.disableCounts.size(); ++i) {
                        segments[i].disableCount = one.disableCounts[i];
                    }
                    one.data->dirty = one.isDirty;
                }
            }
            if (!anyPart) {
                a_tally.leave({ BINDING }, std::format("none of the {} shapes of the head has a piece for a slot", all.size()));
            }
        }

        // ---- what lies on a weapon

        using BoneName_t = const RE::BSFixedString&(RE::TESRace&, RE::BGSEquipIndex);

        /**
         * Ammunition in a hand: the entry of an equipped weapon, as the process keeps it.
         */
        struct HeldWeapon
        {
            void* object;
            void* instance;
            const void* slot;
            std::uint32_t index;
            void* data;
        };

        static_assert(sizeof(HeldWeapon) == sizeof(RE::EquippedItem));

        /**
         * On an own tree of nodes, the round on the weapon is seen when the hand has ammunition, and the light is out. The slot tells the
         * hand: the one of the race's shield is the other hand. Without the weapon's bone, or for an actor without a process, nothing
         * changes.
         */
        void judgeWeaponNodes(Checks& a_tally, RE::Actor& a_actor)
        {
            constexpr auto BINDING = "AIProcess::ResetWeaponRoundAndLight";
            constexpr std::uint32_t OTHER_SLOT = 0;
            static const REL::Relocation<BoneName_t*> boneName{ REL::RelocationID(1559384, 2194793) };
            const auto shield = a_actor.GetShieldObject();
            auto* race = a_actor.GetVisualsRace();
            if (!race) {
                a_tally.leave({ BINDING }, "the settler has no race");
                return;
            }

            struct Case
            {
                bool otherHand;
                std::uint32_t rounds;
                std::uint32_t otherRounds;
                bool hasAmmo;
                bool hasBone;
                bool hasProcess;
                bool roundHidden;
                bool lightHidden;
            };

            constexpr std::array<Case, 6> CASES{ { { false, 5, 0, true, true, true, false, true },
                { false, 0, 5, true, true, true, true, true },
                { false, 5, 0, false, true, true, true, true },
                { true, 0, 5, true, true, true, false, true },
                { false, 5, 0, true, false, true, true, false },
                { false, 5, 0, true, true, false, true, false } } };
            for (const auto& one : CASES) {
                if (one.otherHand && (shield < 0 || shield >= 32 || shield == static_cast<std::int32_t>(OTHER_SLOT))) {
                    continue;
                }
                const RE::NiPointer<RE::NiNode> root(new RE::NiNode(3));
                const auto add = [&](const RE::BSFixedString& a_name, const bool a_hidden) {
                    RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
                    node->name = a_name;
                    node->SetAppCulled(a_hidden);
                    root->AttachChild(node.get(), true);
                    return node;
                };
                const auto bone = one.hasBone ? add(boneName(*race, RE::BGSEquipIndex{ one.otherHand ? 1U : 0U }), false) : add("REBenchNoBone", false);
                // both start as they aren't to be when the function does its work, but for a round that stays hidden
                const auto round = add("##NifRound", !one.hasBone || !one.hasProcess || !one.roundHidden);
                const auto light = add("##LightOn", false);

                const std::array<std::uint32_t, 2> rounds{ one.rounds, one.otherRounds };
                std::array<Blank<RE::EquippedWeaponData>, 2> data;
                std::array<HeldWeapon, 2> held{};
                for (std::uint32_t i = 0; i < held.size(); ++i) {
                    RE::stl::emplace_vtable(&*data[i]);
                    at<std::uint32_t>(&*data[i], 8) = 1000;
                    at<const void*>(&data[i]->ammo, 0) = one.hasAmmo ? &held : nullptr;
                    data[i]->ammoCount = rounds[i];
                    held[i].index = i;
                    held[i].data = &*data[i];
                }
                const auto middleHigh = std::make_unique<Blank<RE::MiddleHighProcessData>>();
                auto& equipped = reinterpret_cast<RE::BSTArray<HeldWeapon>&>((**middleHigh).equippedItems);
                equipped.push_back(held[0]);
                equipped.push_back(held[1]);
                const auto process = std::make_unique<Blank<RE::AIProcess>>();
                (**process).middleHigh = one.hasProcess ? &**middleHigh : nullptr;
                const auto stand = std::make_unique<Blank<RE::BipedAnim>>();
                at<std::uint32_t>(&**stand, 0) = 1000;
                (**stand).root = root.get();
                {
                    RE::BSTSmartPointer<RE::BipedAnim> biped(&**stand);
                    (**process).ResetWeaponRoundAndLight(biped, &a_actor, static_cast<RE::BIPED_OBJECT>(one.otherHand ? static_cast<std::uint32_t>(shield) : OTHER_SLOT));
                }
                equipped.clear();
                equipped.shrink_to_fit();
                a_tally.check(BINDING, round->GetAppCulled() == one.roundHidden && light->GetAppCulled() == one.lightHidden && !bone->GetAppCulled(), [&] {
                    return std::format("the {} hand with {} rounds, ammunition {}, a bone {}, a process {}: the round is hidden {}, the light {}",
                        one.otherHand ? "other" : "right",
                        rounds[one.otherHand ? 1 : 0],
                        one.hasAmmo,
                        one.hasBone,
                        one.hasProcess,
                        round->GetAppCulled(),
                        light->GetAppCulled());
                });
            }
        }

        // ---- who the HUD shows

        bool isAlwaysThere(const void*, const void*, const void*)
        {
            return true;
        }

        /**
         * The list starts anew, and a settler nobody fights isn't in it. One with the mark of the recon scope, for which the bench answers,
         * is in it once.
         */
        void judgeShown(Checks& a_tally, RE::Actor& a_actor, const RE::ObjectRefHandle& a_handle)
        {
            constexpr auto BINDING = "PlayerCharacter::FindActorsToDisplayOnTheHUD";
            const auto stand = std::make_unique<Blank<RE::PlayerCharacter>>();
            auto& player = **stand;
            auto& shown = player.actorsToDisplayOnTheHUD;
            const auto handle = a_handle.native_handle();
            const auto count = [&] {
                return std::ranges::count_if(shown, [&](const RE::ActorHandle& a_one) {
                    return a_one.native_handle() == handle;
                });
            };
            if (std::ranges::none_of(RE::ProcessLists::GetSingleton()->highActorHandles, [&](const RE::ActorHandle& a_one) {
                    return a_one.native_handle() == handle;
                })) {
                a_tally.leave({ BINDING }, "the settler isn't in high process");
                return;
            }
            const RE::ActorHandle old(&a_actor);
            shown.push_back(old);
            shown.push_back(old);
            player.FindActorsToDisplayOnTheHUD();
            a_tally.answer(BINDING, count() == 1, false, [&] {
                return std::format("a settler who does nothing is in the list of {} {} times", shown.size(), count());
            });
            {
                // the second slot of the keywords' vtable is whether there is one
                OwnVtable<4> keywords(static_cast<RE::IKeywordFormBase*>(&a_actor));
                keywords.set(1, &isAlwaysThere);
                player.FindActorsToDisplayOnTheHUD();
            }
            a_tally.answer(BINDING, count() == 1, true, [&] {
                return std::format("a settler with the scope's mark is in the list of {} {} times", shown.size(), count());
            });
            shown.clear();
            shown.shrink_to_fit();
        }

        /**
         * Of all slots only the one the settler's race has for a shield is worn with the left hand's index.
         */
        void judgeEquipIndex(Checks& a_tally, RE::Actor& a_actor)
        {
            constexpr auto BINDING = "BipedAnim::GetBipedObjectEquipIndex";
            constexpr std::int32_t SLOTS = 44;
            const auto shield = static_cast<std::int32_t>(a_actor.GetShieldObject());
            if (shield < 0 || shield >= SLOTS) {
                return a_tally.leave({ BINDING }, "the settler's race has no slot for a shield");
            }
            for (std::int32_t slot = 0; slot < SLOTS; ++slot) {
                const auto index = RE::BipedAnim::GetBipedObjectEquipIndex(&a_actor, nullptr, static_cast<RE::BIPED_OBJECT>(slot));
                a_tally.answer(BINDING, index.index == 1, slot == shield, [&] {
                    return std::format("slot {} has the index {}, and the shield's slot is {}", slot, index.index, shield);
                });
            }
        }

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle settler;
        };

        Step judgeSettler(Context& a_ctx)
        {
            constexpr std::uint32_t LONGEST = 300;
            constexpr std::uint32_t SETTLED = 30;
            auto& state = a_ctx.state<State>();
            if (!state.settler) {
                state.settler = placeSettler(a_ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            const auto actor = r38::loadedActor(state.settler);
            const auto waited = state.phase.waited(a_ctx);
            if (!actor || waited < SETTLED) {
                if (waited < LONGEST) {
                    return Step::next();
                }
                removeSettler(a_ctx, state.settler);
                return Step::fail("the settler isn't loaded");
            }
            Checks tally;
            judgeHeadParts(tally, *actor, state.settler);
            judgeEquipIndex(tally, *actor);
            judgeWeaponNodes(tally, *actor);
            judgeShown(tally, *actor, state.settler);
            removeSettler(a_ctx, state.settler);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R44", "own-settler", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 400,
                .description =
                    "own calls about a settler of the bench's own: the pieces of the head that a slot hides, the round and the light on a weapon, and whether the HUD shows it" },
            judgeSettler);
    }
}
