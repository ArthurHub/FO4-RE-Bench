// What functions of an actor, his process and his weapon do to two settlers of the probe's own.

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/ActorKnowledge.h"
#include "RE/Bethesda/BSAnimationGraph.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/DetectionListener.h"
#include "RE/Bethesda/DetectionState.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/IOTask.h"
#include "RE/Bethesda/MagicCaster.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R32_common.h"
#include "core/probes/R38_people.h"
#include "core/probes/R40_common.h"

namespace re_bench::probe::r40
{
    namespace
    {
        using DETECTION_PRIORITY = RE::Actor::DETECTION_PRIORITY;

        // ----------------------------------------------------------------------------------------------------- what he knows of others

        /**
         * A detection listener with functions of the probe's own: a NiRefObject by its first two members, which no engine code ever frees, as
         * the probe keeps a reference. The engine calls slot 2 for an update, 3 when it is added and 4 when it is taken away. An update is
         * answered with no priority, which takes the listener off the list.
         */
        struct Listener
        {
            const void* const* vtable;
            std::atomic<std::uint32_t> refs;
            std::uint32_t added;
            void* knowledge;
        };

        void ignoreCall(void*)
        {}

        std::int32_t wantNoMore(void*)
        {
            return 0;
        }

        void countAdded(Listener* a_listener, void* a_knowledge)
        {
            ++a_listener->added;
            a_listener->knowledge = a_knowledge;
        }

        Listener& ownListener(const std::size_t a_index)
        {
            static const std::array<const void*, 6> SLOTS{
                reinterpret_cast<const void*>(&ignoreCall),
                reinterpret_cast<const void*>(&ignoreCall),
                reinterpret_cast<const void*>(&wantNoMore),
                reinterpret_cast<const void*>(&countAdded),
                reinterpret_cast<const void*>(&ignoreCall),
                reinterpret_cast<const void*>(&ignoreCall),
            };
            // they stay for the session: a knowledge may still hold them
            static std::array<Listener, 2> listeners{ Listener{ SLOTS.data(), 1, 0, nullptr }, Listener{ SLOTS.data(), 1, 0, nullptr } };
            return listeners.at(a_index);
        }

        /**
         * What an actor knows of another, by the handle it has of him, from the high process's own list.
         */
        RE::NiPointer<RE::ActorKnowledge> knowledgeOf(const RE::Actor& a_actor, const RE::Actor& a_other)
        {
            auto* high = a_actor.currentProcess ? a_actor.currentProcess->high : nullptr;
            if (high) {
                const RE::BSAutoReadLock lock(high->knowledgeLock);
                for (const auto& entry : high->knowledgeArray) {
                    if (entry.second && entry.second->target.get().get() == &a_other) {
                        return entry.second;
                    }
                }
            }
            return {};
        }

        bool hasListener(RE::ActorKnowledge& a_knowledge, const Listener& a_listener)
        {
            const RE::BSAutoLock lock(a_knowledge.lock);
            return std::ranges::any_of(a_knowledge.listeners, [&](const auto& a_one) {
                return static_cast<const void*>(a_one.get()) == &a_listener;
            });
        }

