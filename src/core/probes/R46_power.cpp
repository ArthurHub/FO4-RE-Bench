// What a workshop does with its items and its power, on a workshop of the bench's own: a toolbox with a workshop's data, and a generator, two
// lamps and a radiator that belong to it.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSTBTree.h"
#include "RE/Bethesda/PowerUtils.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/NetImmerse/NiAVObject.h"

#include "core/probes/R46_common.h"

namespace re_bench::probe::r46
{
    namespace
    {
        using RE::Workshop::ExtraData;
        using ReferenceSet = RE::BSTScrapSet<RE::TESObjectREFR*>;

        // Fallout4.esm: a small generator, the radiator that lights lamps around it, and a lamp that takes power without a wire
        constexpr RE::TESFormID GENERATOR = 0x2404BB;
        constexpr RE::TESFormID RADIATOR = 0x240A70;
        constexpr RE::TESFormID LAMP = 0x1ADC6C;
        constexpr RE::TESFormID TOOLBOX = 0x1930B;

        constexpr float MADE = 10.0F;
        constexpr float NEEDED = 3.0F;

        struct State
        {
            Phase phase;
            Things things;
            RE::ObjectRefHandle workshop;
            RE::ObjectRefHandle generator;
            RE::ObjectRefHandle wired;
            RE::ObjectRefHandle radiator;
            RE::ObjectRefHandle near_;
            RE::ObjectRefHandle far_;
            RE::ObjectRefHandle plain;
            std::vector<RE::ObjectRefHandle> plains;
            std::uint32_t tries = 0;
            std::uint64_t settledAt = 0;
        };

        /**
         * The things of a workshop, while a call goes on.
         */
        struct Own
        {
            RE::TESObjectREFR& workshop;
            RE::TESObjectREFR& generator;
            RE::TESObjectREFR& wired;
            RE::TESObjectREFR& radiator;
            RE::TESObjectREFR& near_;
            RE::TESObjectREFR& far_;
            RE::TESObjectREFR& plain;
            ExtraData& data;
        };

        /**
         * Gives a thing a base value: what its base's property sheet gives is added to a reference's own, so it is taken off first. True when
         * the thing keeps it.
         */
        bool give(RE::TESObjectREFR& a_item, const RE::ActorValueInfo& a_value, const float a_amount)
        {
            a_item.SetBaseActorValue(a_value, 0.0F);
            a_item.SetBaseActorValue(a_value, a_amount - a_item.GetBaseActorValue(a_value));
            return isNear(a_item.GetBaseActorValue(a_value), a_amount);
        }

        /**
         * The grid that lists a reference, looked up by hand; null for none.
         */
        RE::PowerUtils::PowerGrid* gridOf(const ExtraData& a_data, const RE::TESObjectREFR& a_item)
        {
            for (auto* grid : a_data.powerGrid) {
                if (grid && grid->adjacencyMap.contains(a_item.GetFormID())) {
                    return grid;
                }
            }
            return nullptr;
        }

        /**
         * Whether a grid lists one of two references among the other's connections.
         */
        bool isConnected(const ExtraData& a_data, const RE::TESObjectREFR& a_from, const RE::TESObjectREFR& a_to)
        {
            const auto* grid = gridOf(a_data, a_from);
            if (!grid) {
                return false;
            }
            const auto found = grid->adjacencyMap.find(a_from.GetFormID());
            return found->second && std::ranges::any_of(*found->second, [&](const RE::PowerUtils::GridConnection& a_connection) {
                return a_connection.connection == a_to.GetFormID();
            });
        }

        bool isLit(const RE::PowerUtils::PowerGrid& a_grid, const RE::TESObjectREFR& a_item)
        {
            return std::ranges::find(a_grid.currentlyPowered, a_item.GetFormID()) != a_grid.currentlyPowered.end();
        }

        bool isIn(const ReferenceSet& a_set, RE::TESObjectREFR& a_item)
        {
            return a_set.contains(&a_item);
        }

