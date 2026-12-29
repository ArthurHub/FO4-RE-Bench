// What the engine works out for a place, a door, a shield and a map's marker, on a settler, a door and a cell of the bench's own.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/PlayerRegionState.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/RadioManager.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/game/Placing.h"
#include "core/probes/R38_people.h"
#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the regions of a place

        /**
         * What the function fills in: the same fields, in the same order, as PlayerRegionState has from its sounds on.
         */
        struct RegionData
        {
            RE::BSTArray<RE::TESRegionSound*> sounds;
            RE::BSTArray<RE::TESRegion*> borders;
            RE::TESRegion* weather = nullptr;
            RE::BGSMusicType* music = nullptr;
            float occlusion = -1.0F;
            float distance = -1.0F;
            bool inBorder = false;
            bool hasBorder = false;
        };

        static_assert(offsetof(RegionData, weather) == 0x30);
        static_assert(offsetof(RegionData, inBorder) == 0x48);

        /**
         * One kind of data of an own region, with a vtable that only says which kind it is.
         */
        struct RegionPart
        {
            const std::uintptr_t* vtable = nullptr;
            bool overrides = true;
            bool ignored = false;
            std::uint8_t priority = 50;
            void* music = nullptr;
            void* const* sounds = nullptr;
            std::uint64_t capacity = 0;
            std::uint32_t count = 0;
        };

        static_assert(offsetof(RegionPart, sounds) == 0x18);
        static_assert(offsetof(RegionPart, count) == 0x28);

        RE::REGION_DATA_ID saysSound(void*)
        {
            return RE::REGION_DATA_ID::kSoundID;
        }

        RE::REGION_DATA_ID saysWeather(void*)
        {
            return RE::REGION_DATA_ID::kWeatherID;
        }

        /**
         * A node of a BSSimpleList of the bench's own.
         */
        struct ListNode
        {
            const void* item = nullptr;
            const ListNode* next = nullptr;
        };

        /**
         * An own exterior cell with one own region, a square: inside it the region's sounds, music and weathers are the place's, and the cell
         * is at a border while its corners are inside the region. Outside only the region's two numbers count.
         */
        void judgeRegions(Checks& a_tally)
        {
            constexpr auto BINDING = "PlayerRegionState::DetermineRegionStateFromLocation";
            constexpr std::size_t CORNERS_AT = 0x1C;
            constexpr std::uint32_t BORDER = 1 << 6;
            std::array<std::uintptr_t, 8> soundTable{};
            std::array<std::uintptr_t, 8> weatherTable{};
            soundTable[3] = reinterpret_cast<std::uintptr_t>(&saysSound);
            weatherTable[3] = reinterpret_cast<std::uintptr_t>(&saysWeather);
            std::array<std::byte, 0x40> song{};
            std::array<std::uint64_t, 3> noises{};
            const std::array<void*, 3> sounds{ &noises[0], &noises[1], &noises[2] };
            RegionPart soundPart{ .vtable = soundTable.data(), .music = song.data(), .sounds = sounds.data(), .capacity = 3, .count = 3 };
            RegionPart weatherPart{ .vtable = weatherTable.data() };
            const ListNode secondPart{ .item = &weatherPart };
            const ListNode parts{ .item = &soundPart, .next = &secondPart };

            Blank<RE::TESRegion> region;
            region->dataList = reinterpret_cast<RE::TESRegionDataList*>(const_cast<ListNode*>(&parts));
            region->lodDistanceModifier = 0.25F;
            region->occlusionAccuracy = 9999.0F;

            struct World
            {
                float x;
                float y;
            };

            struct Case
            {
                float reach;
                World place;
                bool border;
                bool inside;
                bool atBorder;
            };

            // the cell goes from (0, 0) to (4096, 4096)
            const std::array cases{
                Case{ 10000.0F, { 100.0F, 200.0F }, true, true, true },
                Case{ 1000.0F, { 100.0F, 200.0F }, true, true, false },
                Case{ 1000.0F, { 100.0F, 200.0F }, false, true, false },
                Case{ 1000.0F, { 3000.0F, 200.0F }, false, false, false },
            };
            auto* extra = r38::makeExtra<RE::ExtraRegionList>();
            std::array<std::uint64_t, 4> regions{};
            regions[1] = reinterpret_cast<std::uint64_t>(&*region);
            extra->regionList = reinterpret_cast<RE::TESRegionList*>(regions.data());
            auto* list = new RE::ExtraDataList;
            list->AddExtra(extra);
            Blank<RE::TESObjectCELL> cell;
            std::array<std::byte, 0x80> exterior{};
            at<void*>(&cell->cellData, 0) = exterior.data();
            at<RE::ExtraDataList*>(&cell->extraList, 0) = list;
            for (const auto& one : cases) {
                std::array<RE::TESRegionPoint, 4> corners{};
                corners[0].point = { -one.reach, -one.reach };
                corners[1].point = { one.reach, -one.reach };
                corners[2].point = { one.reach, one.reach };
                corners[3].point = { -one.reach, one.reach };
                std::array<ListNode, 4> outline;
                for (std::size_t i = 0; i < outline.size(); ++i) {
                    outline[i] = { .item = &corners[i], .next = i + 1 < outline.size() ? &outline[i + 1] : nullptr };
                }
                Blank<RE::TESRegionPointList> points;
                at<ListNode>(&*points, 0) = outline[0];
                at<std::array<float, 4>>(&*points, CORNERS_AT) = { -one.reach, -one.reach, one.reach, one.reach };
                points->pointCount = 4;
                const ListNode outlines{ .item = &*points };
                at<const void*>(&region->pointLists, 0) = &outlines;
                region->formFlags = one.border ? BORDER : 0;
                RegionData data;
                data.weather = &*region;
                data.music = reinterpret_cast<RE::BGSMusicType*>(noises.data());
                RE::PlayerRegionState::DetermineRegionStateFromLocation(*cell, RE::NiPoint3(one.place.x, one.place.y, 0.0F), reinterpret_cast<RE::PlayerRegionState::Data&>(data));
                bool sameSounds = data.sounds.size() == (one.inside ? sounds.size() : 0);
                for (std::uint32_t i = 0; sameSounds && i < data.sounds.size(); ++i) {
                    sameSounds = static_cast<void*>(data.sounds[i]) == sounds[i];
                }
                const bool holds = sameSounds && data.weather == (one.inside ? &*region : nullptr) &&
                                   static_cast<void*>(data.music) == (one.inside ? static_cast<void*>(song.data()) : nullptr) && isNear(data.distance, 0.25F) &&
                                   isNear(data.occlusion, 9999.0F) && data.hasBorder == (one.border && one.inside) && data.inBorder == one.atBorder &&
                                   data.borders.size() == (one.border ? 1U : 0U);
                a_tally.check(BINDING, holds, [&] {
                    return std::format("at ({}, {}) with a region of {}: {} sounds, weather {}, music {}, {} and {}, borders {} {} {}",
                        one.place.x,
                        one.place.y,
                        one.reach,
                        data.sounds.size(),
                        data.weather != nullptr,
                        data.music != nullptr,
                        data.distance,
                        data.occlusion,
                        data.hasBorder,
                        data.inBorder,
                        data.borders.size());
                });
            }
            extra->regionList = nullptr;
            r38::destroyList(list);
        }

        // ---- the shield

        /**
         * Something with 3D in the settler's shield slot, asked as the player's functions do: it is hidden with a weapon out alone, and only
         * what is worn as armor or a light.
         */
        void judgeShield(Checks& a_tally, RE::Actor& a_actor)
        {
            constexpr auto HIDE = "PlayerCharacter::HideShield";
            constexpr auto SHOW = "PlayerCharacter::ShowShield";
            constexpr std::size_t STATE = 0x134;
#ifdef ENABLE_FALLOUT_VR
            constexpr std::uint32_t SHIFT = 2;
#else
            constexpr std::uint32_t SHIFT = 1;
#endif
            constexpr std::uint32_t BITS = 7U << SHIFT;
            constexpr std::uint32_t DRAWN = 3U << SHIFT;
            const auto slot = a_actor.GetShieldObject();
            const auto biped = a_actor.GetBiped(false);
            const auto* armor = findForm<RE::TESObjectARMO>([](const RE::TESObjectARMO&) {
                return true;
            });
            const auto* key = findForm<RE::TESObjectMISC>([](const RE::TESObjectMISC&) {
                return true;
            });
            if (slot < 0 || !biped || !armor || !key) {
                return a_tally.leave({ HIDE, SHOW }, "the settler has no shield slot");
            }
            auto& self = reinterpret_cast<RE::PlayerCharacter&>(a_actor);
            auto& part = *biped->GetBipObject(static_cast<RE::BIPED_OBJECT>(slot));
            const RE::NiPointer<RE::NiAVObject> node(new RE::NiNode(0));
            const Swapped clone(part.partClone, node);
            auto& worn = at<const RE::TESForm*>(&part, 0);
            const Swapped keepForm(worn, static_cast<const RE::TESForm*>(armor));
            auto& state = at<std::uint32_t>(&a_actor, STATE);
            const Swapped keepState(state, state & ~BITS);
            const auto hidden = [&] {
                return node->GetAppCulled();
            };
            self.HideShield();
            a_tally.check(HIDE, !hidden(), "it hides the shield without a weapon out");
            state |= DRAWN;
            self.HideShield();
            const bool gone = hidden();
            a_tally.check(HIDE, gone, "the shield isn't hidden with a weapon out");
            if (gone) {
                self.ShowShield();
                a_tally.check(SHOW, !hidden(), "the shield stays hidden");
            }
            worn = key;
            node->SetAppCulled(false);
            self.HideShield();
            a_tally.check(HIDE, !hidden(), "it hides what is neither armor nor a light");
            node->SetAppCulled(true);
            self.ShowShield();
            a_tally.check(SHOW, hidden(), "it shows what is neither armor nor a light");
        }

        // ---- the reference a marker goes on

        /**
         * A way to a place, as far as the function reads it: the spaces on it, the doors, and whether it isn't known.
         */
        struct Way
        {
            const void* spaces = nullptr;
            std::uint64_t spaceCapacity = 0;
            std::uint32_t spaceCount = 0;
            const void* doors = nullptr;
            std::uint64_t doorCapacity = 0;
            std::uint32_t doorCount = 0;
            std::array<std::uint64_t, 3> between{};
            bool unknown = false;
        };

        static_assert(offsetof(Way, spaceCount) == 0x10);
        static_assert(offsetof(Way, doors) == 0x18);
        static_assert(offsetof(Way, doorCount) == 0x28);
        static_assert(offsetof(Way, unknown) == 0x48);

        /**
         * The settler as the target, in the player's world, in another one and inside, with and without a way to him.
         */
        void judgeTracking(Checks& a_tally, RE::Actor& a_actor)
        {
            constexpr auto BINDING = "MapMarker::GetTrackingRef";
            using Scope = RE::MapMarker::MARKER_SCOPE;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* world = player->GetWorldSpace();
            const auto top = [](RE::TESWorldSpace* a_world) {
                while (a_world && a_world->parentWorld) {
                    a_world = a_world->parentWorld;
                }
                return a_world;
            };
            auto* other = findForm<RE::TESWorldSpace>([&](RE::TESWorldSpace& a_world) {
                return top(&a_world) != top(world);
            });
            if (!world || !other || a_actor.parentCell != player->parentCell) {
                return a_tally.leave({ BINDING }, "the settler isn't in the player's cell of a world");
            }
            const auto target = a_actor.GetHandle();
            const auto door = player->GetHandle();
            const RE::ObjectRefHandle none;
            // a door of a way is a reference and two more numbers
            const std::array<std::uint64_t, 6> doors{ reinterpret_cast<std::uint64_t>(static_cast<RE::TESObjectREFR*>(player)) };
            const std::array<std::uint64_t, 8> spaces{};
            const auto look = [&](const char* a_what, Way* a_way, const Scope a_scope, const bool a_validate, const RE::ObjectRefHandle& a_wanted) {
                const auto got = RE::MapMarker::GetTrackingRef(target, reinterpret_cast<RE::TeleportPath*>(a_way), a_scope, a_validate);
                a_tally.check(BINDING, got == a_wanted, [&] {
                    return std::format("{}: {}, not {}",
                        a_what,
                        got == target ? "the target" : (got == door ? "the door" : "none"),
                        a_wanted == target ? "the target" : (a_wanted == door ? "the door" : "none"));
                });
            };
            Way throughDoor{ .doors = doors.data(), .doorCapacity = 1, .doorCount = 1 };
            Way sameSpace{ .spaces = spaces.data(), .spaceCapacity = 1, .spaceCount = 1 };
            Way lost{ .doors = doors.data(), .doorCapacity = 1, .doorCount = 1, .unknown = true };
            look("no way, in the player's world", nullptr, Scope::kWorld, false, target);
            look("no way, in the player's cell", nullptr, Scope::kLocal, false, target);
            look("no way where one is needed", nullptr, Scope::kWorld, true, none);
            look("no way in the cell where one is needed", nullptr, Scope::kLocal, true, none);
            look("a way through a door, on the local map", &throughDoor, Scope::kLocal, true, door);
            look("a way in the same space, on the local map", &sameSpace, Scope::kLocal, true, target);
            look("a way in the same space, on the world map", &sameSpace, Scope::kWorld, true, target);
            Blank<RE::TESObjectCELL> cell;
            cell->worldSpace = other;
            {
                const Swapped elsewhere(a_actor.parentCell, &*cell);
                look("no way, in another world", nullptr, Scope::kWorld, false, none);
                look("no way, in another cell", nullptr, Scope::kLocal, false, none);
                look("a way that isn't known", &lost, Scope::kLocal, true, none);
                look("a way through a door from another cell", &throughDoor, Scope::kLocal, true, door);
                cell->worldSpace = world;
                look("no way, in another cell of the player's world", nullptr, Scope::kWorld, false, target);
            }
        }

        // ---- a door

        /**
         * A locked door: one who doesn't own it leaves it locked, and its owner unlocks it. The visitor never ends the pass.
         */
        void judgeDoor(Checks& a_tally, RE::TESObjectREFR& a_door, RE::Actor& a_actor)
        {
            constexpr auto BINDING = "AIProcessUtils::UnLockDoorsatLocation";
            constexpr auto LOCKED = static_cast<std::uint8_t>(RE::REFR_LOCK::Flags::kLocked);
            // the engine compares with the base the actor was placed from, not with the copy a leveled one gets
            auto* own = a_actor.GetOriginalObjectReference();
            auto* stranger = findForm<RE::TESNPC>([&](const RE::TESNPC& a_npc) {
                return &a_npc != own && &a_npc != a_actor.GetNPC() && &a_npc != RE::PlayerCharacter::GetSingleton()->GetNPC();
            });
            auto* lock = a_door.AddLock();
            if (!own || !stranger || !lock) {
                return a_tally.leave({ BINDING }, "no lock, or no other person");
            }
            for (RE::TESForm* owner : std::initializer_list<RE::TESForm*>{ stranger, own }) {
                a_door.SetOwner(owner);
                lock->SetLocked(true);
                const bool before = (lock->flags & LOCKED) != 0;
                const bool ends = RE::AIProcessUtils::UnLockDoorsatLocation(&a_door, &a_actor);
                const bool after = (lock->flags & LOCKED) != 0;
                a_tally.check(BINDING, before && !ends && after == (owner == stranger), [&] {
                    return std::format("{} door is {} and then {}; the pass ends: {}",
                        owner == own ? "his own" : "a stranger's",
                        before ? "locked" : "open",
                        after ? "locked" : "open",
                        ends);
                });
            }
            lock->SetLocked(true);
            static_cast<void>(RE::AIProcessUtils::UnLockDoorsatLocation(&a_door, nullptr));
            a_tally.check(BINDING, (lock->flags & LOCKED) != 0, "nobody unlocks it");
            lock->SetLocked(false);
        }

        /**
         * The door as a radio: a radio that is on is open, one that is off closed, and it takes one entry of the radios' table however often
         * it is registered.
         */
        void judgeRadio(Checks& a_tally, RE::TESObjectREFR& a_door)
        {
            constexpr auto BINDING = "RadioManager::RegisterRadioReceiver";
            using State = RE::BGSOpenCloseForm::OPEN_STATE;
            // how many entries the radios' table has, and how many of them are free: it has none before the first radio, and grows
            static const REL::Relocation<std::int32_t*> size{ REL::RelocationID(399110, 2664046) };
            static const REL::Relocation<std::int32_t*> free{ REL::RelocationID(1299971, 2664047) };
            const auto radios = [&] {
                return *size - *free;
            };
            const auto before = radios();
            const auto isOpen = [&] {
                const auto state = RE::BGSOpenCloseForm::GetOpenState(&a_door);
                return state == State::kOpen || state == State::kOpening;
            };
            RE::TESObjectACTIDefs::RadioReceiverData data{};
            data.volume = 0.0F;
            for (const bool active : { false, true, false }) {
                data.active = active;
                RE::RadioManager::RegisterRadioReceiver(a_door, data);
                const auto now = radios();
                a_tally.check(BINDING, isOpen() == active && now == before + 1, [&] {
                    return std::format("a radio that is {}: {}, {} radios after {}", active ? "on" : "off", isOpen() ? "open" : "closed", now, before);
                });
            }
            RE::RadioManager::UnregisterRadioReceiver(a_door);
        }

        /**
         * The first physics body under an object, null for none.
         */
        RE::hknpBody* findBody(RE::NiAVObject* a_object)
        {
            if (!a_object) {
                return nullptr;
            }
            if (const auto* collision = netimmerse_cast<RE::bhkNPCollisionObject*>(a_object->collisionObject.get())) {
                if (const auto* body = collision->GetBody()) {
                    return const_cast<RE::hknpBody*>(body);
                }
            }
            if (auto* node = a_object->IsNode()) {
                for (const auto& child : node->children) {
                    if (auto* body = findBody(child.get())) {
                        return body;
                    }
                }
            }
            return nullptr;
        }

        /**
         * The body of a thing goes into a trigger, the settler, twice and out once: the thing is in it alone, and only until then. Nothing else
         * is ever in that trigger.
         */
        void judgeTrigger(Checks& a_tally, const RE::ObjectRefHandle& a_thing, const RE::ObjectRefHandle& a_trigger)
        {
            auto trigger = a_trigger.get();
            const auto thing = a_thing.get();
            auto* body = thing ? findBody(thing->Get3D()) : nullptr;
            if (!body) {
                return a_tally.leave({ "ActiveTriggers::BodyInTrigger", "ActiveTriggers::BodyLeftTrigger", "ActiveTriggers::GetNumRefsInTrigger" }, "the thing has no body");
            }
            const auto look = [&](const char* a_binding, const bool a_in) {
                const bool isIn = RE::ActiveTriggers::IsRefInTrigger(a_thing, a_trigger);
                const auto count = RE::ActiveTriggers::GetNumRefsInTrigger(a_trigger);
                const auto others = RE::ActiveTriggers::GetNumRefsInTrigger(a_thing);
                a_tally.check(a_binding, isIn == a_in, [&] {
                    return std::format("the thing is {} the trigger", isIn ? "in" : "out of");
                });
                a_tally.check("ActiveTriggers::GetNumRefsInTrigger", count == (a_in ? 1U : 0U) && others == 0, [&] {
                    return std::format("{} in the trigger, {} in the thing", count, others);
                });
            };
            if (RE::ActiveTriggers::GetNumRefsInTrigger(a_trigger) != 0) {
                a_tally.check("ActiveTriggers::GetNumRefsInTrigger", false, "a new settler has somebody in it");
                return;
            }
            RE::ActiveTriggers::BodyInTrigger(*body, trigger);
            look("ActiveTriggers::BodyInTrigger", true);
            RE::ActiveTriggers::BodyInTrigger(*body, trigger);
            look("ActiveTriggers::BodyInTrigger", true);
            RE::ActiveTriggers::BodyLeftTrigger(*body, trigger);
            look("ActiveTriggers::BodyLeftTrigger", false);
        }

        void ignoreChange(void*, std::uint32_t)
        {}

        /**
         * The door as a special reference that was made in game, at a location of the bench's own: it is off the location's list after it, and
         * another one stays. The door's flag says that it was made in game.
         */
        void judgeSpecial(Checks& a_tally, RE::TESObjectREFR& a_door)
        {
            constexpr std::size_t ADD_CHANGE = 0x0D;
            constexpr std::uint16_t MADE_IN_GAME = 1;
            constexpr std::uint32_t OTHER = 0xFF7FFFFE;
            auto* type = findForm<RE::BGSLocationRefType>([](const RE::BGSLocationRefType&) {
                return true;
            });
            if (!type || !a_door.extraList) {
                return a_tally.leave({ "TESObjectREFR::CleanUpNewSpecialRef" }, "no type, or the door has no extra data");
            }
            std::array<std::uintptr_t, 0x80> table{};
            table[ADD_CHANGE] = reinterpret_cast<std::uintptr_t>(&ignoreChange);
            Blank<RE::BGSLocation> location;
            at<const void*>(&*location, 0) = table.data();
            auto& list = location->newSpecialRefs;
            list.emplace_back(type, OTHER);
            const auto flags = a_door.inGameFormFlags;
            location->AddNewSpecialRef(&a_door, type);
            const bool added = list.size() == 2 && list[1].second == a_door.GetFormID();
            a_door.inGameFormFlags = static_cast<std::uint16_t>(flags & ~MADE_IN_GAME);
            RE::TESObjectREFR::CleanUpNewSpecialRef(a_door);
            const auto without = list.size();
            a_door.inGameFormFlags = static_cast<std::uint16_t>(flags | MADE_IN_GAME);
            RE::TESObjectREFR::CleanUpNewSpecialRef(a_door);
            a_door.inGameFormFlags = flags;
            a_tally.check("TESObjectREFR::CleanUpNewSpecialRef", added && without == 2 && list.size() == 1 && list[0].second == OTHER, [&] {
                return std::format("added {}, {} on the list for a door that wasn't made in game, {} for one that was", added, without, list.size());
            });
            a_door.extraList->SetLocation(nullptr);
            list.clear();
            list.shrink_to_fit();
        }

        /**
         * Who is spoken to: the settler's target, the door, is forgotten when the door goes, and the player's, the settler, only when the
         * settler goes. The player's own target comes back.
         */
        void judgeForgetting(Checks& a_tally, const RE::ObjectRefHandle& a_door, const RE::ObjectRefHandle& a_settler, RE::Actor& a_actor)
        {
            auto* lists = RE::ProcessLists::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto door = a_door.get();
            const auto playersBefore = player->dialogueItemTarget;
            player->dialogueItemTarget = a_settler;
            a_actor.dialogueItemTarget = a_door;
            lists->ReferDestructorNullOut(door.get());
            const bool doorGone = !a_actor.dialogueItemTarget;
            const bool settlerStays = player->dialogueItemTarget == a_settler;
            lists->ReferDestructorNullOut(&a_actor);
            const bool settlerGone = !player->dialogueItemTarget;
            player->dialogueItemTarget = playersBefore;
            a_tally.check("ProcessLists::ReferDestructorNullOut", doorGone && settlerStays && settlerGone, [&] {
                return std::format("the settler's target is gone {}; the player's stays {} and then goes {}", doorGone, settlerStays, settlerGone);
            });
        }

        struct RefsState
        {
            Phase phase;
            RE::ObjectRefHandle settler;
            RE::ObjectRefHandle door;
            RE::ObjectRefHandle thing;
        };

        /**
         * Places something of the bench's own far above the player.
         */
        RE::ObjectRefHandle placeAbove(Context& ctx, RE::TESBoundObject& a_base)
        {
            auto spot = RE::PlayerCharacter::GetSingleton()->data.location;
            spot.z += 600.0F;
            const auto handle = f4cf::game::placeInWorld(a_base, spot, 0.0F);
            if (const auto reference = handle.get()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        RE::ObjectRefHandle placeDoor(Context& ctx)
        {
            auto* base = findForm<RE::TESObjectDOOR>([](RE::TESObjectDOOR& a_door) {
                const auto* model = a_door.GetModel();
                return a_door.numKeywords == 0 && model && *model;
            });
            return base ? placeAbove(ctx, *base) : RE::ObjectRefHandle();
        }

        Step ownReferences(Context& ctx)
        {
            constexpr std::uint32_t LONGEST = 300;
            auto& state = ctx.state<RefsState>();
            if (!state.settler) {
                state.settler = placeSettler(ctx);
                state.door = placeDoor(ctx);
                // a 10mm pistol, whose body moves by itself
                if (auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x4822)) {
                    state.thing = placeAbove(ctx, *pistol);
                }
                return state.settler && state.door && state.thing ? Step::next() : Step::fail("no settler, door or pistol placed");
            }
            const auto finish = [&](const Step& a_step) {
                removeSettler(ctx, state.settler);
                removeSettler(ctx, state.door);
                removeSettler(ctx, state.thing);
                return a_step;
            };
            const auto actor = r38::loadedActor(state.settler);
            const auto door = state.door.get();
            if (!actor || !door || !door->Get3D()) {
                return state.phase.waited(ctx) < LONGEST ? Step::next() : finish(Step::fail("the settler or the door isn't loaded"));
            }
            // its body comes some frames after its 3D
            if (const auto thing = state.thing.get(); thing && !findBody(thing->Get3D()) && state.phase.waited(ctx) < LONGEST) {
                return Step::next();
            }
            Checks tally;
            judgeRegions(tally);
            judgeShield(tally, *actor);
            judgeTracking(tally, *actor);
            judgeDoor(tally, *door, *actor);
            judgeRadio(tally, *door);
            judgeTrigger(tally, state.thing, state.settler);
            judgeSpecial(tally, *door);
            judgeForgetting(tally, state.door, state.settler, *actor);
            return finish(tally.result(ctx));
        }

        REBENCH_PROBE("R43", "own-references", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world", "exterior" },
                .frameBudget = 600,
                .description = "an own region, an own settler's shield, a map marker's reference, and an own door that is unlocked, made a radio and put in a trigger",
            },
            ownReferences);
    }
}