        /**
         * A listener added through the actor and one through the knowledge itself: each is told, listed once more and held by a reference. An
         * actor without a process refuses.
         */
        void judgeListeners(Tally& a_tally, RE::Actor& a_actor, RE::Actor& a_other)
        {
            const auto isAdded = [](const Listener& a_listener, const std::uint32_t a_added, const std::uint32_t a_refs, RE::ActorKnowledge* a_knowledge) {
                return a_knowledge && a_listener.added == a_added + 1 && a_listener.knowledge == a_knowledge && a_listener.refs == a_refs + 1 &&
                       hasListener(*a_knowledge, a_listener);
            };
            constexpr std::string_view OF_ACTOR = "Actor::AddDetectionListener";
            auto& first = ownListener(0);
            auto* asListener = reinterpret_cast<RE::DetectionListener*>(&first);
            {
                const Swapped<RE::AIProcess*> none(a_actor.currentProcess, nullptr);
                a_tally.answer(OF_ACTOR, a_actor.AddDetectionListener(&a_other, asListener, DETECTION_PRIORITY::kNone), false);
            }
            const auto added = first.added;
            const std::uint32_t refs = first.refs;
            a_tally.answer(OF_ACTOR, a_actor.AddDetectionListener(&a_other, asListener, DETECTION_PRIORITY::kNone), true);
            const auto knowledge = knowledgeOf(a_actor, a_other);
            a_tally.check(OF_ACTOR, isAdded(first, added, refs, knowledge.get()), [&] {
                return std::format("told {} times, {} references before and {} after", first.added - added, refs, first.refs.load());
            });
            if (!knowledge) {
                return;
            }
            auto& second = ownListener(1);
            const auto addedBefore = second.added;
            const std::uint32_t refsBefore = second.refs;
            knowledge->AddDetectionListener(reinterpret_cast<RE::DetectionListener*>(&second), DETECTION_PRIORITY::kNone);
            a_tally.check("ActorKnowledge::AddDetectionListener", isAdded(second, addedBefore, refsBefore, knowledge.get()), [&] {
                return std::format("told {} times, {} references before and {} after", second.added - addedBefore, refsBefore, second.refs.load());
            });
        }

        /**
         * The answer follows the detection state's flag of the line of sight, whose last run the probe sets to the future so that it is taken.
         */
        void judgeSight(Tally& a_tally, RE::Actor& a_actor, RE::Actor& a_other)
        {
            constexpr std::string_view NAME = "Actor::Request360LOS";
            constexpr std::uint32_t IN_SIGHT = 1U << 3;
            const auto knowledge = knowledgeOf(a_actor, a_other);
            const auto state = knowledge ? knowledge->detectionState : RE::NiPointer<RE::DetectionState>();
            a_tally.answer(NAME, a_actor.Request360LOS(nullptr, DETECTION_PRIORITY::kNormal), false);
            if (!state) {
                return;
            }
            auto& ranAt = at<float>(&state->detectionRunTime, 0);
            for (const bool wanted : { true, false }) {
                const Swapped<float> future(ranAt, ranAt + 1.0E6F);
                const Swapped<std::uint32_t> flags(state->flags, wanted ? state->flags | IN_SIGHT : state->flags & ~IN_SIGHT);
                a_tally.answer(NAME, a_actor.Request360LOS(&a_other, DETECTION_PRIORITY::kNormal), wanted);
            }
        }

        /**
         * The other one looks at this one, by the handle of his process, until this one has himself forgotten; a third target stays.
         */
        void judgeHeadTargets(Tally& a_tally, RE::Actor& a_actor, RE::Actor& a_other)
        {
            auto* high = a_other.currentProcess->high;
            if (!high) {
                return;
            }
            const auto own = a_actor.GetHandle();
            const auto player = RE::PlayerCharacter::GetSingleton()->GetHandle();
            const Swapped<RE::ObjectRefHandle> first(high->headTrackingTargets[0], own);
            const Swapped<RE::ObjectRefHandle> last(high->headTrackingTargets[5], player);
            const Swapped<bool> firstFlag(high->headTrackingTargetFlags[0], true);
            const Swapped<bool> lastFlag(high->headTrackingTargetFlags[5], true);
            a_actor.CleanUpOtherMobileObjects();
            a_tally.check("Actor::CleanUpOtherMobileObjects",
                !high->headTrackingTargets[0] && !high->headTrackingTargetFlags[0] && high->headTrackingTargets[5] == player && high->headTrackingTargetFlags[5],
                [&] {
                    return std::format("he is {} looked at, and the player {}",
                        high->headTrackingTargets[0] ? "still" : "not",
                        high->headTrackingTargets[5] == player ? "too" : "no more");
                });
        }

        // -------------------------------------------------------------------------------------------------------------- his weapon