        /**
         * A set the engine's own insert fills, until its tree has nodes below nodes: it has each key once, and none that wasn't put in.
         */
        void judgeSet(Checks& a_tally)
        {
            constexpr auto BINDING = "BSTScrapSet";
            constexpr std::uint64_t KEYS = 101;
            constexpr std::uint64_t STEP = 37;
            constexpr std::uint64_t ALIGNED = 16;
            using Set = RE::BSTScrapSet<std::uint64_t>;
            static const REL::Relocation<bool(Set*, const std::uint64_t&)> insert{ REL::RelocationID(536949, 2195522) };
            Set set;
            a_tally.check(BINDING, set.empty() && set.size() == 0 && !set.contains(ALIGNED), "a new one isn't empty");
            for (std::uint32_t i = 0; i < KEYS; ++i) {
                const auto key = (i * STEP % KEYS + 1) * ALIGNED;
                const bool wasIn = set.contains(key);
                insert(&set, key);
                a_tally.check(BINDING, !wasIn && set.contains(key) && set.size() == i + 1 && !set.empty(), [&] {
                    return std::format("key {} of {}: {} before, {} after, {} keys", key, i + 1, wasIn, set.contains(key), set.size());
                });
            }
            std::uint32_t found = 0;
            std::uint32_t foreign = 0;
            for (std::uint64_t i = 1; i <= KEYS; ++i) {
                found += set.contains(i * ALIGNED) ? 1 : 0;
                foreign += set.contains(i * ALIGNED + 1) ? 1 : 0;
            }
            insert(&set, ALIGNED);
            a_tally.check(BINDING, found == KEYS && foreign == 0 && set.size() == KEYS, [&] {
                return std::format("{} of {} keys are found, and {} that aren't there; {} after one was put in again", found, KEYS, foreign, set.size());
            });
        }

        /**
         * Two grids: the generator and a lamp in one, two other things in the second. The grid of each is the one whose table has it.
         */
        void judgeGrids(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::ExtraData::GetPowerGrid";
            for (const auto* item : { &a_own.generator, &a_own.wired, &a_own.plain, &a_own.far_, &a_own.near_, &a_own.workshop }) {
                a_tally.pointer(BINDING, a_own.data.GetPowerGrid(const_cast<RE::TESObjectREFR&>(*item)), gridOf(a_own.data, *item));
            }
            a_tally.check(BINDING, gridOf(a_own.data, a_own.generator) != gridOf(a_own.data, a_own.plain), "both are in one grid: nothing tells two grids apart");
        }

        /**
         * What the generator's grid powers: the lamp while there is enough for it, and not while the generator counts as switched off.
         */
        void judgePowered(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "PowerUtils::PowerGrid::GatherPowered";
            auto* grid = gridOf(a_own.data, a_own.generator);
            if (!grid) {
                return a_tally.leave({ BINDING }, "the generator is in no grid");
            }

            struct Case
            {
                const char* what;
                float capacity;
                RE::TESObjectREFR* switched;
                bool isOff;
                bool hasLamp;
            };

            const Case cases[]{
                { "as it is", MADE, nullptr, false, true },
                { "too little power", NEEDED - 1.0F, nullptr, false, false },
                { "no power", 0.0F, nullptr, false, false },
                { "the generator on", MADE, &a_own.generator, false, true },
                { "the generator off", MADE, &a_own.generator, true, false },
            };
            for (const auto& one : cases) {
                const Swapped capacity(grid->capacity, one.capacity);
                ReferenceSet powered;
                const bool answer = grid->GatherPowered(powered, one.switched, one.isOff);
                const bool hasLamp = isIn(powered, a_own.wired);
                const auto seen = [&] {
                    return std::format("{}: {} powered, the generator {}, the lamp {}, answer {}", one.what, powered.size(), isIn(powered, a_own.generator), hasLamp, answer);
                };
                a_tally.answer(BINDING, hasLamp, one.hasLamp, seen);
                a_tally.answer(BINDING, answer, powered.size() > 0, seen);
                a_tally.check(BINDING, !isIn(powered, a_own.plain) && !isIn(powered, a_own.near_), seen);
            }
        }

