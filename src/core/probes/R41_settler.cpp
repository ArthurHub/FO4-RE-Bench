// What functions do to a settler of the probe's own: attacks, death's note, the material of a limb, the bones, the skin, the fall.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSCharacterTint.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSHavok.h"
#include "RE/Bethesda/HighProcessData.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/Projectiles.h"
#include "RE/Bethesda/TESBoundAnimObjects.h"
#include "RE/Bethesda/bhkCharacterController.h"
#include "RE/Havok/hkSphere.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R38_people.h"
#include "core/probes/R41_common.h"

namespace re_bench::probe::r41
{
    namespace
    {
        using Limb = RE::BGSBodyPartDefs::LIMB_ENUM;
        using Cause = RE::BGSBodyPartDefs::CAUSE_OF_DEATH;

        // the 10mm pistol
        constexpr RE::TESFormID PISTOL = 0x4822;

        /**
         * How a body died goes into its extra data, also when no limb comes off. The settler lives: only the note is made.
         */
        void judgeDeathNote(Tally& a_tally, RE::Actor& a_actor)
        {
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!pistol || !a_actor.extraList) {
                return;
            }
            RE::BGSObjectInstance weapon{ pistol, nullptr };
            RE::BSFixedString root("");
            a_actor.SetDismembered(Limb::kNone, weapon, Cause::kCauseOfDeathBluntWeapon, Limb::kLeftArm1, false, root, 0.0F);
            const auto* extra = a_actor.extraList->GetByType<RE::ExtraDismemberedLimbs>();
            const bool isNoted = extra && extra->deathObject == pistol && extra->causeOfDeath == static_cast<std::int32_t>(Cause::kCauseOfDeathBluntWeapon) &&
                                 extra->lastHitLimb == static_cast<std::int32_t>(Limb::kLeftArm1) && extra->limbs == 0;
            a_tally.check("TESObjectREFR::SetDismembered", isNoted, [&] {
                return extra ? std::format("cause {}, limb {}, limbs lost {:#x}", extra->causeOfDeath, extra->lastHitLimb, extra->limbs) : std::string("no extra data");
            });
        }

        /**
         * Each attack of the actor's own list is found by its event and becomes the process's current one; an event nothing has isn't found.
         */
        void judgeAttackData(Tally& a_tally, RE::Actor& a_actor)
        {
            constexpr std::string_view NAME = "AIProcess::FindAttackData";
            auto* high = a_actor.currentProcess->high;
            const auto* attacks = a_actor.GetAttackDataMap();
            if (!high || !attacks || !*attacks) {
                return;
            }
            const Swapped<RE::NiPointer<RE::BGSAttackData>> kept(high->attackData, nullptr);
            RE::NiPointer<RE::BGSAttackData> found;
            a_tally.answer(NAME, a_actor.currentProcess->FindAttackData(&a_actor, RE::BSFixedString("reBenchNoSuchAttack"), found), false);
            std::uint32_t asked = 0;
            for (const auto& [event, data] : (*attacks)->attackDataMap) {
                if (!data || ++asked > 4) {
                    continue;
                }
                found = nullptr;
                a_tally.answer(NAME, a_actor.currentProcess->FindAttackData(&a_actor, event, found), true, [&] {
                    return std::string(event.c_str());
                });
                a_tally.check(NAME, found == data && high->attackData == data, [&] {
                    return std::format("{}: another attack", event.c_str());
                });
            }
        }

        /**
         * The material a shot at a limb meets is the actor's own for that limb; one at nothing, from a projectile that is in no cell, has none.
         */
        void judgeImpactMaterial(Tally& a_tally, RE::Actor& a_actor)
        {
            constexpr std::string_view NAME = "Projectile::GetMaterialAtImpact";
            r38::Blank<RE::Projectile> projectile;
            const auto place = a_actor.GetPosition();
            for (const auto limb : { Limb::kTorso, Limb::kHead1 }) {
                // without a material of the actor's own it would ask the body that was hit, and there is none
                if (!a_actor.GetBloodImpactMaterial(limb)) {
                    continue;
                }
                const auto* material = projectile->GetMaterialAtImpact(&a_actor, place, RE::CFilter(), RE::hknpBodyId{}, 0, nullptr, limb);
                a_tally.pointer(NAME, material, a_actor.GetBloodImpactMaterial(limb));
            }
            const auto* none = projectile->GetMaterialAtImpact(nullptr, place, RE::CFilter(), RE::hknpBodyId{}, 0, nullptr, Limb::kNone);
            a_tally.pointer(NAME, none, static_cast<RE::BGSMaterialType*>(nullptr));
        }