        RE::EquippedWeaponData* weaponData(const RE::Actor& a_actor, const RE::TESObjectWEAP& a_weapon)
        {
            auto* item = r38::equippedItem(a_actor, &a_weapon);
            auto* data = item ? item->data.get() : nullptr;
            return data && className(data) == "EquippedWeaponData" ? static_cast<RE::EquippedWeaponData*>(data) : nullptr;
        }

        /**
         * The cone of a weapon whose aim model has round numbers: each radius grows with its own angle and with nothing else's, and half of it
         * is left for an actor who sneaks when the model says so.
         */
        void judgeFireCone(Tally& a_tally, RE::Actor& a_actor, RE::AimModel& a_model)
        {
            constexpr std::string_view NAME = "AimModel::GetFireConeRadiusExtents";
            if (a_model.actor != &a_actor) {
                return;
            }
            auto& data = a_model.aimModelData;
            const Swapped<float> sneakMult(data.aimModelConeSneakMultiplier, 0.5F);

            struct Cone
            {
                float most = -1.0F;
                float least = -1.0F;
            };

            const auto cone = [&](const float a_most, const float a_least, const bool a_sneaks) {
                const auto stance = a_actor.stance;
                a_actor.stance = a_sneaks ? 1 : 0;
                const Swapped<float> most(data.aimModelMaxConeDegrees, a_most);
                const Swapped<float> least(data.aimModelMinConeDegrees, a_least);
                Cone result;
                a_model.GetFireConeRadiusExtents(result.most, result.least);
                a_actor.stance = stance;
                return result;
            };
            constexpr float SAME = 1.0E-5F;
            const auto none = cone(0.0F, 0.0F, false);
            const auto wide = cone(2.0F, 0.0F, false);
            const auto tight = cone(0.0F, 1.0F, false);
            const auto sneaks = cone(2.0F, 1.0F, true);
            a_tally.check(NAME,
                wide.most > none.most + SAME && isNear(wide.least, none.least, SAME) && tight.least > none.least + SAME && isNear(tight.most, none.most, SAME),
                [&] {
                    return std::format("({}, {}) for no angle, ({}, {}) for the largest's, ({}, {}) for the smallest's",
                        none.most,
                        none.least,
                        wide.most,
                        wide.least,
                        tight.most,
                        tight.least);
                });
            a_tally.check(NAME,
                isNear(sneaks.most - none.most, (wide.most - none.most) * 0.5F, SAME) && isNear(sneaks.least - none.least, (tight.least - none.least) * 0.5F, SAME),
                [&] {
                    return std::format("sneaking ({}, {}), standing {} and {}", sneaks.most, sneaks.least, wide.most, tight.least);
                });
        }

        /**
         * The weapon's own sound handle is empty before the shot's sound and has a sound after it; a sound that loops is gone after its stop.
         */
        void judgeFireSounds(Tally& a_tally, RE::Actor& a_actor, const RE::BGSEquipIndex a_index, RE::EquippedWeaponData& a_data)
        {
            constexpr std::uint32_t NO_SOUND = 0xFFFFFFFF;
            if (!a_data.attackSoundData || a_data.attackSound.IsValid()) {
                return;
            }
            const auto before = a_data.attackSound.soundID;
            a_actor.currentProcess->PlayFireSound(a_actor, a_index);
            const auto after = a_data.attackSound.soundID;
            a_tally.check("AIProcess::PlayFireSound", after != before && a_data.attackSound.IsValid(), [&] {
                return std::format("the weapon's sound is {:X} before and {:X} after", before, after);
            });
            const bool loops = a_data.attackSound.IsPlaying() && std::to_underlying(a_data.attackSound.GetLoopType()) != 0;
            a_data.StopLoopingFireSounds();
            // a sound that doesn't loop stays, which would prove nothing
            if (loops) {
                a_tally.check("EquippedWeaponData::StopLoopingFireSounds", a_data.attackSound.soundID == NO_SOUND, [&] {
                    return std::format("the looping sound {:X} is {:X} after the stop", after, a_data.attackSound.soundID);
                });
            }
            a_data.attackSound.Stop();
            a_data.reverbSound.Stop();
        }