        /**
         * An item of the workshop changed: the grid's numbers are counted again, and the lamp goes out when the generator makes too little.
         */
        void judgeEvent(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::HandleReferenceEvent";
            const auto& made = *RE::ActorValue::GetSingleton()->powerGenerated;
            const auto& needed = *RE::ActorValue::GetSingleton()->powerRequired;
            for (const float power : { MADE, NEEDED - 2.0F, MADE }) {
                auto* grid = gridOf(a_own.data, a_own.generator);
                if (!grid) {
                    return a_tally.leave({ BINDING }, "the generator is in no grid");
                }
                give(a_own.generator, made, power);
                grid->capacity = 777.0F;
                grid->load = 555.0F;
                RE::Workshop::HandleReferenceEvent(a_own.workshop, a_own.generator, false);
                const float load = a_own.wired.GetBaseActorValue(needed);
                a_tally.check(BINDING, isNear(grid->capacity, power) && isNear(grid->load, load) && isLit(*grid, a_own.wired) == (power >= load), [&] {
                    return std::format("capacity {} and load {}, not {} and {}; the lamp has power {}", grid->capacity, grid->load, power, load, isLit(*grid, a_own.wired));
                });
            }
        }

        /**
         * A lamp beside a radiator of its workshop is connected to it, and one far from it isn't.
         */
        void judgeWireless(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::ExtraData::UpdateWirelessConnection";
            if (!RE::PowerUtils::IsWithinRadiatorRange(a_own.radiator, a_own.near_) || RE::PowerUtils::IsWithinRadiatorRange(a_own.radiator, a_own.far_) ||
                gridOf(a_own.data, a_own.near_)) {
                return a_tally.leave({ BINDING }, "the lamps aren't where they should be, or have a connection already");
            }
            const bool far_ = a_own.data.UpdateWirelessConnection(a_own.far_);
            a_tally.answer(BINDING, far_, false);
            a_tally.check(BINDING, !isConnected(a_own.data, a_own.radiator, a_own.far_), "the far lamp is connected");
            const bool near_ = a_own.data.UpdateWirelessConnection(a_own.near_);
            a_tally.answer(BINDING, near_, true);
            a_tally.check(BINDING, isConnected(a_own.data, a_own.radiator, a_own.near_) && isConnected(a_own.data, a_own.near_, a_own.radiator), "the near lamp has no connection");
        }

        /**
         * What a radiator could power, by the bodies around it. False when it finds nothing: a body is there some frames after its 3D.
         */
        bool judgeAround(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "PowerUtils::GatherPotentialConnectionsAroundRadiator";
            ReferenceSet found;
            RE::PowerUtils::GatherPotentialConnectionsAroundRadiator(a_own.radiator, found);
            if (found.size() == 0) {
                return false;
            }
            const auto has = [&](RE::TESObjectREFR& a_item) {
                return isIn(found, a_item);
            };
            a_tally.answer(BINDING, has(a_own.near_), true);
            a_tally.answer(BINDING, has(a_own.far_), false);
            a_tally.check(BINDING, !has(a_own.radiator) && !has(a_own.generator) && !has(a_own.plain), "a thing that takes no power is among them");
            return true;
        }