        /**
         * The bone found by the head is nearer to the head than the one found by the foot, and the other way round.
         */
        void judgeClosestBone(Tally& a_tally, RE::NiAVObject& a_root)
        {
            const auto* head = a_root.GetObjectByName("Head");
            const auto* foot = a_root.GetObjectByName("LLeg_Foot");
            if (!head || !foot) {
                return;
            }
            const auto closest = [&](const RE::NiAVObject& a_node) {
                const auto place = a_node.world.translate * RE::BS_TO_HK_SCALE;
                RE::hkSphere sphere;
                sphere.pos = RE::hkVector4f(place.x, place.y, place.z, 0.05F);
                return RE::TESHavokUtilities::GetClosestBipedAVObject(&a_root, sphere, false);
            };
            const auto* byHead = closest(*head);
            const auto* byFoot = closest(*foot);
            const auto apart = [](const RE::NiAVObject* a_one, const RE::NiAVObject* a_other) {
                return a_one ? (a_one->world.translate - a_other->world.translate).Length() : (std::numeric_limits<float>::max)();
            };
            const bool isNearest = byHead && byFoot && apart(byHead, head) < apart(byFoot, head) && apart(byFoot, foot) < apart(byHead, foot);
            a_tally.check("TESHavokUtilities::GetClosestBipedAVObject", isNearest, [&] {
                return std::format("{} by the head, {} by the foot", byHead ? byHead->name.c_str() : "nothing", byFoot ? byFoot->name.c_str() : "nothing");
            });
        }

        /**
         * A ray at the chest from 100 units away hits a part of the settler before it gets there; one the other way hits nothing.
         */
        void judgeRay(Tally& a_tally, const RE::Actor& a_actor, RE::NiAVObject& a_root)
        {
            constexpr std::string_view NAME = "Projectile::PickSceneGraph";
            const auto* chest = a_root.GetObjectByName("SPINE2");
            if (!chest) {
                return;
            }
            const RE::NiPoint3 ahead{ std::sin(a_actor.data.angle.z), std::cos(a_actor.data.angle.z), 0.0F };
            const auto from = chest->world.translate + ahead * 100.0F;
            float length = 200.0F;
            const auto* hit = RE::Projectile::PickSceneGraph(&a_root, from, ahead * -1.0F, length, false);
            a_tally.answer(NAME, hit != nullptr, true);
            a_tally.check(NAME, hit && length > 20.0F && length < 150.0F && a_root.GetObjectByName(hit->name) != nullptr, [&] {
                return std::format("{} after {:.1f} units", hit ? hit->name.c_str() : "nothing", length);
            });
            length = 200.0F;
            a_tally.answer(NAME, RE::Projectile::PickSceneGraph(&a_root, from, ahead, length, false) != nullptr, false);
        }