        /**
         * A weapon that is still put away counts as drawn after the animation's event.
         */
        void judgeDrawn(Tally& a_tally, RE::Actor& a_actor)
        {
            const auto before = a_actor.weaponState;
            a_actor.weaponState = RE::WEAPON_STATE::kDrawing;
            a_actor.OnWeaponDrawn();
            const auto after = a_actor.weaponState;
            a_tally.check("Actor::OnWeaponDrawn", after == RE::WEAPON_STATE::kDrawn, [&] {
                return std::format("the weapon's state is {} after it, {} before", std::to_underlying(after), std::to_underlying(before));
            });
        }

        /**
         * The slot of his body that has the weapon, null when none has.
         */
        RE::BIPOBJECT* weaponSlot(RE::BipedAnim& a_biped, const RE::TESObjectWEAP& a_weapon)
        {
            const auto found = std::ranges::find_if(a_biped.object, [&](const RE::BIPOBJECT& a_one) {
                return a_one.parent.object == &a_weapon;
            });
            return found == std::end(a_biped.object) ? nullptr : &*found;
        }

        /**
         * What his hand's slot has is a torch only when it is a light: a weapon is none, and a light of the game's in the same place gives the
         * slot's 3D, a node of the probe's own.
         */
        void judgeTorch(Tally& a_tally, RE::Actor& a_actor, RE::TESObjectWEAP& a_weapon)
        {
            constexpr std::string_view NAME = "BipedAnim::GetTorchObject";
            auto* biped = a_actor.GetBiped(false).get();
            auto* slot = biped ? &biped->object[std::to_underlying(RE::BIPED_OBJECT::kWeaponHand)] : nullptr;
            if (!slot) {
                return;
            }
            const RE::NiPointer<RE::NiAVObject> own(new RE::NiNode(0));
            const Swapped<RE::NiPointer<RE::NiAVObject>> clone(slot->partClone, own);
            RE::TESObjectLIGH* light = nullptr;
            r32_common::forEachForm<RE::TESObjectLIGH>([&](RE::TESObjectLIGH& a_light) {
                light = light ? light : &a_light;
            });
            const auto given = [&] {
                RE::NiPointer<RE::NiAVObject> object;
                biped->GetTorchObject(RE::BGSEquipIndex{ 0 }, object);
                return object;
            };
            if (light) {
                {
                    const Swapped<RE::TESForm*> weapon(slot->parent.object, &a_weapon);
                    a_tally.pointer(NAME, given().get(), static_cast<RE::NiAVObject*>(nullptr));
                }
                const Swapped<RE::TESForm*> instead(slot->parent.object, light);
                a_tally.pointer(NAME, given().get(), own.get());
            }
        }

        /**
         * The weapon leaves its slot and the buffered ones, and no slot stays with its 3D; for no slot at all nothing changes.
         */
        void judgeWeaponRemoved(Tally& a_tally, RE::Actor& a_actor, const RE::TESObjectWEAP& a_weapon)
        {
            constexpr std::string_view NAME = "BipedAnim::RemoveBipedWeapon";
            auto* biped = a_actor.GetBiped(false).get();
            auto* slot = biped ? weaponSlot(*biped, a_weapon) : nullptr;
            if (!slot) {
                return;
            }
            biped->RemoveBipedWeapon(RE::BIPED_OBJECT::kNone, false);
            const bool isThere = slot->parent.object == &a_weapon;
            biped->RemoveBipedWeapon(static_cast<RE::BIPED_OBJECT>(slot - biped->object), false);
            const bool isBuffered = std::ranges::any_of(biped->bufferedObjects, [&](const RE::BIPOBJECT& a_one) {
                return a_one.parent.object == &a_weapon;
            });
            a_tally.check(NAME, isThere && !weaponSlot(*biped, a_weapon) && !slot->partClone && !isBuffered, [&] {
                return std::format("the slot has {} and {} 3D, the buffered ones {}",
                    slot->parent.object ? "something" : "nothing",
                    slot->partClone ? "a" : "no",
                    isBuffered ? "still the weapon" : "not the weapon");
            });
        }