        /**
         * Which things can go: one a recipe makes, while it is where the workshop builds. Nobody, nothing and the player can't.
         */
        void judgeScrap(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::CanScrapPlacementRef";
            constexpr float FAR_OFF = 1.0e6F;
            // whether the player can select a thing in the build mode
            static const REL::Relocation<bool(RE::TESObjectREFR&)> isSelectable{ REL::RelocationID(1229851, 2194958) };
            auto& place = a_own.plain.data.location.x;
            const auto isInArea = [&] {
                return RE::Workshop::IsReferenceWithinBuildableArea(a_own.workshop, a_own.plain);
            };
            if (!isInArea() || !RE::Workshop::WorkshopCanScrapRef(a_own.plain, false) || !isSelectable(a_own.plain)) {
                return a_tally.leave({ BINDING }, "the workshop doesn't build where the thing is, or it can't be selected or scrapped");
            }
            auto* player = static_cast<RE::TESObjectREFR*>(RE::PlayerCharacter::GetSingleton());
            const auto can = [](RE::TESObjectREFR* a_workshop, RE::TESObjectREFR* a_item, const bool a_notSelectable) {
                return RE::Workshop::CanScrapPlacementRef(a_workshop, a_item, a_notSelectable);
            };
            a_tally.answer(BINDING, can(&a_own.workshop, &a_own.plain, false), true);
            // the player could select it, so it isn't one of those he can't
            a_tally.answer(BINDING, can(&a_own.workshop, &a_own.plain, true), false);
            a_tally.answer(BINDING, can(nullptr, &a_own.plain, false), false);
            a_tally.answer(BINDING, can(&a_own.workshop, nullptr, false), false);
            a_tally.answer(BINDING, can(&a_own.workshop, player, false), false);
            const Swapped away(place, place + FAR_OFF);
            if (!isInArea()) {
                a_tally.answer(BINDING, can(&a_own.workshop, &a_own.plain, false), false);
            }
        }

        /**
         * The safety a workshop has is that of the items a settlement counts: all of them for the most it could have, and those that do
         * their work for now.
         */
        void judgeResources(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::RecalculateResources";
            constexpr float PLAIN = 7.0F;
            constexpr float UNLIT = 4.0F;
            const auto& safety = *RE::ActorValue::GetSingleton()->resourceSafety;
            // an activator: a settlement counts no static thing, whatever values it has
            auto& item = a_own.radiator;
            // the value that has a settlement count a thing
            const auto* counted = findForm<RE::ActorValueInfo>([](const RE::ActorValueInfo& a_value) {
                const char* id = a_value.GetFormEditorID();
                return std::string_view(id ? id : "") == "WorkshopResourceObject";
            });
            if (!counted) {
                return a_tally.leave({ BINDING }, "the value of what a settlement counts isn't there");
            }
            const float countedBefore = item.GetBaseActorValue(*counted);
            give(item, *counted, 1.0F);
            const float before = item.GetBaseActorValue(safety);
            const float beforeFar = a_own.far_.GetBaseActorValue(safety);
            give(a_own.far_, safety, UNLIT);
            for (const float given : { PLAIN, 2.0F * PLAIN }) {
                if (!give(item, safety, given) || !give(a_own.workshop, safety, 99.0F) || !RE::Workshop::IsResourceObject(item) || !RE::Workshop::CanProduce(item)) {
                    a_tally.leave({ BINDING }, "the thing keeps no value of its own, or a settlement doesn't count it");
                    break;
                }
                // what an item without power gives is taken off again as damage
                float all = 0.0F;
                float working = 0.0F;
                for (auto* one : { &a_own.generator, &a_own.wired, &a_own.radiator, &a_own.near_, &a_own.far_, &a_own.plain }) {
                    const float gives = RE::Workshop::IsResourceObject(*one) ? one->GetBaseActorValue(safety) : 0.0F;
                    all += gives;
                    working += RE::Workshop::CanProduce(*one) ? gives : 0.0F;
                }
                RE::Workshop::RecalculateResources(a_own.workshop);
                const float most = a_own.workshop.GetBaseActorValue(safety);
                const float now = a_own.workshop.GetActorValue(safety);
                a_tally.check(BINDING, working >= given && isNear(most, all) && isNear(now, working), [&] {
                    return std::format("the safety is {} of {}, not {} of {}", now, most, working, all);
                });
            }
            give(item, safety, before);
            give(item, *counted, countedBefore);
            give(a_own.far_, safety, beforeFar);
        }