        /**
         * The scales of a thin body and of a large one are for bones, by the engine's own ending of their names or as nodes of the 3D, none of
         * them unscaled, and they differ. The maps stay: they are the engine's to free, and small.
         */
        void judgeBoneScales(Tally& a_tally, RE::TESNPC& a_npc, RE::NiAVObject& a_root)
        {
            constexpr std::string_view NAME = "TESNPC::FillBoneScaleMap";
            using Scales = RE::BSTHashMap<RE::BSFixedString, RE::NiPoint3>;
            const RE::NiPoint3 thinWeight{ 1.0F, 0.0F, 0.0F };
            const RE::NiPoint3 largeWeight{ 0.0F, 0.0F, 1.0F };
            Scales* thin = nullptr;
            Scales* large = nullptr;
            a_npc.FillBoneScaleMap(&a_root, thin, &thinWeight);
            a_npc.FillBoneScaleMap(&a_root, large, &largeWeight);
            a_tally.check(NAME, large && !large->empty(), [] {
                return std::string("no scales for a large body");
            });
            if (!large) {
                return;
            }
            const auto isBone = [&](const RE::BSFixedString& a_name) {
                constexpr std::string_view SKIN = "_skin";
                const std::string_view name(a_name.c_str());
                return a_root.GetObjectByName(a_name) || (name.size() > SKIN.size() && _stricmp(name.data() + name.size() - SKIN.size(), SKIN.data()) == 0);
            };
            const auto isOne = [](const RE::NiPoint3& a_scale) {
                return fEqual(a_scale.x, 1.0F) && fEqual(a_scale.y, 1.0F) && fEqual(a_scale.z, 1.0F);
            };
            std::uint32_t differing = 0;
            for (const auto& [bone, scale] : *large) {
                a_tally.check(NAME, isBone(bone) && !isOne(scale), [&] {
                    return std::format("{} of scale {}", bone.c_str(), text(scale));
                });
                // a body that scales no bone gets no map
                const auto other = thin ? thin->find(bone) : large->end();
                differing += !thin || other == thin->end() || (other->second - scale).Length() > 0.001F ? 1 : 0;
            }
            a_tally.check(NAME, differing > 0, [] {
                return std::string("the same scales for a thin and a large body");
            });
        }

        /**
         * A skin tone of the probe's own, whose color the NPC keeps as its body's. Only the tone's color and its strength are read.
         */
        void judgeSkinColor(Tally& a_tally, RE::TESNPC& a_npc)
        {
            constexpr std::string_view NAME = "TESNPC::CalculateBodyTintColor";
            const Swapped<std::int8_t> red(a_npc.bodyTintColorR, 1);
            const Swapped<std::int8_t> green(a_npc.bodyTintColorG, 2);
            const Swapped<std::int8_t> blue(a_npc.bodyTintColorB, 3);
            const Swapped<std::int8_t> alpha(a_npc.bodyTintColorA, 4);
            r38::Blank<RE::BGSCharacterTint::PaletteEntry> tone;
            tone->tintingColor = 0x00302010;
            // the strength, in percent
            at<std::uint8_t>(&*tone, 0x12) = 100;
            RE::NiColorA color{};
            a_npc.CalculateBodyTintColor(color, &*tone, true, false);
            const auto byte = [](const std::int8_t a_value) {
                return static_cast<std::uint8_t>(a_value);
            };
            const bool isKept =
                byte(a_npc.bodyTintColorR) == 0x10 && byte(a_npc.bodyTintColorG) == 0x20 && byte(a_npc.bodyTintColorB) == 0x30 && byte(a_npc.bodyTintColorA) >= 0xFE;
            a_tally.check(NAME, isKept, [&] {
                return std::format("keeps {:x} {:x} {:x} {:x}, not 10 20 30 ff",
                    byte(a_npc.bodyTintColorR),
                    byte(a_npc.bodyTintColorG),
                    byte(a_npc.bodyTintColorB),
                    byte(a_npc.bodyTintColorA));
            });
            // the answer is what the NPC keeps, as parts of 1
            const bool isAnswer = isNear(color.r, 16.0F / 255.0F) && isNear(color.g, 32.0F / 255.0F) && isNear(color.b, 48.0F / 255.0F) && color.a > 0.99F;
            a_tally.check(NAME, isAnswer, [&] {
                return std::format("gives {} {} {} {}", color.r, color.g, color.b, color.a);
            });
        }