        /**
         * The pose of one body is kept in his extra data; the other, who has no 3D for that moment, gets a copy of it for later.
         */
        void judgeRagdoll(Tally& a_tally, RE::Actor& a_actor, RE::Actor& a_other)
        {
            const auto poseOf = [](const RE::Actor& a_one) {
                const auto* extra = static_cast<const RE::ExtraRagDollData*>(a_one.extraList->GetByType(RE::ExtraRagDollData::TYPE));
                return extra ? extra->ragDollData : nullptr;
            };
            a_actor.extraList->SetRagDollData(nullptr);
            a_other.extraList->SetRagDollData(nullptr);
            const bool hadNone = !poseOf(a_actor) && !poseOf(a_other);
            a_actor.SaveRagDollData();
            auto* saved = poseOf(a_actor);
            a_tally.check("TESObjectREFR::SaveRagDollData", hadNone && saved && saved->boneCount > 0 && saved->boneArray, [&] {
                return std::format("{} bones were kept", saved ? saved->boneCount : 0);
            });
            if (!saved) {
                return;
            }
            {
                const Swapped<decltype(a_other.loadedData)> none(a_other.loadedData, nullptr);
                a_other.RestoreRagDollData(saved);
            }
            const auto* copied = poseOf(a_other);
            a_tally.check("TESObjectREFR::RestoreRagDollData",
                copied && copied != saved && copied->boneCount == saved->boneCount && copied->boneArray && copied->boneArray != saved->boneArray,
                [&] {
                    return std::format("{} bones were given and {} kept", saved->boneCount, copied ? copied->boneCount : 0);
                });
            a_actor.extraList->SetRagDollData(nullptr);
            a_other.extraList->SetRagDollData(nullptr);
        }

        /**
         * The camera forgets the actor it had made transparent, and the player counts as wholly visible.
         */
        void judgeCameraFade(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera) {
                return;
            }
            const Swapped<RE::ActorHandle> collided(camera->savedCollidedActor, a_actor.GetActorHandle());
            const Swapped<float> visible(camera->curPlayerVisible, 0.25F);
            camera->RestoreCollidedActorFade();
            a_tally.check("PlayerCamera::RestoreCollidedActorFade", !camera->savedCollidedActor && isNear(camera->curPlayerVisible, 1.0F), [&] {
                return std::format("the actor is {}, the player's visibility {}", camera->savedCollidedActor ? "still kept" : "forgotten", camera->curPlayerVisible);
            });
        }

        // ------------------------------------------------------------------------------------------------------------ himself

        /**
         * The face dies and comes back, by its flag and what its eyes do.
         */
        void judgeFace(Tally& a_tally, RE::Actor& a_actor)
        {
            using BLINK_STATE = RE::BSFaceGenAnimationData::BLINK_STATE;
            const auto* node = a_actor.GetFaceNodeSkinned();
            auto* face = node ? node->faceGenAnimationData : nullptr;
            if (!face || face->isDead) {
                return;
            }
            for (const bool dead : { true, false }) {
                face->morphsChanged = false;
                face->SetDead(dead, true);
                const auto wanted = dead ? BLINK_STATE::kDying : BLINK_STATE::kWaiting;
                a_tally.check("BSFaceGenAnimationData::SetDead", face->isDead == dead && face->blinkState == wanted && face->morphsChanged, [&] {
                    return std::format("told {}: dead {}, eyes {}, changed {}", dead, face->isDead, std::to_underlying(*face->blinkState), face->morphsChanged);
                });
            }
        }

        /**
         * The strength is kept beside the NPC: the one that was set is read again, and 1 when it was taken back.
         */
        void judgeFaceBones(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* npc = a_actor.GetNPC();
            if (!npc) {
                return;
            }
            const float before = npc->GetFacialBoneMorphIntensity();
            for (const float wanted : { 0.25F, 0.75F, 1.0F, before }) {
                npc->SetFacialBoneMorphIntensity(wanted);
                a_tally.check("TESNPC::SetFacialBoneMorphIntensity", isNear(npc->GetFacialBoneMorphIntensity(), wanted), [&] {
                    return std::format("{} was set, {} is read", wanted, npc->GetFacialBoneMorphIntensity());
                });
            }
        }