        /**
         * A lamp that is taken out of the workshop leaves its grid, and no longer rests on what it stood on.
         */
        void judgeFinish(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::FinishDestroyItem";
            // the keyword that links an item to the one it stands on
            static const REL::Relocation<RE::BGSKeyword**> stacked{ REL::RelocationID(922838, 2689891, 922838, 4797181) };
            auto* keyword = *stacked;
            if (!keyword || !isConnected(a_own.data, a_own.generator, a_own.wired)) {
                return a_tally.leave({ BINDING }, "the lamp has no connection to lose");
            }
            a_own.wired.SetLinkedRef(&a_own.plain, keyword);
            const bool wasLinked = a_own.wired.GetLinkedRef(keyword) == &a_own.plain;
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            Reference item(&a_own.wired);
            RE::Workshop::FinishDestroyItem(context, item, false);
            a_tally.check(BINDING, !gridOf(a_own.data, a_own.wired) && !isConnected(a_own.data, a_own.generator, a_own.wired), "the lamp is still in a grid");
            a_tally.check(BINDING, wasLinked && !a_own.wired.GetLinkedRef(keyword), "the lamp is still linked to what it stood on, or never was");
        }

        /**
         * A thing whose place is in the next cell comes into that cell, and its 3D gets the mark of what is always drawn anew.
         */
        void judgeStatic(Checks& a_tally, const Own& a_own)
        {
            constexpr auto BINDING = "Workshop::MakeReferenceStatic";
            constexpr float CELL = 4096.0F;
            constexpr std::uint64_t MARK = 8;
            auto& item = a_own.plain;
            const RE::NiPointer<RE::NiAVObject> root(item.Get3D());
            const auto* before = item.GetParentCell();
            const auto* own = before && before->IsExterior() ? before->GetCoordinates() : nullptr;
            if (!root || !own) {
                return a_tally.leave({ BINDING }, "the thing isn't in a cell outside");
            }
            // towards the middle of the loaded cells, so that the next one is loaded too
            const auto* players = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            const auto* middle = players && players->IsExterior() ? players->GetCoordinates() : nullptr;
            const std::int32_t x = own->cellX + (middle && middle->cellX < own->cellX ? -1 : 1);
            const std::int32_t y = own->cellY;
            const RE::NiPoint3 place{ (static_cast<float>(x) + 0.5F) * CELL, (static_cast<float>(y) + 0.5F) * CELL, item.data.location.z };
            item.data.location.x = place.x;
            item.data.location.y = place.y;
            root->world.translate = place;
            root->flags.flags &= ~MARK;
            RE::Workshop::MakeReferenceStatic(item);
            const auto* after = item.GetParentCell();
            const auto* now = after && after->IsExterior() ? after->GetCoordinates() : nullptr;
            a_tally.check(BINDING, now && now->cellX == x && now->cellY == y, [&] {
                return std::format("it is in cell ({}, {}), not ({}, {})", now ? now->cellX : 0, now ? now->cellY : 0, x, y);
            });
            a_tally.check(BINDING, (root->flags.flags & MARK) != 0, "its 3D has no mark");
        }

        /**
         * Some static things of the game's own the workshop builds from a recipe without conditions.
         */
        std::vector<RE::TESBoundObject*> findPlains()
        {
            constexpr std::size_t MOST = 3;
            // forms of Fallout4.esm: what a mod adds may take itself away again
            constexpr RE::TESFormID OWN = 0x1000000;
            std::vector<RE::TESBoundObject*> found;
            for (const auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                const RE::TESForm* made = recipe ? recipe->createdItem : nullptr;
                const auto* model = made && made->GetFormType() == RE::ENUM_FORM_ID::kSTAT ? made->As<RE::TESModel>() : nullptr;
                if (found.size() < MOST && model && model->GetModel() && *model->GetModel() && made->GetFormID() < OWN && !recipe->conditions.head &&
                    RE::Workshop::GetRecipe(made->GetFormID()) == recipe) {
                    found.push_back(recipe->createdItem->As<RE::TESBoundObject>());
                }
            }
            return found;
        }