        /**
         * The target of homing shots, set by the probe, is forgotten while the player holds no weapon that fires them.
         */
        void judgeHomingTarget(Tally& a_tally, const RE::ObjectRefHandle& a_target)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            player.homingTarget = a_target;
            player.UpdateHomingTargetActor();
            a_tally.check("PlayerCharacter::UpdateHomingTargetActor", !player.homingTarget, [] {
                return std::string("the target is still there (it stays with a homing weapon in hand)");
            });
        }

        struct Fall
        {
            using Clock = std::chrono::steady_clock;

            RE::NiPoint3 last;
            Clock::time_point when;
            std::uint32_t still = 0;
            std::uint32_t moving = 0;
            std::uint32_t wrong = 0;
        };

        /**
         * One frame of a falling body: what is asked while its head moves fast is counted, and once the head hasn't moved for 60 frames the
         * body has to be at rest. What is between the two isn't judged. True when the body lies still.
         */
        bool followFall(Tally& a_tally, Fall& a_fall, RE::Actor& a_actor, const RE::NiAVObject& a_head)
        {
            const auto now = Fall::Clock::now();
            const float seconds = std::chrono::duration<float>(now - a_fall.when).count();
            const float moved = (a_head.world.translate - a_fall.last).Length();
            a_fall.last = a_head.world.translate;
            a_fall.when = now;
            a_fall.still = moved < 0.01F ? a_fall.still + 1 : 0;
            // units a second; the limit the engine has for a body at rest is far below it
            constexpr float FAST = 120.0F;
            if (moved < 60.0F && seconds > 0.0F && moved / seconds > FAST) {
                ++a_fall.moving;
                a_fall.wrong += a_actor.IsRagdollAtRest() ? 1 : 0;
            } else if (a_fall.still == 60) {
                a_tally.answer("Actor::IsRagdollAtRest", a_actor.IsRagdollAtRest(), true);
                return true;
            }
            return false;
        }

        /**
         * The answers of the frames in which the body fell. The head is a frame late against its body, so one that has just met the ground is at
         * rest while the head is still seen to move: a few of those are right.
         */
        void judgeFall(Tally& a_tally, const Fall& a_fall)
        {
            constexpr std::uint32_t FEWEST = 8;
            if (a_fall.moving >= FEWEST) {
                a_tally.answer("Actor::IsRagdollAtRest", a_fall.wrong * 4 > a_fall.moving, false, [&] {
                    return std::format("at rest in {} of the {} frames in which its head moved fast", a_fall.wrong, a_fall.moving);
                });
            }
        }

        REBENCH_PROBE("R41", "own-settler", Safety::Mutating,
            { .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 2700,
                .description = "What functions do to a settler of the probe's own, who dies at the end: attacks, death's note, materials, bones, skin" },
            [](Context& ctx) -> Step {
                static Phase phase;
                static Tally tally;
                static Fall fall;
                static RE::ObjectRefHandle handle;
                if (ctx.step() == 0) {
                    tally = {};
                    fall = {};
                    handle = placeSettler(ctx);
                    return handle ? phase.to(ctx, 0) : Step::fail("no settler was placed");
                }
                const auto actor = r38::loadedActor(handle);
                const auto finish = [&] {
                    removeSettler(ctx, handle);
                    return tally.result(ctx);
                };
                if (!actor) {
                    return phase.waited(ctx) > 600 ? finish() : Step::next();
                }
                auto& root = *actor->Get3D();
                if (phase.at == 0) {
                    if (phase.waited(ctx) < 60) {
                        return Step::next();
                    }
                    judgeAttackData(tally, *actor);
                    judgeImpactMaterial(tally, *actor);
                    judgeClosestBone(tally, root);
                    judgeRay(tally, *actor, root);
                    if (auto* npc = actor->GetNPC()) {
                        judgeBoneScales(tally, *npc, root);
                        judgeSkinColor(tally, *npc);
                    }
                    judgeHomingTarget(tally, handle);
                    judgeDeathNote(tally, *actor);
                    actor->Kill(nullptr, 0.0F, false, true);
                    return phase.to(ctx, 1);
                }
                const auto* head = root.GetObjectByName("Head");
                if (!head || followFall(tally, fall, *actor, *head) || phase.waited(ctx) > 1800) {
                    judgeFall(tally, fall);
                    return finish();
                }
                return Step::next();
            });
    }
}