        /**
         * The default set's handles are the second entry of the process's own: with none of them the answer is no, else whether each one's
         * animations are there.
         */
        void judgeDefaultSet(Tally& a_tally, RE::Actor& a_actor)
        {
            constexpr std::string_view NAME = "AIProcess::IsDefaultSubGraphLoaded";
            auto& sets = a_actor.currentProcess->middleHigh->subGraphHandles;
            if (sets.size() < 2) {
                return;
            }
            const auto& handles = sets[1];
            const auto count = static_cast<std::uint32_t>(handles.size());
            if (count == 0) {
                return;
            }
            bool loaded = true;
            for (std::uint32_t i = 0; i < count; ++i) {
                loaded = loaded && RE::BSSubBehaviorGraphSingleton::GetSingleton()->GetDataIfLoaded(handles[i], RE::IO_TASK_PRIORITY::kDisabled);
            }
            a_tally.answer(NAME, a_actor.currentProcess->IsDefaultSubGraphLoaded(&a_actor), loaded);
            constexpr std::size_t SIZE_AT = 0x18;
            const Swapped<std::uint32_t> none(at<std::uint32_t>(&handles, SIZE_AT), 0);
            a_tally.answer(NAME, a_actor.currentProcess->IsDefaultSubGraphLoaded(&a_actor), false);
        }

        /**
         * The cloth his 3D has is collected again into an emptied list.
         */
        void judgeCloth(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& cache = a_actor.currentProcess->middleHigh->clothExtraDataCache;
            const std::vector<RE::BSClothExtraData*> before(cache.begin(), cache.end());
            if (before.empty()) {
                return;
            }
            cache.clear();
            a_actor.currentProcess->RefreshClothExtraDataCache(a_actor);
            const std::vector<RE::BSClothExtraData*> after(cache.begin(), cache.end());
            a_tally.check("AIProcess::RefreshClothExtraDataCache", std::ranges::is_permutation(before, after), [&] {
                return std::format("{} pieces of cloth before, {} after", before.size(), after.size());
            });
        }

        /**
         * His package ends: nothing is left of it in his process's place for it.
         */
        void judgePackage(Tally& a_tally, RE::Actor& a_actor)
        {
            auto& current = a_actor.currentProcess->currentPackage;
            const auto* package = current.package;
            if (!package) {
                return;
            }
            current.Clear(&a_actor);
            a_tally.check("ActorPackage::Clear",
                !current.package && !current.data && !current.target && current.currentProcedureIndex == -1 && isNear(current.packageStartTime, -1.0F),
                [&] {
                    return std::format("package {}, data {}, step {}, started at {}",
                        static_cast<const void*>(current.package),
                        static_cast<const void*>(current.data),
                        current.currentProcedureIndex,
                        current.packageStartTime);
                });
        }

        // ----------------------------------------------------------------------------------------------------------------- magic

        std::uint32_t castStarts = 0;

        void countCastStart(void*)
        {
            ++castStarts;
        }