        bool isLoaded(const RE::ObjectRefHandle& a_handle)
        {
            const auto reference = a_handle ? a_handle.get() : Reference();
            return reference && !reference->IsDeleted() && reference->Get3D();
        }

        /**
         * Places the things: the radiator with one lamp beside it and one far off, the generator and the third lamp on the other side.
         */
        Step placeThings(Context& a_ctx, State& a_state)
        {
            const auto base = [](const RE::TESFormID a_id) {
                return RE::TESForm::GetFormByID<RE::TESBoundObject>(a_id);
            };
            auto& things = a_state.things;
            a_state.workshop = things.place(a_ctx, base(TOOLBOX), ahead(500.0F, -300.0F));
            a_state.radiator = things.place(a_ctx, base(RADIATOR), ahead(400.0F));
            a_state.near_ = things.place(a_ctx, base(LAMP), ahead(480.0F));
            a_state.far_ = things.place(a_ctx, base(LAMP), ahead(400.0F, 1800.0F));
            a_state.generator = things.place(a_ctx, base(GENERATOR), ahead(400.0F, -1800.0F));
            a_state.wired = things.place(a_ctx, base(LAMP), ahead(400.0F, -2000.0F));
            std::string bases;
            for (auto* plain : findPlains()) {
                const float aside = 300.0F + 250.0F * static_cast<float>(a_state.plains.size());
                a_state.plains.push_back(things.place(a_ctx, plain, ahead(600.0F, aside)));
                bases += std::format("{:08X} ", plain->GetFormID());
            }
            a_ctx.note("plain things", bases);
            for (const auto& handle : { a_state.workshop, a_state.radiator, a_state.near_, a_state.far_, a_state.generator, a_state.wired }) {
                if (!handle) {
                    things.removeAll(a_ctx);
                    return Step::fail("set up: a thing of the workshop wasn't placed");
                }
            }
            return a_state.phase.to(a_ctx, 1);
        }

