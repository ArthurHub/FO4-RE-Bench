// Slice S1: the layouts of the projectiles, the cameras, VATS, the actor values, the power armor's helmet and the
// player's last members, each read on a live object.

#include <cmath>
#include <numbers>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        /**
         * Whether an object's class is the named one, by its RTTI; a null pointer passes.
         */
        bool isNullOr(const void* object, const std::string_view name)
        {
            const auto rtti = re::rttiName(object);
            return !object || (rtti && rtti->name == name);
        }

        /**
         * What an object is, for a message: its class by RTTI, "null", or "no object".
         */
        std::string describe(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        /**
         * A projectile's own members against what it was launched from. Empty when they read right.
         */
        std::string checkProjectile(const RE::Projectile& projectile)
        {
            const auto* base = projectile.data.objectReference;
            if (!base || base->GetFormType() != RE::ENUM_FORM_ID::kPROJ) {
                return "its base form is no projectile";
            }
            const auto& data = static_cast<const RE::BGSProjectile*>(base)->data;
            switch (projectile.GetFormType()) {
            case RE::ENUM_FORM_ID::kPMIS:
            case RE::ENUM_FORM_ID::kPARW: {
                const auto& missile = static_cast<const RE::MissileProjectile&>(projectile);
                const auto& rotation = missile.dismemberedLimbRotation.entry[0];
                const float length = rotation.x * rotation.x + rotation.y * rotation.y + rotation.z * rotation.z;
                if (length < 0.9f || length > 1.1f) {
                    return "dismemberedLimbRotation is no rotation";
                }
                if (missile.modelCollision && !re::rttiName(missile.modelCollision.get())) {
                    return "modelCollision is no object";
                }
                if (projectile.GetFormType() == RE::ENUM_FORM_ID::kPARW) {
                    const void* poison = static_cast<const RE::ArrowProjectile&>(projectile).poison;
                    return isNullOr(poison, "AlchemyItem") ? "" : "poison is " + describe(poison);
                }
                return {};
            }
            case RE::ENUM_FORM_ID::kPGRE: {
                // BGSDecalGroup has no RTTI: the flag after it must be a flag
                const auto& grenade = static_cast<const RE::GrenadeProjectile&>(projectile);
                const auto flag = *reinterpret_cast<const std::uint8_t*>(&grenade.collisionGroupReset);
                return flag <= 1 && reinterpret_cast<std::uintptr_t>(grenade.decalGroup) % 8 == 0 ? "" : "decalGroup or collisionGroupReset doesn't read right";
            }
            case RE::ENUM_FORM_ID::kPBEA: {
                const void* launched = static_cast<const RE::BeamProjectile&>(projectile).launchData.projectileBase;
                return launched == base ? "" : "launchData has another base projectile";
            }
            case RE::ENUM_FORM_ID::kPCON: {
                const auto& cone = static_cast<const RE::ConeProjectile&>(projectile);
                // Handle3DLoaded sets the cone, right after the engine sets this flag
                constexpr std::uint64_t LOADED_3D = 0x100;
                if ((projectile.flags & LOADED_3D) == 0) {
                    return "its 3D never loaded";
                }
                const float tangent = data.coneSpread > 0.0f ? std::tan(data.coneSpread * std::numbers::pi_v<float> / 180.0f) : 0.0f;
                if (std::abs(cone.coneAngleTangent - tangent) > 0.001f || std::abs(cone.initialCollisionRadius - data.collisionRadius) > 0.001f) {
                    return std::format("cone {} and radius {}, the base projectile's are {} and {}",
                        cone.coneAngleTangent,
                        cone.initialCollisionRadius,
                        tangent,
                        data.collisionRadius);
                }
                return cone.hitBodies.size() <= cone.hitBodies.capacity() && cone.hitBodies.size() < 1000 ? "" : "hitBodies is no array";
            }
            case RE::ENUM_FORM_ID::kPBAR: {
                const auto& hits = static_cast<const RE::BarrierProjectile&>(projectile).collisionData;
                return hits.size() <= hits.capacity() && hits.size() < 1000 ? "" : "collisionData is no array";
            }
            default:
                return {};
            }
        }

        /**
         * The kinds of projectile by the flag of their base form, which Projectile::Launch tells them apart by.
         */
        struct ProjectileKind
        {
            std::uint32_t flag;
            std::string_view name;
        };

        constexpr std::array PROJECTILE_KINDS = {
            ProjectileKind{ 0x010000, "MissileProjectile" },
            ProjectileKind{ 0x020000, "GrenadeProjectile" },
            ProjectileKind{ 0x040000, "BeamProjectile" },
            ProjectileKind{ 0x080000, "FlameProjectile" },
            ProjectileKind{ 0x100000, "ConeProjectile" },
            ProjectileKind{ 0x200000, "BarrierProjectile" },
            ProjectileKind{ 0x400000, "ArrowProjectile" },
        };

        /**
         * The first base form of a kind, one without an explosion if there is one; null when the game has none.
         */
        RE::BGSProjectile* baseProjectile(const std::uint32_t flag)
        {
            RE::BGSProjectile* found = nullptr;
            for (auto* base : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (base && (base->data.flags & 0x7F0000) == flag) {
                    if (!base->data.explosionType) {
                        return base;
                    }
                    found = found ? found : base;
                }
            }
            return found;
        }

        /**
         * Launches one projectile of each kind the game has a base form of, as the 10mm pistol in the player's name, and
         * looks at each every frame until its own members read right. One that ends before its model is loaded is launched
         * again: the next one finds the model there. They start far above and beside the player and fly
         * up, so whatever they do, they do it out of reach; each ends by itself.
         */
        Step checkProjectiles(Context& ctx)
        {
            constexpr RE::TESFormID PISTOL = 0x4822;
            constexpr std::uint32_t FRAMES = 600;
            constexpr int MAX_LAUNCHES = 10;

            struct Shot
            {
                std::string_view name;
                RE::BGSProjectile* base = nullptr;
                RE::ProjectileHandle handle;
                int launches = 0;
                // empty once its members have read right
                std::string wrong = "it never showed up";
            };

            const auto launch = [](Shot& shot) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                RE::ProjectileLaunchData data;
                data.origin = { player->data.location.x + 1500.0f, player->data.location.y, player->data.location.z + 3000.0f };
                data.projectileBase = shot.base;
                data.shooter = player;
                data.fromWeapon.object = pistol;
                data.fromAmmo = pistol->weaponData.ammo;
                data.equipIndex.index = 0;
                data.xAngle = -std::numbers::pi_v<float> / 2.0f;
                data.parentCell = player->GetParentCell();
                data.useOrigin = true;
                shot.handle = RE::Projectile::Launch(data);
                ++shot.launches;
            };

            auto& shots = ctx.state<std::vector<Shot>>();

            if (ctx.step() == 0) {
                if (!RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL)) {
                    return Step::fail("no 10mm pistol");
                }
                std::string missing;
                for (const auto& [flag, name] : PROJECTILE_KINDS) {
                    auto* base = baseProjectile(flag);
                    if (!base) {
                        missing += std::format("{}{}", missing.empty() ? "" : ", ", name);
                        continue;
                    }
                    ctx.note(std::string(name), std::format("{:08X}", base->GetFormID()));
                    launch(shots.emplace_back(Shot{ .name = name, .base = base }));
                }
                ctx.note("no base form", missing.empty() ? "none" : missing);
            }

            for (auto& shot : shots) {
                if (shot.wrong.empty()) {
                    continue;
                }
                const auto projectile = shot.handle.get();
                if (!projectile) {
                    if (shot.launches < MAX_LAUNCHES) {
                        launch(shot);
                    }
                    continue;
                }
                if (const auto found = describe(projectile.get()); found != shot.name) {
                    return Step::fail(std::format("{} is a {}", shot.name, found));
                }
                shot.wrong = checkProjectile(*projectile);
            }
            const auto wrong = std::ranges::find_if(shots, [](const Shot& shot) {
                return !shot.wrong.empty();
            });
            if (wrong == shots.end()) {
                return shots.empty() ? Step::fail("the game has no projectile") : Step::pass(std::format("{} kinds", shots.size()));
            }
            return ctx.frame() < FRAMES ? Step::next() : Step::fail(std::format("{}, {} launched: {}", wrong->name, wrong->launches, wrong->wrong));
        }

        /**
         * The player's camera: each state in the slot of its ID and pointing back at the camera, the states' classes by
         * RTTI, and the members past the states.
         */
        Step checkPlayerCamera(Context& ctx)
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            for (std::uint32_t i = 0; i < RE::CameraStates::kTotal; ++i) {
                const auto* state = camera->cameraStates[i].get();
                if (!state || state->camera != camera || state->id.underlying() != i) {
                    return Step::fail(std::format("state {} is {}", i, describe(state)));
                }
            }
            const std::pair<RE::CameraState, std::string_view> classes[] = {
                { RE::CameraState::kFirstPerson, "FirstPersonState" },
                { RE::CameraState::kFree, "FreeCameraState" },
#ifdef ENABLE_FALLOUT_VR
                { RE::CameraState::kVR, "VrCameraState" },
#endif
                { RE::CameraState::k3rdPerson, "ThirdPersonState" },
                { RE::CameraState::kFurniture, "FurnitureCameraState" },
                { RE::CameraState::kBleedout, "BleedoutCameraState" },
                { RE::CameraState::kDialogue, "DialogueCameraState" },
            };
            for (const auto& [state, name] : classes) {
                if (const auto* found = camera->GetState(state).get(); !found || !isNullOr(found, name)) {
                    return Step::fail(std::format("{} is {}", name, describe(found)));
                }
            }
            ctx.note("current state", describe(camera->currentState.get()));
            ctx.note("field of view", std::format("{}, first person {}", camera->worldFOV, camera->firstPersonFOV));
            if (camera->GetCameraStateId(camera->currentState.get()) < 0) {
                return Step::fail("the current state is none of the camera's");
            }
            if (camera->worldFOV < 20.0f || camera->worldFOV > 170.0f || camera->firstPersonFOV < 20.0f || camera->firstPersonFOV > 170.0f) {
                return Step::fail("a field of view no camera has");
            }
            if (!camera->cameraTarget.get()) {
                return Step::fail("the camera has no target");
            }
            return Step::pass(std::format("{} states", std::to_underlying(RE::CameraStates::kTotal)));
        }

        /**
         * VATS: its pointers are null or of their member's class by RTTI; in VATS the attacker is the player.
         */
        Step checkVats(Context& ctx)
        {
            const auto* vats = RE::VATS::GetSingleton();
            if (const auto* sink = static_cast<const RE::BSTEventSink<RE::TESDeathEvent>*>(vats); !sink || !isNullOr(sink, "VATS")) {
                return Step::fail("the death event's sink is " + describe(sink));
            }
            const auto mode = vats->mode.underlying();
            const void* attacker = vats->VATSAttacker.get();
            const void* target = vats->VATSTarget.get();
            const void* stranger = vats->stranger.get();
            const void* light = vats->VATSLight.get();
            ctx.note("mode", std::to_string(mode));
            ctx.note("commands", std::to_string(vats->commands.size()));
            ctx.note("target", describe(target));
            ctx.note("attacker", describe(attacker));
            if (mode > 4 || vats->commands.size() > vats->commands.capacity()) {
                return Step::fail("the mode or the commands don't read right");
            }
            for (const auto* object : { attacker, target, stranger, light, static_cast<const void*>(vats->predictionProjectile.get()) }) {
                if (object && !re::rttiName(object)) {
                    return Step::fail("a pointer to no object");
                }
            }
            if (attacker && mode != 0 && attacker != RE::PlayerCharacter::GetSingleton()) {
                return Step::fail("the attacker is " + describe(attacker));
            }
            return Step::pass(mode == 0 ? "idle" : "in VATS");
        }

        /**
         * ActorValueInfo's accessors on every actor value. The ones the game's code makes have their index 0x2BC below
         * their form ID, which is the independent observation; the others' counts, pointers and types must make sense.
         */
        Step checkActorValues(Context& ctx)
        {
            constexpr std::uint32_t FIRST_ID = 0x2BC;
            constexpr std::uint32_t FIRST_FILE_ID = 0x800;
            const auto& infos = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::ActorValueInfo>();
            int made = 0;
            int dependents = 0;
            int enums = 0;
            for (const auto* info : infos) {
                const auto id = info->GetFormID();
                // a file's actor value has no index, -1
                if (id >= FIRST_ID && id < FIRST_FILE_ID && info->GetOldActorValue() != -1) {
                    if (info->GetOldActorValue() != static_cast<std::int32_t>(id - FIRST_ID)) {
                        return Step::fail(std::format("{:08X} has the index {}", id, info->GetOldActorValue()));
                    }
                    ++made;
                }
                const auto others = info->GetDependentActorValues();
                const auto names = info->GetEnumNames();
                if (others.size() > 15 || names.size() > 10 || std::to_underlying(info->GetAVType()) > std::to_underlying(RE::ActorValue::AVType::kResource)) {
                    return Step::fail(std::format("{:08X}: {} dependents, {} names, type {}", id, others.size(), names.size(), std::to_underlying(info->GetAVType())));
                }
                for (const auto* other : others) {
                    if (!other || !isNullOr(other, "ActorValueInfo")) {
                        return Step::fail(std::format("{:08X} has {} for a dependent", id, describe(other)));
                    }
                }
                dependents += static_cast<int>(others.size());
                enums += names.empty() ? 0 : 1;
            }
            ctx.note("actor values", std::format("{}, {} made by the code", infos.size(), made));
            ctx.note("dependents", std::to_string(dependents));
            ctx.note("with names", std::to_string(enums));
            if (made < 20) {
                return Step::fail("too few of the game's own actor values");
            }
            return Step::pass(std::format("{} actor values", infos.size()));
        }

        /**
         * The power armor's helmet: every pointer is null or an object, and in power armor the nodes are the ones their
         * members name, on VR the compass's the one the player's node table has too.
         */
        Step checkPowerArmorGeometry(Context& ctx)
        {
            const auto* geometry = RE::PowerArmorGeometry::GetSingleton();
            if (const auto* sink = static_cast<const RE::BSTEventSink<RE::ExitPowerArmor::Event>*>(geometry); !sink || !isNullOr(sink, "PowerArmorGeometry")) {
                return Step::fail("the event's sink is " + describe(sink));
            }
            if (const void* effect = geometry->paPipboyEffect; !effect || !isNullOr(effect, "TESImageSpaceModifier")) {
                return Step::fail("paPipboyEffect is " + describe(effect));
            }
            const auto& modes = geometry->validHUDModes.validHUDModes;
            ctx.note("HUD modes", std::to_string(modes.size()));
            if (modes.empty() || modes.size() > 100 || geometry->queued3D.size() > 3) {
                return Step::fail("the HUD modes or the queued models don't read right");
            }
            const auto* dials = geometry->paDashDials.get();
            ctx.note("paDashDials", describe(dials));
            if (!RE::PowerArmor::PlayerInPowerArmor()) {
                return Step::pass("out of power armor: the nodes are not checked");
            }
#ifdef ENABLE_FALLOUT_VR
            ctx.note("helmetRoot", geometry->helmetRoot ? geometry->helmetRoot->name.c_str() : "null");
            if (dials) {
                if (!geometry->helmetRoot || std::string_view(geometry->helmetRoot->name.c_str()) != "PowerArmorHelmetRoot") {
                    return Step::fail("helmetRoot is another node");
                }
                if (geometry->compassDials.get() != RE::PlayerCharacter::GetSingleton()->vrNodes.compassDialsNode) {
                    return Step::fail("compassDials is not the player's");
                }
                return Step::pass("the helmet's nodes");
            }
#else
            if (dials) {
                const auto* dash = geometry->paDash;
                return dash && std::string_view(dash->name.c_str()) == "PADash01:0" ? Step::pass("the helmet's nodes") : Step::fail("paDash is another node");
            }
#endif
            return Step::pass("in power armor, with no helmet up");
        }
    }

    REBENCH_PROBE("S1", "projectiles", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 700,
            .description = "Projectile::Launch of each kind the game has a base form of, high above the player: its class by RTTI, and its own members right",
        },
        checkProjectiles);

    REBENCH_PROBE("S1", "player-camera", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PlayerCamera's states are in the slots of their IDs, of their classes by RTTI, and the members past them read right",
        },
        checkPlayerCamera);

    REBENCH_PROBE("S1", "vats", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "VATS's pointers are null or objects by RTTI, and in VATS the attacker is the player",
        },
        checkVats);

    REBENCH_PROBE("S1", "actor-value-infos", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ActorValueInfo's accessors on every actor value: the index of the game's own ones fits their form ID",
        },
        checkActorValues);

    REBENCH_PROBE("S1", "power-armor-geometry", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "PowerArmorGeometry's members; its nodes are checked only in power armor with a helmet on",
        },
        checkPowerArmorGeometry);