        /**
         * A caster of zeroed memory with a vtable of the probe's own: a cast sets the state 4 and calls StartCastImpl; only a spell that is
         * held down starts the projectile's timer anew.
         */
        void judgeStartCast(Tally& a_tally)
        {
            constexpr std::uint32_t CASTING = 4;
            constexpr std::size_t START_CAST = 7;
            constexpr float ODD = 5.0F;
            std::array<const void*, 0x20> slots{};
            slots.fill(reinterpret_cast<const void*>(&ignoreCall));
            slots[START_CAST] = reinterpret_cast<const void*>(&countCastStart);
            std::array<bool, 2> isJudged{};
            r32_common::forEachForm<RE::SpellItem>([&](RE::SpellItem& a_spell) {
                const bool held = a_spell.GetCastingType() == RE::MagicSystem::CastingType::kConcentration;
                if (std::exchange(isJudged[held ? 1 : 0], true)) {
                    return;
                }
                r38::Blank<RE::MagicCaster> caster;
                at<const void*>(&*caster, 0) = slots.data();
                caster->currentSpell = &a_spell;
                caster->projectileTimer = ODD;
                castStarts = 0;
                caster->StartCast();
                a_tally.check("MagicCaster::StartCast", caster->state == CASTING && castStarts == 1 && isNear(caster->projectileTimer, held ? 0.0F : ODD), [&] {
                    return std::format("{} spell: state {}, {} starts, timer {}", held ? "a held" : "another", caster->state, castStarts, caster->projectileTimer);
                });
            });
        }

        struct State
        {
            Phase phase;
            RE::ObjectRefHandle first;
            RE::ObjectRefHandle second;
        };

        void judgeWeapon(Tally& a_tally, RE::Actor& a_actor, const RE::TESObjectWEAP& a_weapon)
        {
            auto* item = r38::equippedItem(a_actor, &a_weapon);
            auto* data = weaponData(a_actor, a_weapon);
            if (!item || !data) {
                return;
            }
            if (data->aimModel) {
                judgeFireCone(a_tally, a_actor, *data->aimModel);
            }
            judgeFireSounds(a_tally, a_actor, item->equipIndex, *data);
            judgeDrawn(a_tally, a_actor);
        }

        /**
         * Two settlers, the first with a minigun, whose shots loop; some frames after both are there they are judged and taken away.
         */
        Step judgePeople(Context& a_ctx)
        {
            constexpr std::uint32_t MOST = 500;
            constexpr std::uint32_t SETTLED = 90;
            constexpr RE::TESFormID MINIGUN = 0x1F669;
            auto& state = a_ctx.state<State>();
            auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(MINIGUN);
            if (state.phase.at == 0) {
                state.first = placeSettler(a_ctx);
                state.second = placeSettler(a_ctx);
                return state.first && state.second ? state.phase.to(a_ctx, 1) : Step::fail("the settlers weren't placed");
            }
            const auto first = r38::loadedActor(state.first);
            const auto second = r38::loadedActor(state.second);
            const bool ready = first && second && first->currentProcess->high && second->currentProcess->high;
            if (state.phase.at == 1) {
                if (ready) {
                    if (weapon) {
                        r38::give(*first, *weapon);
                        r38::equip(*first, *weapon);
                    }
                    return state.phase.to(a_ctx, 2);
                }
                if (state.phase.waited(a_ctx) > MOST) {
                    removeSettler(a_ctx, state.first);
                    removeSettler(a_ctx, state.second);
                    return Step::skip("the settlers didn't load");
                }
                return Step::next();
            }
            if (ready && state.phase.waited(a_ctx) < SETTLED) {
                return Step::next();
            }
            Tally tally;
            if (ready) {
                judgeListeners(tally, *first, *second);
                judgeSight(tally, *first, *second);
                judgeHeadTargets(tally, *first, *second);
                if (weapon) {
                    judgeWeapon(tally, *first, *weapon);
                }
                judgeFace(tally, *second);
                judgeFaceBones(tally, *second);
                judgeDefaultSet(tally, *second);
                judgeCloth(tally, *first);
                judgeCloth(tally, *second);
                judgePackage(tally, *second);
                judgeRagdoll(tally, *second, *first);
                judgeCameraFade(tally, *second);
                if (weapon) {
                    judgeTorch(tally, *first, *weapon);
                    judgeWeaponRemoved(tally, *first, *weapon);
                }
            }
            judgeStartCast(tally);
            removeSettler(a_ctx, state.first);
            removeSettler(a_ctx, state.second);
            return tally.result(a_ctx);
        }

        REBENCH_PROBE("R40", "people-pair", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "two settlers: what one knows of the other, a minigun's cone and sounds, the face, the package's end; a caster's start",
            },
            judgePeople);
    }
}