        /**
         * Gives the toolbox a workshop's data, ties the things to it, and judges what the engine does with them. All of it happens in one
         * frame, so that nothing else sees the toolbox as the current workshop.
         */
        Step judgeWorkshop(Context& a_ctx, State& a_state)
        {
            constexpr std::uint32_t LOADING = 900;
            constexpr std::uint32_t SETTLING = 60;
            constexpr std::uint32_t TRIES = 5;
            constexpr std::uint32_t CHOOSING = 300;
            const auto waited = a_state.phase.waited(a_ctx);
            if (!a_state.plain) {
                // the first one that stays: a thing can take itself away when it isn't what a player built
                const auto stays = std::ranges::find_if(a_state.plains, isLoaded);
                if (stays != a_state.plains.end() && (waited >= CHOOSING || std::ranges::all_of(a_state.plains, isLoaded))) {
                    a_state.plain = *stays;
                }
            }
            const std::array needed{ a_state.workshop, a_state.radiator, a_state.near_, a_state.far_, a_state.generator, a_state.wired, a_state.plain };
            if (!std::ranges::all_of(needed, isLoaded)) {
                if (waited < LOADING) {
                    return Step::next();
                }
                std::string missing;
                for (std::size_t i = 0; i < needed.size(); ++i) {
                    missing += isLoaded(needed[i]) ? "" : std::format(" {}{}", i, needed[i] && needed[i].get() ? "" : " (gone)");
                }
                a_state.things.removeAll(a_ctx);
                return Step::fail("set up: the 3D never came of the things" + missing);
            }
            if (a_state.settledAt == 0) {
                a_state.settledAt = a_ctx.frame();
            }
            if (a_ctx.frame() - a_state.settledAt < SETTLING * (a_state.tries + 1)) {
                return Step::next();
            }
            const auto workshop = a_state.workshop.get();
            const auto generator = a_state.generator.get();
            const auto wired = a_state.wired.get();
            const auto radiator = a_state.radiator.get();
            const auto near_ = a_state.near_.get();
            const auto far_ = a_state.far_.get();
            const auto plain = a_state.plain.get();
            {
                // the bodies come some frames after the 3D, and the radiator finds nothing without them
                ReferenceSet found;
                RE::PowerUtils::GatherPotentialConnectionsAroundRadiator(*radiator, found);
                if (found.size() == 0 && ++a_state.tries < TRIES) {
                    return Step::next();
                }
            }
            auto* data = r38::makeExtra<ExtraData>();
            workshop->extraList->AddExtra(data);
            // a thing belongs to a workshop only when the base it is linked to has this keyword
            static const REL::Relocation<RE::BGSKeyword**> workbench{ REL::RelocationID(1152996, 2690000, 1152996, 4797288) };
            RE::BGSKeyword* keyword[]{ *workbench };
            auto& toolbox = *workshop->GetObjectReference()->As<RE::TESObjectCONT>();
            const Swapped<RE::BGSKeyword**> keywords(toolbox.keywords, keyword);
            const Swapped<std::uint32_t> keywordCount(toolbox.numKeywords, 1);
            const Own own{ *workshop, *generator, *wired, *radiator, *near_, *far_, *plain, *data };
            for (const auto* item : { &generator, &wired, &radiator, &near_, &far_, &plain }) {
                RE::Workshop::SetIsWorkshopItem(**item, true, workshop.get());
            }
            const auto* values = RE::ActorValue::GetSingleton();
            const bool hasPower = give(*generator, *values->powerGenerated, MADE) && give(*wired, *values->powerRequired, NEEDED);
            Checks tally;
            judgeSet(tally);
            {
                const Swapped current(*RE::Workshop::CurrentWorkshop, workshop->GetHandle());
                if (!judgeAround(tally, own)) {
                    tally.leave({ "PowerUtils::GatherPotentialConnectionsAroundRadiator" }, "no body around the radiator");
                }
                judgeScrap(tally, own);
                judgeResources(tally, own);
                judgeWireless(tally, own);
                data->AddConnection(*generator, *wired, nullptr);
                data->AddConnection(*plain, *far_, nullptr);
                judgeGrids(tally, own);
                if (hasPower) {
                    judgePowered(tally, own);
                    judgeEvent(tally, own);
                } else {
                    tally.leave({ "PowerUtils::PowerGrid::GatherPowered", "Workshop::HandleReferenceEvent" }, "the things keep no power of their own");
                }
                judgeFinish(tally, own);
                for (const auto* item : { &generator, &wired, &radiator, &near_, &far_, &plain }) {
                    data->RemoveItem(**item);
                }
                data->CleanUpEmptyPowerGrids();
                judgeStatic(tally, own);
            }
            a_ctx.note("grids left", std::to_string(data->powerGrid.size()));
            for (const auto* item : { &generator, &wired, &radiator, &near_, &far_, &plain }) {
                RE::Workshop::SetIsWorkshopItem(**item, false, workshop.get());
            }
            a_state.things.removeAll(a_ctx);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R46", "own-workshop", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 2000,
                .description =
                    "a toolbox of the probe's own with a workshop's data, and a generator, lamps and a radiator tied to it: the grids and what they power, the radiator's "
                    "reach, the engine's set that both fill, the workshop's safety, what can be scrapped, an item taken out, and one put into the next cell",
            },
            [](Context& ctx) -> Step {
                auto& state = ctx.state<State>();
                return state.phase.at == 0 ? placeThings(ctx, state) : judgeWorkshop(ctx, state);
            });
    }
}
