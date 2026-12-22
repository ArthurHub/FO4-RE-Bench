// The VR: checked sweep, area actors, weapons and the player: a missile and an explosion of the probe's own, a settler's
// weapon (muzzle flash, aim wobble, melee, shot origin), the player's attack handler and holotape sound, and on VR the
// melee collision, the per-hand mouse springs and the VR UI update. Each is checked through the engine's own fields or a
// tested binding, never through the binding itself.

#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>

#include "core/common/CommonUtils.h"
#include "core/common/FunctionStartHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_actors
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t BODY_FRAMES = 240;
        constexpr std::uint32_t SETTLING_FRAMES = 30;
        constexpr std::uint32_t EQUIP_FRAMES = 300;
        // Projectile::Kill's flag (VR 0x104FD07: or qword [rbx+0x260], 0x2000000; 1.10.163 alike)
        constexpr std::uint64_t KILLED = 1ull << 25;
        const RE::BGSEquipIndex MAIN_HAND{ 0 };

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        std::string_view view(const char* text)
        {
            return text ? text : "";
        }

        float distance(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            const float x = a.x - b.x;
            const float y = a.y - b.y;
            const float z = a.z - b.z;
            return std::sqrt(x * x + y * y + z * z);
        }

        /**
         * A missile base form, the first without an explosion; with a_withForce one whose force is above 0 (ApplyImpactForce
         * pushes by it). Null when the game has none.
         */
        RE::BGSProjectile* missileBase(const bool a_withForce)
        {
            RE::BGSProjectile* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (!base || (base->data.flags & 0x7F0000) != 0x010000 || (a_withForce && !(base->data.force > 0.0f))) {
                    continue;
                }
                if (!base->data.explosionType) {
                    return base;
                }
                found = found ? found : base;
            }
            return found;
        }

        /**
         * A missile of a_shooter's main hand, 2 m beside and 2.5 m above it, flying up, inside the loaded area (Move kills a
         * missile whose target is outside it, OG 627398).
         */
        RE::ProjectileHandle launchMissile(RE::BGSProjectile* a_base, RE::TESObjectREFR& a_shooter)
        {
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            RE::ProjectileLaunchData data;
            data.origin = { a_shooter.data.location.x + 200.0f, a_shooter.data.location.y, a_shooter.data.location.z + 250.0f };
            data.projectileBase = a_base;
            data.shooter = &a_shooter;
            data.fromWeapon.object = pistol;
            data.fromAmmo = pistol ? pistol->weaponData.ammo : nullptr;
            data.equipIndex.index = 0;
            data.xAngle = -std::numbers::pi_v<float> / 2.0f;
            data.parentCell = a_shooter.GetParentCell();
            data.useOrigin = true;
            return RE::Projectile::Launch(data);
        }

        /**
         * A missile a probe launched: relaunched while it dies before its 3D loads, at most ten times.
         */
        struct Missile
        {
            RE::ProjectileHandle handle;
            int launches = 0;
            std::uint32_t waited = 0;
        };

        /**
         * The missile once it lives with its 3D; null while it waits. a_error is set when it never does.
         */
        RE::NiPointer<RE::Projectile> liveMissile(Missile& a_missile, RE::BGSProjectile* a_base, RE::TESObjectREFR& a_shooter, std::string& a_error)
        {
            auto projectile = a_missile.handle ? a_missile.handle.get() : RE::NiPointer<RE::Projectile>();
            if (!projectile) {
                if (a_missile.launches >= 10) {
                    a_error = "the missile never lived long enough";
                    return {};
                }
                a_missile.handle = launchMissile(a_base, a_shooter);
                ++a_missile.launches;
                return {};
            }
            if (!projectile->Get3D()) {
                if (++a_missile.waited > 300) {
                    a_error = "the missile has no 3D after 300 frames";
                }
                return {};
            }
            return projectile;
        }

        void killMissile(Missile& a_missile)
        {
            if (const auto projectile = a_missile.handle ? a_missile.handle.get() : RE::NiPointer<RE::Projectile>()) {
                if (!(projectile->flags & KILLED)) {
                    projectile->Kill();
                }
            }
            a_missile = {};
        }

        // ---- a stimpak of the probe's own, with its Havok body

        struct PlacedBody
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0;
            bool woken = false;

            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::NiAVObject* root = nullptr;
            RE::bhkNPCollisionObject* collision = nullptr;
            RE::bhkWorld* world = nullptr;
            RE::hknpBSWorld* havok = nullptr;
            RE::hknpBodyId id{ NO_BODY };
        };

        /**
         * Places the stimpak in front of the player on the first call, then waits for its body in the broad phase.
         * Nothing while it waits; an error text, or an empty one once everything in a_placed is there.
         */
        std::optional<std::string> findBody(Context& ctx, PlacedBody& a_placed)
        {
            if (!a_placed.handle) {
                constexpr float DISTANCE = 120.0f;
                constexpr float HEIGHT = 60.0f;
                auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!object) {
                    return "there is no stimpak";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                position.z += HEIGHT;
                a_placed.handle = f4cf::game::placeInWorld(*object, position, 0.0f);
                const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the stimpak wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            a_placed.reference = a_placed.handle.get();
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            a_placed.world = cell ? cell->GetbhkWorld() : nullptr;
            a_placed.havok = RE::hknpBSWorld::FromBhkWorld(a_placed.world);
            a_placed.root = a_placed.reference ? a_placed.reference->Get3D() : nullptr;
            a_placed.collision = a_placed.root ? RE::bhkUtilFunctions::FindFirstCollisionObject(a_placed.root) : nullptr;
            a_placed.id = a_placed.collision ? a_placed.collision->GetBodyId() : RE::hknpBodyId{ NO_BODY };
            if (a_placed.havok && a_placed.id.value != NO_BODY && a_placed.world->IsBodyAdded(a_placed.id)) {
                bool inBroadPhase = false;
                {
                    const RE::hknpBSWorld::ReadLock lock{ *a_placed.havok };
                    inBroadPhase = a_placed.havok->GetBody(a_placed.id).broadPhaseId != 0xFFFFFFFF;
                }
                if (!inBroadPhase && !a_placed.woken) {
                    // on 1.11.240 a placed body can wait to be added until something wakes it
                    a_placed.woken = RE::bhkWorld::Activate(a_placed.root, true, true, true);
                }
                if (inBroadPhase && ++a_placed.since >= SETTLING_FRAMES) {
                    return "";
                }
            }
            if (++a_placed.waited > BODY_FRAMES) {
                return std::format("no body after {} frames: 3D {}, collision object {}, body ID {:X}",
                    BODY_FRAMES,
                    className(a_placed.root),
                    className(a_placed.collision),
                    a_placed.id.value);
            }
            return std::nullopt;
        }

        void removeBody(Context& ctx, PlacedBody& a_placed)
        {
            if (const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_placed = {};
        }

        /**
         * A copy of the body, read under the world's lock.
         */
        RE::hknpBody bodyOf(const PlacedBody& a_placed)
        {
            const RE::hknpBSWorld::ReadLock lock{ *a_placed.havok };
            return a_placed.havok->GetBody(a_placed.id);
        }

        /**
         * The body's linear velocity, read from its motion under the world's lock.
         */
        RE::hkVector4f velocityOf(const PlacedBody& a_placed)
        {
            const RE::hknpBSWorld::ReadLock lock{ *a_placed.havok };
            return a_placed.havok->GetBodyMotion(a_placed.id)->linearVelocity;
        }

        // ---- a settler of the probe's own

        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its AI runs
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler in front of the player on the first call, then waits for its 3D, biped, high process data
         * and movement controller. Nothing while it waits; an error text, or an empty one once it is ready.
         */
        std::optional<std::string> findActor(Context& ctx, PlacedActor& a_placed)
        {
            if (!a_placed.handle) {
                constexpr float DISTANCE = 250.0f;
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                a_placed.handle = f4cf::game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            a_placed.reference = a_placed.handle.get();
            a_placed.actor = a_placed.reference ? a_placed.reference->As<RE::Actor>() : nullptr;
            const auto* process = a_placed.actor ? a_placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && a_placed.actor->Get3D() && a_placed.actor->biped && a_placed.actor->movementController) {
                ++a_placed.since;
                return "";
            }
            if (++a_placed.waited > PLACING_FRAMES) {
                return std::format("no AI after {} frames: actor {}, process {}", PLACING_FRAMES, a_placed.actor != nullptr, process != nullptr);
            }
            return std::nullopt;
        }

        void removeActor(Context& ctx, PlacedActor& a_placed)
        {
            if (const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_placed = {};
        }

        // ---- the missile: ApplyImpactForce, Kill

        struct MissileState
        {
            PlacedBody body;
            Missile missile;
            bool seen = false;
            float launchZ = 0.0f;
        };

        /**
         * Once the stimpak's body is in the world and the missile has moved once: the missile pushes the stimpak up by its
         * base's force (the body's velocity, read from its motion, gains upwards), then is killed (its flag 25, which
         * the engine reads, is set).
         */
        Step missileStep(Context& ctx, MissileState& a_state)
        {
            const auto found = findBody(ctx, a_state.body);
            if (!found) {
                return Step::next();
            }
            const auto end = [&](Step a_outcome) {
                killMissile(a_state.missile);
                removeBody(ctx, a_state.body);
                return a_outcome;
            };
            if (!found->empty()) {
                return end(Step::fail(*found));
            }
            auto* base = missileBase(true);
            if (!base || !RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                return end(Step::fail("no missile base form with a force, or no 10mm pistol"));
            }
            std::string error;
            const auto projectile = liveMissile(a_state.missile, base, *RE::PlayerCharacter::GetSingleton(), error);
            if (!projectile) {
                return error.empty() ? Step::next() : end(Step::fail(error));
            }
            // ApplyImpactForce and Kill on a missile the engine has moved once, as R4's refs-projectile does
            if (!a_state.seen) {
                a_state.seen = true;
                a_state.launchZ = projectile->data.location.z;
                return Step::next();
            }
            if (common::fEqual(projectile->data.location.z, a_state.launchZ, 0.01f)) {
                return ctx.step() < 400 ? Step::next() : end(Step::fail("the missile never moved from its launch point"));
            }
            ctx.note("missile", std::format("{}, base {:08X}, force {}", className(projectile.get()), base->GetFormID(), base->data.force));

            // ApplyImpactForce (VR 0x105A780): rdx the point, r8 the direction, r9d the body; it pushes only a dynamic body
            // (body flags 2 set, 4 clear) and scales both vectors to Havok units itself
            const auto body = bodyOf(a_state.body);
            ctx.note("stimpak body flags", std::format("{:08X}", body.flags));
            if (!RE::IsBodyDynamic(body)) {
                return end(Step::fail("the stimpak's body isn't dynamic"));
            }
            RE::bhkWorld::Activate(a_state.body.root, true, true, true);
            const auto before = velocityOf(a_state.body);
            const RE::NiPoint3 at = a_state.body.reference->data.location;
            const RE::NiPoint3 up{ 0.0f, 0.0f, 1.0f };
            projectile->ApplyImpactForce(at, up, a_state.body.id);
            const auto after = velocityOf(a_state.body);
            ctx.note("stimpak velocity z", std::format("{:.4f} before ApplyImpactForce, {:.4f} after", before.z, after.z));
            if (!(after.z - before.z > 0.01f)) {
                return end(Step::fail("ApplyImpactForce didn't push the stimpak's body up"));
            }

            if (projectile->flags & KILLED) {
                return end(Step::fail("the missile was already killed"));
            }
            projectile->Kill();
            const bool killed = (projectile->flags & KILLED) != 0;
            ctx.note("kill flag after Kill", killed ? "set" : "clear");
            return end(killed ? Step::pass() : Step::fail("Kill didn't set the projectile's kill flag"));
        }

        // ---- an explosion: GetActorOwner, GetDamage, ProcessTargets

        /**
         * An explosion base with damage that spawns nothing, the smallest of them; null when there is none.
         */
        RE::BGSExplosion* explosionBase()
        {
            RE::BGSExplosion* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSExplosion>()) {
                if (!base || !(base->data.damage > 0.0f) || base->data.spawnProjectile || base->data.impactPlacedObject) {
                    continue;
                }
                if (!found || base->data.outerRadius < found->data.outerRadius) {
                    found = base;
                }
            }
            return found;
        }

        struct ExplosionState
        {
            RE::ObjectRefHandle handle;
            RE::BGSExplosion* base = nullptr;
        };

        /**
         * The getters and ProcessTargets on an explosion the probe placed far from the player. Empty when they fit.
         * Explosion's fields are alike on all four (GetDamage 1.00 alike VR/1.10.163; ProcessTargets writes +5F8 on all).
         */
        std::string checkExplosion(Context& ctx, RE::Explosion& a_explosion, const RE::BGSExplosion& a_base)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            // GetDamage (VR 0x10316B0): calculatedDamage when not below 0, else the base's damage times damageMult (a weapon
            // source's actor value scales it further; the probe's explosion has none), kept in calculatedDamage
            a_explosion.calculatedDamage = -1.0f;
            const float expected = a_base.data.damage * a_explosion.damageMult;
            const float damage = a_explosion.GetDamage();
            ctx.note("damage", std::format("{} (base {} x mult {}), kept {}", damage, a_base.data.damage, a_explosion.damageMult, a_explosion.calculatedDamage));
            if (std::abs(damage - expected) > 0.001f * (std::max)(1.0f, std::abs(expected))) {
                return "GetDamage isn't the base's damage times damageMult";
            }

            // GetActorOwner (VR 0x10317F0): the owner handle's reference when it is an actor (form type 0x41), else null
            const auto original = a_explosion.owner;
            const auto* originalOwner = a_explosion.GetActorOwner();
            ctx.note("owner as placed", originalOwner ? std::format("{:08X}", originalOwner->GetFormID()) : "none");
            a_explosion.owner = player->GetHandle();
            const auto* asPlayer = a_explosion.GetActorOwner();
            a_explosion.owner = a_explosion.GetHandle();
            const auto* asItself = a_explosion.GetActorOwner();
            a_explosion.owner = original;
            if (asPlayer != player) {
                return "GetActorOwner doesn't give the player for the player's handle";
            }
            if (asItself) {
                return "GetActorOwner gives an actor for the explosion's own handle";
            }

            // ProcessTargets marks the explosion processed first (VR 0x10320EB: or dword [rcx+0x5F8], 4), then hits each
            // target not hit yet: run again, it hits nothing new
            a_explosion.flags &= ~4u;
            a_explosion.ProcessTargets();
            ctx.note("flags after ProcessTargets", std::format("{:X}", a_explosion.flags));
            if (!(a_explosion.flags & 4u)) {
                return "ProcessTargets didn't mark the explosion processed";
            }
            return {};
        }

        Step explosionStep(Context& ctx, ExplosionState& a_state)
        {
            if (ctx.step() == 0) {
                a_state.base = explosionBase();
                if (!a_state.base) {
                    return Step::fail("no explosion base with damage that spawns nothing");
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                const float away = (std::max)(1500.0f, a_state.base->data.outerRadius + 1000.0f);
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * away;
                position.y += std::cos(player.data.angle.z) * away;
                position.z += 300.0f;
                a_state.handle = f4cf::game::placeInWorld(*a_state.base, position, 0.0f);
                ctx.note("explosion base",
                    std::format("{:08X}, damage {}, outer radius {}, {} units away", a_state.base->GetFormID(), a_state.base->data.damage, a_state.base->data.outerRadius, away));
                return a_state.handle ? Step::next() : Step::fail("PlaceAtMe of the explosion base gave no reference");
            }
            const auto reference = a_state.handle.get();
            if (!reference) {
                return Step::fail("the explosion was gone a frame after it was placed");
            }
            if (className(reference.get()) != "Explosion") {
                return Step::fail(std::format("PlaceAtMe of an explosion base made a {}", className(reference.get())));
            }
            const auto error = checkExplosion(ctx, static_cast<RE::Explosion&>(*reference), *a_state.base);
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        // ---- a settler's weapon: CalculateAimModelWobble, IsActorUsingMelee, SetOriginAndDirection, CreateMuzzleFlash

        /**
         * The EquippedWeaponData of the actor's equipped item at a_index, null when there is none.
         */
        RE::EquippedWeaponData* weaponData(RE::Actor& a_actor, const RE::BGSEquipIndex a_index)
        {
            auto& middleHigh = *a_actor.currentProcess->middleHigh;
            const RE::BSAutoLock lock{ middleHigh.equippedItemsLock };
            for (const auto& item : middleHigh.equippedItems) {
                if (item.equipIndex.index == a_index.index && className(item.data.get()) == "EquippedWeaponData") {
                    return static_cast<RE::EquippedWeaponData*>(item.data.get());
                }
            }
            return nullptr;
        }

        /**
         * The wobble the engine works out for a non-player actor without perks (VR 0x64F7C0): 1 - min(1, the equipped
         * weapons' aim model base stability) x AimStability, in 0..1. From the fields and the tested GetActorValue.
         */
        float expectedWobble(RE::Actor& a_actor, std::string& a_how)
        {
            float factor = 1.0f;
            {
                auto& middleHigh = *a_actor.currentProcess->middleHigh;
                const RE::BSAutoLock lock{ middleHigh.equippedItemsLock };
                for (const auto& item : middleHigh.equippedItems) {
                    if (!item.item.object || !item.item.object->Is(RE::ENUM_FORM_ID::kWEAP) || className(item.data.get()) != "EquippedWeaponData") {
                        continue;
                    }
                    if (const auto* model = static_cast<const RE::EquippedWeaponData*>(item.data.get())->aimModel) {
                        factor = (std::min)(factor, model->aimModelData.aimModelBaseStability);
                    }
                }
            }
            const float stability = a_actor.GetActorValue(*RE::ActorValue::GetSingleton()->aimStability);
            a_how = std::format("factor {}, AimStability {}", factor, stability);
            return std::clamp(1.0f - factor * stability, 0.0f, 1.0f);
        }

        /**
         * Whether an equipped weapon is melee as the engine tells it (VR 0x113F789: type + 1 at most 7, so kHandToHand to
         * kTwoHandAxe, and kNone), from the forms' type.
         */
        bool hasMeleeWeapon(RE::Actor& a_actor)
        {
            auto& middleHigh = *a_actor.currentProcess->middleHigh;
            const RE::BSAutoLock lock{ middleHigh.equippedItemsLock };
            for (const auto& item : middleHigh.equippedItems) {
                if (auto* weapon = item.item.object ? item.item.object->As<RE::TESObjectWEAP>() : nullptr) {
                    const auto type = weapon->weaponData.type.underlying();
                    if (type <= 6 || type == 0xFF) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * A one- or two-handed melee weapon of the game: a known one by name, else the first named one.
         */
        RE::TESObjectWEAP* meleeWeapon()
        {
            RE::TESObjectWEAP* first = nullptr;
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                const auto type = weapon ? weapon->weaponData.type.underlying() : 0xFF;
                if (type < 1 || type > 6 || view(weapon->GetFullName()).empty()) {
                    continue;
                }
                const auto name = view(weapon->GetFullName());
                if (name == "Baseball Bat" || name == "Lead Pipe" || name == "Machete" || name == "Combat Knife") {
                    return weapon;
                }
                first = first ? first : weapon;
            }
            return first;
        }

        void equip(RE::Actor& a_actor, RE::TESObjectWEAP* a_weapon)
        {
            a_actor.AddObjectToContainer(a_weapon, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const RE::BGSObjectInstance instance(a_weapon, nullptr);
            RE::ActorEquipManager::GetSingleton()->EquipObject(&a_actor, instance, 0, 1, nullptr, false, true, false, true, false);
        }

        std::string checkWobble(Context& ctx, RE::Actor& a_actor, const char* a_when)
        {
            std::string how;
            const float expected = expectedWobble(a_actor, how);
            const float wobble = RE::CombatFormulas::CalculateAimModelWobble(&a_actor);
            ctx.note(std::format("aim wobble {}", a_when), std::format("{} ({}, expected {})", wobble, how, expected));
            return std::abs(wobble - expected) > 0.001f ? std::format("CalculateAimModelWobble {} isn't 1 - weapon stability x AimStability", a_when) : "";
        }

        /**
         * SetOriginAndDirection on a launch of the settler's pistol (VR 0x104F887, an actor but the player): the origin is
         * its fire node's world position (Actor::GetFireNode), or its own position without one. The angles it sets only
         * with an aim of the combat controller: noted.
         */
        std::string checkOrigin(Context& ctx, RE::Actor& a_actor, RE::TESObjectWEAP* a_pistol)
        {
            constexpr float SENTINEL = 100.0f;
            RE::ProjectileLaunchData data;
            data.origin = { a_actor.data.location.x, a_actor.data.location.y, a_actor.data.location.z - 100000.0f };
            data.projectileBase = missileBase(false);
            data.shooter = &a_actor;
            data.fromWeapon.object = a_pistol;
            data.fromAmmo = a_pistol->weaponData.ammo;
            data.equipIndex = MAIN_HAND;
            data.zAngle = SENTINEL;
            data.xAngle = SENTINEL;
            data.parentCell = a_actor.GetParentCell();
            RE::Projectile::SetOriginAndDirection(data);
            const float off = distance(data.origin, a_actor.data.location);
            ctx.note("shot origin",
                std::format("{:.1f} {:.1f} {:.1f}, {:.1f} from the settler; angles z {}, x {}", data.origin.x, data.origin.y, data.origin.z, off, data.zAngle, data.xAngle));
            return off < 250.0f ? "" : "SetOriginAndDirection didn't put the origin at the settler";
        }

        /**
         * CreateMuzzleFlash after ClearMuzzleFlashes (tested): the main hand's EquippedWeaponData gets a MuzzleFlash
         * (VR 0xECC5F1) whose projectile base and shooter (MuzzleFlash's constructor, VR 0x104B720) are the missile's.
         */
        std::string checkMuzzleFlash(Context& ctx, RE::Actor& a_actor, RE::Projectile& a_projectile)
        {
            auto* process = a_actor.currentProcess;
            auto* data = weaponData(a_actor, MAIN_HAND);
            ctx.note("missile equip index", std::to_string(a_projectile.equipIndex.index));
            if (!data) {
                return "the settler's main hand has no EquippedWeaponData";
            }
            process->ClearMuzzleFlashes();
            if (data->muzzleFlash) {
                return "ClearMuzzleFlashes left a muzzle flash";
            }
            process->CreateMuzzleFlash(&a_projectile, &a_actor);
            const auto* flash = data->muzzleFlash;
            const bool fits = flash && flash->projectileBase == a_projectile.data.objectReference && flash->shooter == a_actor.GetHandle();
            ctx.note("muzzle flash",
                flash ? std::format("base {}, shooter is the settler {}", flash->projectileBase == a_projectile.data.objectReference, flash->shooter == a_actor.GetHandle())
                      : "none");
            process->ClearMuzzleFlashes();
            return fits ? "" : "CreateMuzzleFlash made no muzzle flash of the missile and the settler";
        }

        struct WeaponState
        {
            PlacedActor placed;
            int phase = 0;
            std::uint32_t frames = 0;
            Missile missile;
            RE::TESObjectWEAP* melee = nullptr;
        };

        Step weaponStep(Context& ctx, WeaponState& a_state)
        {
            const auto found = findActor(ctx, a_state.placed);
            if (!found) {
                return Step::next();
            }
            const auto end = [&](Step a_outcome) {
                killMissile(a_state.missile);
                removeActor(ctx, a_state.placed);
                return a_outcome;
            };
            const auto outcome = [&](const std::string& a_error) {
                return a_error.empty() ? Step::next() : end(Step::fail(a_error));
            };
            if (!found->empty()) {
                return end(Step::fail(*found));
            }
            auto& actor = *a_state.placed.actor;
            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            if (!pistol) {
                return end(Step::fail("there is no 10mm pistol"));
            }
            switch (a_state.phase) {
            case 0: {
                // unarmed: a known AimStability, the wobble; what IsActorUsingMelee says unarmed is noted
                if (a_state.placed.since < SETTLING_FRAMES) {
                    return Step::next();
                }
                actor.SetBaseActorValue(*RE::ActorValue::GetSingleton()->aimStability, 0.4f);
                if (auto error = checkWobble(ctx, actor, "unarmed"); !error.empty()) {
                    return end(Step::fail(error));
                }
                ctx.note("using melee unarmed", std::format("{} (a melee weapon equipped {})", RE::CombatUtilities::IsActorUsingMelee(&actor), hasMeleeWeapon(actor)));
                equip(actor, pistol);
                a_state.phase = 1;
                return Step::next();
            }
            case 1: {
                const bool held = actor.GetCurrentWeapon(MAIN_HAND).object == pistol && actor.biped->GetBipObject(RE::BIPED_OBJECT::kWeaponGun)->partClone;
                if (!held) {
                    return ++a_state.frames > EQUIP_FRAMES ? end(Step::fail("the settler doesn't take the pistol")) : Step::next();
                }
                if (hasMeleeWeapon(actor)) {
                    return end(Step::fail("the settler with the pistol has a melee weapon equipped too"));
                }
                if (RE::CombatUtilities::IsActorUsingMelee(&actor)) {
                    return end(Step::fail("IsActorUsingMelee is true for a settler with the pistol alone"));
                }
                if (auto error = checkWobble(ctx, actor, "with the pistol"); !error.empty()) {
                    return end(Step::fail(error));
                }
                if (auto error = checkOrigin(ctx, actor, pistol); !error.empty()) {
                    return end(Step::fail(error));
                }
                a_state.phase = 2;
                a_state.frames = 0;
                return Step::next();
            }
            case 2: {
                std::string error;
                const auto projectile = liveMissile(a_state.missile, missileBase(false), actor, error);
                if (!projectile) {
                    return outcome(error);
                }
                if (auto flash = checkMuzzleFlash(ctx, actor, *projectile); !flash.empty()) {
                    return end(Step::fail(flash));
                }
                killMissile(a_state.missile);
                a_state.melee = meleeWeapon();
                if (!a_state.melee) {
                    return end(Step::fail("the game has no melee weapon"));
                }
                ctx.note("melee weapon", std::format("{} {:08X}", view(a_state.melee->GetFullName()), a_state.melee->GetFormID()));
                equip(actor, a_state.melee);
                a_state.phase = 3;
                a_state.frames = 0;
                return Step::next();
            }
            default: {
                if (actor.GetCurrentWeapon(MAIN_HAND).object != a_state.melee) {
                    return ++a_state.frames > EQUIP_FRAMES ? end(Step::fail("the settler doesn't take the melee weapon")) : Step::next();
                }
                const bool melee = RE::CombatUtilities::IsActorUsingMelee(&actor);
                ctx.note("using melee with it", std::format("{}", melee));
                return end(melee ? Step::pass() : Step::fail("IsActorUsingMelee is false for a settler with a melee weapon"));
            }
            }
        }

        // ---- the player's attack handler: DoRightAttack

        /**
         * DoRightAttack on the player's AttackBlockHandler with its timer run out: past the timer it always starts the
         * power-attack check (VR 0xFC7C94..0xFC7CD2): checkForPowerAttack kRight and the two delays the Controls settings
         * fInitialPower{Attack,Bash}Delay / fSubsequentPower{Attack,Bash}Delay, found by their names. The handler's fields
         * are put back after; the attack it may start (a shot of the player's weapon) stays.
         */
        Step rightAttackStep(Context& ctx)
        {
            auto* controls = RE::PlayerControls::GetSingleton();
            auto* handler = controls ? controls->attackHandler : nullptr;
            if (className(handler) != "AttackBlockHandler") {
                return Step::fail(std::format("the player controls' attack handler is a {}", className(handler)));
            }
            constexpr std::size_t FROM = 0x28;
            std::array<std::byte, sizeof(RE::AttackBlockHandler) - FROM> saved{};
            std::memcpy(saved.data(), reinterpret_cast<std::byte*>(handler) + FROM, saved.size());

            handler->attackTimer = 0.0f;
            handler->rightAttackPrevFrame = false;
            handler->checkForPowerAttack = RE::AttackBlockHandler::POWER_ATTACK_STATE::kNone;
            handler->initialDelay = nullptr;
            handler->subsequentDelay = nullptr;
            handler->DoRightAttack();
            const auto state = handler->checkForPowerAttack.get();
            const std::string initial(handler->initialDelay ? handler->initialDelay->GetKey() : "none");
            const std::string subsequent(handler->subsequentDelay ? handler->subsequentDelay->GetKey() : "none");
            ctx.note("after DoRightAttack",
                std::format("power attack check {}, delays {} / {}, attack started {}", std::to_underlying(state), initial, subsequent, handler->rightAttackPrevFrame));
            std::memcpy(reinterpret_cast<std::byte*>(handler) + FROM, saved.data(), saved.size());

            const bool attack = initial == "fInitialPowerAttackDelay:Controls" && subsequent == "fSubsequentPowerAttackDelay:Controls";
            const bool bash = initial == "fInitialPowerBashDelay:Controls" && subsequent == "fSubsequentPowerBashDelay:Controls";
            if (state != RE::AttackBlockHandler::POWER_ATTACK_STATE::kRight || !(attack || bash)) {
                return Step::fail("DoRightAttack didn't start the right hand's power-attack check with its delay settings");
            }
            return Step::pass();
        }

        // ---- the player's holotape sound: PlayHoloTapeSound

        /**
         * The sound handle PlayHoloTapeSound plays and stops (VR 0x37D0630, 1.10.163 ID 965852, NG and AE 2664207 by
         * the functions' own lea).
         */
        RE::BSSoundHandle& holotapeSound()
        {
            static REL::Relocation<RE::BSSoundHandle*> handle{ REL::RelocationID(965852, 2664207) };
            return *handle.get();
        }

        struct HolotapeState
        {
            int phase = 0;
            std::uint32_t frames = 0;
        };

        /**
         * PlayHoloTapeSound(true) plays the handle when it isn't valid (VR 0xF281B0: IsValid, then GetSoundHandle and
         * Play), read back by the tested IsPlaying; (false) is BSSoundHandle::Stop, which marks the handle stopped
         * (state 2, VR 0x1B4AA9D) at once and leaves the ID. IsPlaying after a stop reads the audio manager's cached
         * status, which a stopped and unreleased sound may never update, so it is only noted. The handle is released at
         * the end: PlayHoloTapeSound(true) refuses a valid one, and the game never releases it.
         */
        Step holotapeStep(Context& ctx, HolotapeState& a_state)
        {
            constexpr std::uint32_t WAIT_FRAMES = 60;
            constexpr std::int8_t STATE_STOPPED = 2;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto& sound = holotapeSound();
            switch (a_state.phase) {
            case 0:
                ctx.note("at the start", std::format("id {:X}, valid {}, playing {}", sound.soundID, sound.IsValid(), sound.IsPlaying()));
                if (sound.IsValid()) {
                    // a leftover from an earlier run: (true) wouldn't play over it
                    sound.Release();
                }
                a_state.phase = 1;
                return Step::next();
            case 1:
                if (sound.IsValid()) {
                    return ++a_state.frames > WAIT_FRAMES ? Step::fail("the holotape handle stayed valid after Release") : Step::next();
                }
                player->PlayHoloTapeSound(true);
                a_state.phase = 2;
                a_state.frames = 0;
                return Step::next();
            case 2:
                if (!sound.IsPlaying()) {
                    return ++a_state.frames > WAIT_FRAMES ? Step::fail(std::format("PlayHoloTapeSound(true) played nothing (handle valid {})", sound.IsValid())) : Step::next();
                }
                {
                    const auto id = sound.soundID;
                    player->PlayHoloTapeSound(false);
                    ctx.note("after (false): id kept, state", std::format("{}, {}", sound.soundID == id, sound.state));
                    if (sound.soundID != id || sound.state != STATE_STOPPED) {
                        return Step::fail(std::format("PlayHoloTapeSound(false) didn't stop the handle (state {}, not 2)", sound.state));
                    }
                }
                a_state.phase = 3;
                a_state.frames = 0;
                return Step::next();
            default:
                if (sound.IsPlaying() && ++a_state.frames <= WAIT_FRAMES) {
                    return Step::next();
                }
                ctx.note("IsPlaying after the stop", std::format("{} after {} frames", sound.IsPlaying(), a_state.frames));
                sound.Release();
                return Step::pass();
            }
        }

#ifdef ENABLE_FALLOUT_VR
        // ---- VR: AttachMeleeCollision, DetachMeleeCollision

        struct BodyState
        {
            PlacedBody body;
        };

        /**
         * The stimpak as the player's melee weapon: AttachMeleeCollision's callback (VR 0xF38750) sets body flags 0x4000010
         * and the weapon layer (5) through the collision object; DetachMeleeCollision's (VR 0xF38810) takes the body out
         * of the world (the tested bhkWorld::IsBodyAdded).
         */
        Step meleeCollisionStep(Context& ctx, BodyState& a_state)
        {
            const auto found = findBody(ctx, a_state.body);
            if (!found) {
                return Step::next();
            }
            const auto end = [&](Step a_outcome) {
                removeBody(ctx, a_state.body);
                return a_outcome;
            };
            if (!found->empty()) {
                return end(Step::fail(*found));
            }
            constexpr std::uint32_t MELEE_FLAGS = 0x4000010;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto id = a_state.body.id;
            const auto before = bodyOf(a_state.body);
            player->AttachMeleeCollision(a_state.body.root);
            const auto after = bodyOf(a_state.body);
            ctx.note("body flags, layer",
                std::format("{:08X}, {} before AttachMeleeCollision; {:08X}, {} after",
                    before.flags,
                    before.collisionFilterInfo & 0x7F,
                    after.flags,
                    after.collisionFilterInfo & 0x7F));
            const bool marked = (before.flags & MELEE_FLAGS) != MELEE_FLAGS && (after.flags & MELEE_FLAGS) == MELEE_FLAGS;
            player->DetachMeleeCollision(a_state.body.root, nullptr);
            const bool added = a_state.body.world->IsBodyAdded(id);
            ctx.note("body in the world after DetachMeleeCollision", std::format("{}", added));
            if (!marked) {
                return end(Step::fail("AttachMeleeCollision didn't set the melee body flags 0x4000010"));
            }
            return end(added ? Step::fail("DetachMeleeCollision left the body in the world") : Step::pass());
        }

        // ---- VR: DestroyHandMouseSprings

        // The VR player's per-hand spring arrays: primaryWandHand's at +A80, the other's at +A98 (VR 0xF1AC07)
        constexpr std::size_t PRIMARY_HAND_SPRINGS = 0xA80;
        // the grab flag CreateMouseSpring sets on the held body (VR 0xF1C1F2) and the hand's destroy clears (VR 0xF1ACC1)
        constexpr std::uint32_t GRABBED_FLAG = 0x8000000;

        using SpringArray = decltype(RE::PlayerCharacter::grabSprings);

        void swapArrays(SpringArray& a, SpringArray& b)
        {
            std::array<std::byte, sizeof(SpringArray)> held{};
            std::memcpy(held.data(), &a, sizeof(SpringArray));
            std::memcpy(&a, &b, sizeof(SpringArray));
            std::memcpy(&b, held.data(), sizeof(SpringArray));
        }

        /**
         * A spring the player's grab makes (CreateMouseSpring, tested) moved into the primary hand's array, which
         * DestroyHandMouseSprings then empties: the array is empty and the body's grab flag clear.
         */
        Step handSpringsStep(Context& ctx, BodyState& a_state)
        {
            const auto found = findBody(ctx, a_state.body);
            if (!found) {
                return Step::next();
            }
            const auto end = [&](Step a_outcome) {
                removeBody(ctx, a_state.body);
                return a_outcome;
            };
            if (!found->empty()) {
                return end(Step::fail(*found));
            }
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const std::uint32_t hand = player.vrState.primaryWandHand;
            auto& handSprings = *reinterpret_cast<SpringArray*>(reinterpret_cast<std::byte*>(&player) + PRIMARY_HAND_SPRINGS);
            if (!handSprings.empty() || !player.grabSprings.empty()) {
                return end(Step::fail(std::format("the player holds something already: {} hand springs, {} grab springs", handSprings.size(), player.grabSprings.size())));
            }
            auto& reference = *a_state.body.reference;
            if (!player.CreateMouseSpring(&reference, RE::PlayerCharacter::GrabbingType::kNormal, 80.0f, a_state.body.root, reference.data.location) ||
                player.grabSprings.empty()) {
                player.DestroyMouseSprings();
                return end(Step::fail("CreateMouseSpring made no spring"));
            }
            const bool grabbedBefore = (bodyOf(a_state.body).flags & GRABBED_FLAG) != 0;
            swapArrays(player.grabSprings, handSprings);
            player.DestroyHandMouseSprings(hand, false);
            const bool emptied = handSprings.empty();
            const bool grabbedAfter = (bodyOf(a_state.body).flags & GRABBED_FLAG) != 0;
            ctx.note("hand, grab flag",
                std::format("{}, {} before DestroyHandMouseSprings, {} after; hand springs left {}", hand, grabbedBefore, grabbedAfter, handSprings.size()));
            if (!emptied) {
                swapArrays(player.grabSprings, handSprings);
                player.DestroyMouseSprings();
                return end(Step::fail("DestroyHandMouseSprings left the hand's springs"));
            }
            if (grabbedBefore && grabbedAfter) {
                return end(Step::fail("DestroyHandMouseSprings left the body's grab flag"));
            }
            return end(Step::pass());
        }

        // ---- VR: UpdateVRUI, by a hook on its start

        // UpdateVRUI's first whole instructions (VR 0xEF7180): mov rax, rsp; push rbp; push rdi; push r14; after 8 int3
        constexpr std::array<std::uint8_t, 7> UPDATE_VRUI_START{ 0x48, 0x8B, 0xC4, 0x55, 0x57, 0x41, 0x56 };
        constexpr float OWN_DELTA = 0.0123f;

        struct VRUISeen
        {
            std::uintptr_t original = 0;
            bool tried = false;
            bool written = false;
            std::string failure;
            std::atomic<std::uint32_t> calls{ 0 };
            std::atomic<std::uint32_t> onPlayer{ 0 };
            std::atomic<std::uint32_t> withDelta{ 0 }; // a game call with a frame's delta, 0 to 1 s
            std::atomic<std::uint32_t> ownCalls{ 0 }; // calls with the probe's own delta
        };

        VRUISeen& vruiSeen()
        {
            static VRUISeen seen;
            return seen;
        }

        void hookedUpdateVRUI(RE::PlayerCharacter* a_this, const float a_delta, const bool a_unk)
        {
            auto& seen = vruiSeen();
            seen.calls.fetch_add(1);
            if (a_this == RE::PlayerCharacter::GetSingleton()) {
                seen.onPlayer.fetch_add(1);
            }
            if (common::fEqual(a_delta, OWN_DELTA, 1e-6f)) {
                seen.ownCalls.fetch_add(1);
            } else if (a_delta > 0.0f && a_delta < 1.0f) {
                seen.withDelta.fetch_add(1);
            }
            reinterpret_cast<void (*)(RE::PlayerCharacter*, float, bool)>(seen.original)(a_this, a_delta, a_unk);
        }

        struct VRUIState
        {
            std::uint32_t callsBefore = 0;
            std::uint32_t ownBefore = 0;
        };

        /**
         * A hook on UpdateVRUI's start counts the game's calls over 60 frames (on the player, with a frame's delta), then
         * the probe's own call through the binding with a delta of its own must reach the hook.
         */
        Step updateVRUIStep(Context& ctx, VRUIState& a_state)
        {
            constexpr std::uint32_t COUNT_FRAMES = 60;
            auto& seen = vruiSeen();
            if (ctx.step() == 0) {
                if (!seen.tried) {
                    seen.tried = true;
                    const REL::Relocation<std::uintptr_t> function{ REL::VariantID(0, 0, 0xEF7180) };
                    const auto hook = f4cf::common::writeFunctionStartHook(function.address(),
                        UPDATE_VRUI_START,
                        reinterpret_cast<std::uintptr_t>(&hookedUpdateVRUI),
                        seen.original,
                        "UpdateVRUI probe hook",
                        f4cf::common::HookMoment::WhileRunning);
                    seen.written = hook.written();
                    seen.failure = hook.failure();
                }
                if (!seen.written) {
                    return Step::fail("the hook on UpdateVRUI wasn't written: " + seen.failure);
                }
                a_state.callsBefore = seen.calls.load();
                a_state.ownBefore = seen.ownCalls.load();
                return Step::next();
            }
            if (ctx.step() < COUNT_FRAMES) {
                return Step::next();
            }
            const auto calls = seen.calls.load() - a_state.callsBefore;
            ctx.note("game calls in 60 frames", std::format("{} (on the player {}, with a frame's delta {}, all-time)", calls, seen.onPlayer.load(), seen.withDelta.load()));
            if (calls == 0 || seen.onPlayer.load() == 0 || seen.withDelta.load() == 0) {
                return Step::fail("the game doesn't call UpdateVRUI on the player with a frame's delta");
            }
            RE::PlayerCharacter::GetSingleton()->UpdateVRUI(OWN_DELTA, false);
            const auto own = seen.ownCalls.load() - a_state.ownBefore;
            ctx.note("own calls seen", std::to_string(own));
            return own == 1 ? Step::pass() : Step::fail("the binding's call didn't reach UpdateVRUI's start with its delta");
        }
#endif
    }

    REBENCH_PROBE("Sweep", "actors-missile", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = BODY_FRAMES + 400,
            .description = "Projectile::ApplyImpactForce of a missile pushes a stimpak's body up (its motion), and Kill sets the missile's kill flag",
        },
        [](Context& ctx) -> Step {
            return missileStep(ctx, ctx.state<MissileState>());
        });

    REBENCH_PROBE("Sweep", "actors-explosion", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "an explosion placed far off: GetDamage is the base's damage times damageMult, GetActorOwner resolves an actor owner only, "
                           "ProcessTargets marks it processed",
        },
        [](Context& ctx) -> Step {
            return explosionStep(ctx, ctx.state<ExplosionState>());
        });

    REBENCH_PROBE("Sweep", "actors-settler-weapon", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 2 * EQUIP_FRAMES + 400,
            .description = "a settler unarmed, with the pistol, then a melee weapon: CalculateAimModelWobble from its AimStability and aim model, "
                           "IsActorUsingMelee false then true, SetOriginAndDirection at it, CreateMuzzleFlash of its missile",
        },
        [](Context& ctx) -> Step {
            return weaponStep(ctx, ctx.state<WeaponState>());
        });

    REBENCH_PROBE("Sweep", "actors-right-attack", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "AttackBlockHandler::DoRightAttack with the timer run out starts the right-hand power-attack check with the Controls delay settings",
        },
        [](Context& ctx) -> Step {
            return rightAttackStep(ctx);
        });

    REBENCH_PROBE("Sweep", "actors-holotape-sound", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 250,
            .description = "PlayerCharacter::PlayHoloTapeSound(true) plays the holotape sound handle (IsPlaying) and (false) stops it (the handle's state)",
        },
        [](Context& ctx) -> Step {
            return holotapeStep(ctx, ctx.state<HolotapeState>());
        });

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("Sweep", "actors-melee-collision", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = BODY_FRAMES + 10,
            .description = "VR: AttachMeleeCollision marks a stimpak's body a melee body (flags 0x4000010), DetachMeleeCollision takes it out of the world",
        },
        [](Context& ctx) -> Step {
            return meleeCollisionStep(ctx, ctx.state<BodyState>());
        });

    REBENCH_PROBE("Sweep", "actors-hand-springs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = BODY_FRAMES + 10,
            .description = "VR: DestroyHandMouseSprings empties the primary hand's springs (a grab spring moved there) and clears the body's grab flag",
        },
        [](Context& ctx) -> Step {
            return handSpringsStep(ctx, ctx.state<BodyState>());
        });

    REBENCH_PROBE("Sweep", "actors-update-vrui", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 70,
            .description = "VR: a hook on UpdateVRUI's start sees the game call it on the player each frame, and the binding's own call",
        },
        [](Context& ctx) -> Step {
            return updateVRUIStep(ctx, ctx.state<VRUIState>());
        });
#endif
}
