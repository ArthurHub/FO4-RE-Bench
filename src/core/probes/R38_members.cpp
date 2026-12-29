// Probes of functions that read or write members only: each is called on zeroed memory of the class with values the probe put there,
// so nothing of the game's is touched. The few that ask the scene do it on a settler of the probe's own.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BGSSynchronizedAnimationInstance.h"
#include "RE/Bethesda/BSGameSound.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/CombatGroup.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/ProcessLists.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/Utilities.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R38_common.h"
#include "core/probes/R38_people.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r38_members
{
    namespace
    {
        using namespace r38;
        using common::fEqual;
        using d_common::placeSettler;
        using d_common::removeSettler;

        // ------------------------------------------------------------------------------------ on memory of the probe's own

        /**
         * A widget shown for a while: it ends as many milliseconds after its start as it was given, is timed, and is no longer shown for good.
         */
        void judgeWidget(Tally& a_tally)
        {
            for (const std::uint32_t milliseconds : { 1234U, 60000U }) {
                Blank<RE::HUDComponentBase> widget;
                widget->widgetDisplayEnabled = true;
                widget->EnableWidgetDisplayMS(milliseconds);
                a_tally.check("HUDComponentBase::EnableWidgetDisplayMS",
                    widget->displayStartTime != 0 && widget->displayEndTime - widget->displayStartTime == milliseconds && widget->displayTimed && !widget->widgetDisplayEnabled,
                    [&] {
                        return std::format("from {} to {} for {} ms", widget->displayStartTime, widget->displayEndTime, milliseconds);
                    });
            }
        }

        /**
         * What a fighter keeps of two people he couldn't reach. The one asked for is found by his handle, the present target for null, and
         * somebody else isn't there. The distance is the entry's last number; a neighbour that gives another of its numbers fails.
         */
        void judgeUnreachable(Tally& a_tally, RE::Actor& a_first, RE::Actor& a_second)
        {
            constexpr std::size_t ENTRY = 0x28;
            constexpr std::size_t DISTANCE = 0x20;
            alignas(16) std::array<std::byte, 2 * ENTRY> entries{};
            const auto fill = [&](const std::size_t a_index, RE::Actor& a_who, const float a_distance) {
                const auto handle = RE::ActorHandle(&a_who).native_handle();
                std::memcpy(&entries[a_index * ENTRY], &handle, sizeof(handle));
                for (std::size_t at = 4; at < ENTRY; at += 4) {
                    const float other = 1000.0F + static_cast<float>(at);
                    std::memcpy(&entries[a_index * ENTRY + at], &other, sizeof(other));
                }
                std::memcpy(&entries[a_index * ENTRY + DISTANCE], &a_distance, sizeof(a_distance));
            };
            fill(0, a_first, 111.0F);
            fill(1, a_second, 222.0F);

            // an array over the probe's entries: its data at 0 and its size at 0x10
            const auto with = [&](const std::uint32_t a_count, const auto& a_ask) {
                Blank<RE::CombatController> controller;
                controller->target = RE::ActorHandle(&a_second);
                Blank<RE::CombatState> state;
                auto* raw = reinterpret_cast<std::byte*>(&*state);
                const auto* data = entries.data();
                std::memcpy(raw, &data, sizeof(data));
                std::memcpy(raw + 0x10, &a_count, sizeof(a_count));
                state->controller = &*controller;
                a_ask(*state);
            };
            const auto ask = [&](RE::CombatState& a_state, RE::Actor* a_who, const std::byte* a_entry, const float a_distance) {
                a_tally.pointer("CombatState::GetUnreachableTarget", reinterpret_cast<const std::byte*>(a_state.GetUnreachableTarget(a_who)), a_entry);
                const float distance = a_state.GetUnreachableTargetDistance(a_who);
                a_tally.check("CombatState::GetUnreachableTargetDistance", fEqual(distance, a_distance), [&] {
                    return std::format("{} for {}", distance, a_distance);
                });
            };
            with(2, [&](RE::CombatState& a_state) {
                ask(a_state, &a_first, &entries[0], 111.0F);
                ask(a_state, &a_second, &entries[ENTRY], 222.0F);
                ask(a_state, nullptr, &entries[ENTRY], 222.0F);
            });
            with(1, [&](RE::CombatState& a_state) {
                ask(a_state, &a_second, nullptr, 0.0F);
                ask(a_state, nullptr, nullptr, 0.0F);
            });
        }

        /**
         * Which sound the engine's own stop was called on.
         */
        struct Stopped
        {
            static inline const void* sound = nullptr;

            static inline bool isFading = false;

            static bool stop(const void* a_sound, const bool a_fade)
            {
                sound = a_sound;
                isFading = a_fade;
                return true;
            }
        };

        /**
         * A sound is stopped by its class's own stop, which is told whether to fade, and one flag of its other flags is cleared. The class's functions are the probe's: any other
         * slot would call null.
         */
        void judgeStop(Tally& a_tally)
        {
            constexpr std::size_t STOP = 0x14;
            constexpr std::uint32_t CLEARED = 0x2000;
            std::array<void*, 0x30> slots{};
            slots[STOP] = reinterpret_cast<void*>(&Stopped::stop);
            Blank<RE::BSGameSound> sound;
            void* const* table = slots.data();
            std::memcpy(static_cast<void*>(&*sound), &table, sizeof(table));
            for (const bool isFading : { true, false }) {
                sound->flags = 0xFFFFFFFF;
                Stopped::sound = nullptr;
                sound->Stop(isFading);
                a_tally.check("BSGameSound::Stop", Stopped::sound == &*sound && Stopped::isFading == isFading && sound->flags == ~CLEARED, [&] {
                    return std::format("{} by its class, flags {:X}", Stopped::sound == &*sound ? "stopped" : "not stopped", sound->flags);
                });
            }
        }

        /**
         * The counters of a face's textures go to 0 and the rest stays: the reference count before them isn't one of them.
         */
        void judgeFaceReset(Tally& a_tally)
        {
            Blank<RE::BSFaceGenUtils::FaceGenData> data;
            std::memset(static_cast<void*>(&*data), 0x5A, sizeof(RE::BSFaceGenUtils::FaceGenData));
            for (auto& texture : data->textures) {
                std::memset(static_cast<void*>(&texture), 0, sizeof(texture));
            }
            data->Reset();
            std::uint32_t head = 0;
            std::memcpy(&head, &*data, sizeof(head));
            a_tally.check("BSFaceGenUtils::FaceGenData::Reset",
                data->layerCount == 0 && data->stamp == 0 &&
                    std::ranges::all_of(data->lru,
                        [](const std::uint32_t a_layer) {
                            return a_layer == 0;
                        }) &&
                    head == 0x5A5A5A5A,
                [&] {
                    return std::format("{} layers, stamp {}", data->layerCount, data->stamp);
                });
        }

        /**
         * A paired animation with one character that takes part and one that has left it: only the first is found. An address that looks at the
         * handles alone finds both.
         */
        void judgeCharacters(Tally& a_tally, RE::Actor& a_in, RE::Actor& a_out)
        {
            constexpr std::size_t CHARACTER = 0x150;
            constexpr std::size_t REFERENCE = 0x108;
            constexpr std::size_t TAKES_PART = 0x142;
            alignas(16) std::array<std::byte, 2 * CHARACTER> characters{};
            const auto fill = [&](const std::size_t a_index, RE::Actor& a_who, const bool a_takesPart) {
                const auto handle = a_who.GetHandle().native_handle();
                std::memcpy(&characters[a_index * CHARACTER + REFERENCE], &handle, sizeof(handle));
                characters[a_index * CHARACTER + TAKES_PART] = static_cast<std::byte>(a_takesPart);
            };
            fill(0, a_out, false);
            fill(1, a_in, true);
            Blank<RE::BGSSynchronizedAnimationInstance> scene;
            auto* raw = reinterpret_cast<std::byte*>(&*scene);
            const auto* data = characters.data();
            constexpr std::uint32_t COUNT = 2;
            std::memcpy(raw + 0x10, &data, sizeof(data));
            std::memcpy(raw + 0x20, &COUNT, sizeof(COUNT));
            a_tally.answer("BGSSynchronizedAnimationInstance::ContainsCharacterRefr", scene->ContainsCharacterRefr(a_in.GetHandle(), false), true);
            a_tally.answer("BGSSynchronizedAnimationInstance::ContainsCharacterRefr", scene->ContainsCharacterRefr(a_out.GetHandle(), false), false);
        }

        /**
         * A group that gives up its search: the count, the place, the radius and the times go back to none, and what lies before and between
         * them stays.
         */
        void judgeClearSearch(Tally& a_tally)
        {
            Blank<RE::CombatGroup> group;
            group->searchCount = 3;
            group->unk09C = 77;
            group->searchRadius = 900.0F;
            group->searchCenter.point = { 1.0F, 2.0F, 3.0F };
            float started = 12.0F;
            std::memcpy(static_cast<void*>(&group->searchStartedTime), &started, sizeof(started));
            group->ClearSearch();
            std::memcpy(&started, &group->searchStartedTime, sizeof(started));
            const auto& center = group->searchCenter.point;
            a_tally.check("CombatGroup::ClearSearch",
                group->searchCount == 0 && group->unk09C == 77 && fEqual(group->searchRadius, 0.0F) && started < -1e30F && !fEqual(center.x, 1.0F) && !fEqual(center.z, 3.0F),
                [&] {
                    return std::format("{} searches, radius {}, started at {}", group->searchCount, group->searchRadius, started);
                });
        }

        /**
         * One attack somebody saw, in a list of the probe's own. It is found by its type, victim, criminal, witness and number, and not when one
         * of them is another's: victim and criminal the other way round fail too.
         */
        void judgeCrimes(Tally& a_tally, RE::Actor& a_criminal, RE::Actor& a_victim)
        {
            const std::string binding = "ProcessLists::IsCrimeinGlobalCrimeList";
            using CRIME_TYPE = RE::PackageNS::CRIME_TYPE;
            constexpr std::uint32_t ANY = 0xFFFFFFFF;
            Blank<RE::Crime> crime;
            crime->type = CRIME_TYPE::kAttack;
            crime->victim = a_victim.GetHandle();
            crime->criminal = RE::ActorHandle(&a_criminal);
            crime->crimeNumber = 42;

            struct
            {
                RE::Crime* crime;
                void* next;
            } node{ &*crime, nullptr };

            Blank<RE::ProcessLists> lists;
            lists->globalCrimes[std::to_underlying(CRIME_TYPE::kAttack)] = reinterpret_cast<RE::BSSimpleList<RE::Crime*>*>(&node);
            const auto ask =
                [&](RE::Actor* a_of, RE::Actor* a_by, RE::Actor* a_witness, const CRIME_TYPE a_type, const std::uint32_t a_number, const bool a_wanted, const char* a_what) {
                    a_tally.answer(binding, lists->IsCrimeinGlobalCrimeList(a_of, a_by, a_witness, a_type, nullptr, a_number), a_wanted, [&] {
                        return std::string(a_what);
                    });
                };
            ask(&a_victim, &a_criminal, nullptr, CRIME_TYPE::kAttack, ANY, true, "the crime itself");
            ask(nullptr, &a_criminal, nullptr, CRIME_TYPE::kAttack, 42, true, "by its number, for any victim");
            ask(&a_criminal, &a_victim, nullptr, CRIME_TYPE::kAttack, ANY, false, "victim and criminal the other way round");
            ask(&a_victim, &a_criminal, nullptr, CRIME_TYPE::kAttack, 41, false, "another crime's number");
            ask(&a_victim, &a_criminal, nullptr, CRIME_TYPE::kSteal, ANY, false, "another type");
            ask(&a_victim, &a_criminal, &a_victim, CRIME_TYPE::kAttack, ANY, false, "a witness who doesn't know of it");
        }

        // ------------------------------------------------------------------------------------ in the scene

        /**
         * Whether a target is inside the angle an attack strikes: the attacker is turned 60 degrees away from the player, and the attack's angle
         * and its multiplier are varied around that. The difference it gives is in degrees; without an attack in the angle the answer is no.
         */
        void judgeStrikeAngle(Tally& a_tally, RE::Actor& a_attacker, RE::Actor& a_target)
        {
            constexpr float DEGREE = std::numbers::pi_v<float> / 180.0F;
            constexpr std::uint32_t NO_ATTACK_ANGLE = 1U << 4;
            const auto delta = a_target.data.location - a_attacker.data.location;
            const Swapped facing(a_attacker.data.angle.z, std::atan2(delta.x, delta.y) + 60.0F * DEGREE);
            // the object's attack data comes behind its virtual table, reference count and event name
            alignas(16) std::array<std::byte, 0x60> bytes{};
            auto* attack = reinterpret_cast<RE::BGSAttackData*>(bytes.data());
            auto& data = attack->data;
            data.flags = NO_ATTACK_ANGLE;
            for (const auto& [strike, multiplier, wanted] :
                { std::tuple{ 90.0F, 1.0F, true }, std::tuple{ 90.0F, 0.5F, false }, std::tuple{ 40.0F, 1.0F, false }, std::tuple{ 40.0F, 2.0F, true } }) {
                data.strikeAngle = strike;
                float difference = -1.0F;
                const bool isInside = RE::CombatUtilities::IsTargetWithinStrikeAngle(&a_attacker, &a_target, attack, multiplier, &difference, true);
                a_tally.answer("CombatUtilities::IsTargetWithinStrikeAngle", isInside, wanted, [&] {
                    return std::format("{} degrees by {}, {:.1f} off", strike, multiplier, difference);
                });
                // the eyes the angle is taken from lie a little beside the actor's place
                a_tally.check("CombatUtilities::IsTargetWithinStrikeAngle", std::abs(difference - 60.0F) < 10.0F, [&] {
                    return std::format("{:.2f} for 60 degrees", difference);
                });
            }
        }

        /**
         * The level of a reference in an encounter zone: the level the zone was given when it was entered. The zone is on the settler alone, and two
         * levels show that it is read each time.
         */
        void judgeLevel(Tally& a_tally, RE::Actor& a_actor)
        {
            const auto& zones = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSEncounterZone>();
            auto* list = a_actor.extraList.get();
            // the first zone is the engine's own for no zone
            auto* zone = zones.size() > 1 ? zones.back() : nullptr;
            if (!zone || !list) {
                return;
            }
            auto* before = list->GetEncounterZone();
            list->SetEncounterZone(zone);
            if (a_actor.GetEncounterZone() == zone) {
                for (const std::uint16_t level : { std::uint16_t{ 37 }, std::uint16_t{ 61 } }) {
                    const Swapped held(zone->gameData.zoneLevel, level);
                    const auto calculated = a_actor.CalcLevel(false);
                    a_tally.check("TESObjectREFR::CalcLevel", calculated == level, [&] {
                        return std::format("{} in a zone of {}", calculated, level);
                    });
                }
            }
            list->SetEncounterZone(before);
        }

        /**
         * What the third person camera state is told, by a function of the probe's in its place.
         */
        struct Drawn
        {
            static inline const void* state = nullptr;
            static inline int value = -1;

            static void changed(const void* a_state, const bool a_isDrawn)
            {
                state = a_state;
                value = a_isDrawn ? 1 : 0;
            }
        };

        /**
         * The camera passes a drawn or sheathed weapon to its third person state, whatever state it is in. Another state's address, or another
         * function of that state, isn't told.
         */
        void judgeCamera(Tally& a_tally)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* state = camera ? camera->cameraStates[RE::CameraStates::k3rdPerson].get() : nullptr;
            if (!state || RE::PlayerCharacter::GetSingleton()->IsOnMount()) {
                return;
            }
            // Fallout 4 VR's camera states have three more functions before this one
            const std::size_t slot = REL::Module::IsVR() ? 0x14 : 0x11;
            OwnVtable<0x16> own(state);
            own.set(slot, &Drawn::changed);
            for (const bool isDrawn : { true, false }) {
                Drawn::state = nullptr;
                Drawn::value = -1;
                camera->ProcessWeaponDrawnChange(isDrawn);
                a_tally.check("PlayerCamera::ProcessWeaponDrawnChange", Drawn::state == state && Drawn::value == (isDrawn ? 1 : 0), [&] {
                    return std::format("{} with {}", Drawn::state == state ? "told" : "not told", Drawn::value);
                });
            }
        }

        /**
         * The engine's scene roots, by the names it gives them where it makes them. The world's root is the scene graph the player and both
         * roots of what is far away hang under.
         */
        void judgeRoots(Tally& a_tally)
        {
            const auto named = [&](const char* a_binding, const RE::NiAVObject* a_node, const std::string_view a_name) {
                a_tally.check(a_binding, a_node && std::string_view(a_node->name.c_str()) == a_name, [&] {
                    return std::format("\"{}\"", a_node ? a_node->name.c_str() : "nothing");
                });
            };
            const auto* far_ = RE::Main::GetLandLODRoot();
            const auto* objects = RE::Main::GetObjectLODRoot();
            named("Main::GetLandLODRoot", far_, "LODRoot");
            named("Main::GetObjectLODRoot", objects, "ObjectLODRoot");
            const auto* world = RE::Main::GetWorldRootNode();
            const auto isUnder = [&](const RE::NiAVObject* a_object) {
                for (; a_object; a_object = a_object->parent) {
                    if (a_object == world) {
                        return true;
                    }
                }
                return false;
            };
            const auto* player = RE::PlayerCharacter::GetSingleton()->Get3D(false);
            const auto name = world ? d_common::className(world) : std::string("nothing");
            a_tally.check("Main::GetWorldRootNode", name == "SceneGraph" && player && isUnder(player) && isUnder(far_) && isUnder(objects), [&] {
                return std::format("a {}; the player {} under it, what is far away {}", name, isUnder(player) ? "is" : "isn't", isUnder(far_) ? "is" : "isn't");
            });
        }

        // ------------------------------------------------------------------------------------ the scene

        struct MembersRun
        {
            Phase phase;
            RE::ObjectRefHandle handle;
        };

        Step members(Context& ctx)
        {
            auto& run = ctx.state<MembersRun>();
            if (run.phase.at == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? run.phase.to(ctx, 1) : Step::fail("no settler was placed");
            }
            const auto end = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto settler = loadedActor(run.handle);
            if (!settler || run.phase.waited(ctx) < 30) {
                return run.phase.waited(ctx) < 400 ? Step::next() : end(Step::fail("the settler never loaded"));
            }
            auto& player = *RE::PlayerCharacter::GetSingleton();
            // another probe's watch would take the crimes and attacks here for the game's
            const re::WatchPause unwatched;
            Tally tally;
            judgeWidget(tally);
            judgeUnreachable(tally, *settler, player);
            judgeStop(tally);
            judgeFaceReset(tally);
            judgeCharacters(tally, *settler, player);
            judgeClearSearch(tally);
            judgeCrimes(tally, player, *settler);
            judgeStrikeAngle(tally, *settler, player);
            judgeLevel(tally, *settler);
            judgeCamera(tally);
            judgeRoots(tally);
            return end(tally.result(ctx));
        }

        REBENCH_PROBE("R38", "members", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 600,
                .description = "functions that read or write members only, on memory of the probe's own with values put there; and a settler's strike angle and level",
            },
            [](Context& ctx) -> Step {
                return members(ctx);
            });
    }
}