#ifdef ENABLE_FALLOUT_VR
    // the player's members past the last flat array moved by two arrays of FO4VR's own, of which the second has the
    // Pip-Boy's menu by name
    REBENCH_PROBE("S1", "player-tail", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "FO4VR's two arrays of menu names in front of PlayerCharacter::syncedXPChange, and the flags past it",
        },
        [](Context& ctx) -> Step {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto& menus = player->unk1268;
            if (menus.size() > menus.capacity() || menus.size() > 100 || player->unk1250.size() > 100) {
                return Step::fail("unk1250 or unk1268 is no array");
            }
            ctx.note("menus", std::format("{} and {}", player->unk1250.size(), menus.size()));
            ctx.note("flags", std::format("{:02X} {:02X} {:02X}", player->unk12A3, player->unk12A4, player->unk12A5));
            const bool hasPipboy = std::ranges::any_of(menus, [](const auto& name) {
                return std::string_view(name.c_str()) == "PipboyMenu";
            });
            if (!hasPipboy) {
                return Step::fail("unk1268 does not name the Pip-Boy's menu");
            }
            if (player->isSleeping || player->playingTimeFrozen) {
                return Step::fail("the player sleeps or the playing time stands still, in the flags");
            }
            return Step::pass("the arrays and the flags");
        });
#endif
}
