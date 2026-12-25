// Round 20: the declarations its signature check found wrong (FindParentFadeNode, LoadMovie, InitMovieViewport,
// CalculateProjectileLOS), results the bindings didn't hand back, when Disable takes effect, the grass and tree managers, and the
// framework's isMovementSafe.

#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <numbers>
#include <optional>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/GameUtils.h"
#include "core/game/Placing.h"
#include "core/game/RayCast.h"
#include "core/probe/Probe.h"
#include "core/re/RayTarget.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 1500;

        std::string classOf(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : a_object ? "no RTTI" : "null";
        }

        /**
         * What a probe placed: its references, deleted at its end.
         */
        struct Placed
        {
            std::vector<RE::ObjectRefHandle> handles;
            std::uint32_t frames = 0;

            [[nodiscard]] RE::NiPointer<RE::TESObjectREFR> get(const std::size_t a_index) const
            {
                return a_index < handles.size() && handles[a_index] ? handles[a_index].get() : RE::NiPointer<RE::TESObjectREFR>();
            }

            /**
             * Whether everything placed has its 3D, and each actor its process.
             */
            [[nodiscard]] bool ready() const
            {
                return std::ranges::all_of(handles, [](const RE::ObjectRefHandle& a_handle) {
                    const auto reference = a_handle.get();
                    const auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
                    return reference && reference->Get3D() && (!actor || (actor->currentProcess && actor->currentProcess->middleHigh));
                });
            }
        };

        /**
         * Keeps a placed reference as the probe's own. False when the game gave none.
         */
        bool keep(Context& ctx, Placed& a_placed, const RE::ObjectRefHandle& a_handle)
        {
            const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return false;
            }
            ctx.ownRef(reference->GetFormID());
            a_placed.handles.push_back(a_handle);
            return true;
        }

        /**
         * Deletes what the probe placed and answers with a_outcome.
         */
        Step finish(Context& ctx, Placed& a_placed, Step a_outcome)
        {
            for (std::size_t i = 0; i < a_placed.handles.size(); ++i) {
                if (const auto reference = a_placed.get(i)) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
            }
            a_placed = {};
            return a_outcome;
        }

        /**
         * The point a_forward in front of the player and a_up above its feet.
         */
        RE::NiPoint3 ahead(const float a_forward, const float a_up)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto point = player.data.location;
            point.x += std::sin(player.data.angle.z) * a_forward;
            point.y += std::cos(player.data.angle.z) * a_forward;
            point.z += a_up;
            return point;
        }

        bool isNear(const RE::NiPoint3& a_one, const RE::NiPoint3& a_other, const float a_within)
        {
            return a_one.GetDistance(a_other) <= a_within;
        }

        void walk(RE::NiAVObject* a_object, const std::function<void(RE::NiAVObject&)>& a_visit)
        {
            if (!a_object) {
                return;
            }
            a_visit(*a_object);
            if (auto* node = a_object->IsNode()) {
                for (auto& child : node->children) {
                    walk(child.get(), a_visit);
                }
            }
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/scene-parent-fade

        /**
         * The fade node FindParentFadeNode should give, read from the parent chain: the nearest with flags bit 14 whose
         * class is a fade node's.
         */
        RE::NiAVObject* parentFadeByChain(RE::NiAVObject* a_object)
        {
            for (auto* object = a_object; object; object = object->parent) {
                if ((object->GetFlags() >> 14 & 1) != 0 && object->IsFadeNode()) {
                    return object;
                }
            }
            return nullptr;
        }

        /**
         * FindParentFadeNode over every object of the cell's references with 3D, against the parent chain; then the same
         * code called with a slot of the probe's as its second argument: 1.10.984 and later write null there, 1.10.163 and
         * VR leave it. That write is what a caller that passes one argument risks.
         */
        Step parentFadeStep(Context& ctx)
        {
            auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            std::size_t asked = 0;
            std::size_t found = 0;
            RE::NiAVObject* leaf = nullptr;
            std::optional<std::string> why;
            for (const auto& reference : cell->references) {
                if (asked > 2000 || why) {
                    break;
                }
                walk(reference ? reference->Get3D() : nullptr, [&](RE::NiAVObject& a_object) {
                    const auto* wanted = parentFadeByChain(&a_object);
                    const auto* given = RE::BSFadeNode::FindParentFadeNode(&a_object);
                    ++asked;
                    if (wanted) {
                        ++found;
                        leaf = &a_object;
                    }
                    if (!why && static_cast<const void*>(given) != static_cast<const void*>(wanted)) {
                        why = std::format("FindParentFadeNode of a {} gave a {}, its parents hold a {}", classOf(&a_object), classOf(given), classOf(wanted));
                    }
                });
            }
            ctx.note("objects asked, with a fade node", std::format("{}, {}", asked, found));
            if (why) {
                return Step::fail(*why);
            }
            if (!leaf || RE::BSFadeNode::FindParentFadeNode(nullptr)) {
                return leaf ? Step::fail("FindParentFadeNode of null isn't null") : Step::fail("no object of the cell has a fade node above it");
            }
            using Raw = RE::BSFadeNode* (*)(RE::NiAVObject*, RE::NiAVObject**);
            static REL::Relocation<Raw> raw{ REL::RelocationID(709113, 2316478) };
            RE::NiAVObject* slot = leaf;
            const auto* given = raw(leaf, &slot);
            const bool writes = !REL::Module::IsVR() && !REL::Module::IsF4();
            ctx.note("the second argument's slot", slot ? "left as it was" : "null after the call");
            if (static_cast<const void*>(given) != static_cast<const void*>(parentFadeByChain(leaf))) {
                return Step::fail("with a second argument the result is another");
            }
            return writes == (slot == nullptr) ? Step::pass() : Step::fail("the second argument isn't used as this runtime's code reads");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/combat-projectile-los

        /**
         * The first loaded projectile whose collision radius is below 5, or 5 and more (the engine's own limit between a ray
         * and a sphere).
         */
        RE::BGSProjectile* projectileOf(const bool a_sphere)
        {
            for (auto* projectile : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSProjectile>()) {
                if (projectile && (projectile->data.collisionRadius >= 5.0f) == a_sphere) {
                    return projectile;
                }
            }
            return nullptr;
        }

        /**
         * A container placed in front of the player: CalculateProjectileLOS along a ray through it gives 3D under the
         * container's, both for a projectile cast as a ray and for one cast as a sphere (which needs a collector); a ray that
         * ends before it gives null. FindReferenceFor3D and the pick's or the collector's own hit say so independently.
         */
        Step projectileLosStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            constexpr float HEIGHT = 90.0f;
            constexpr float AWAY = 250.0f;
            if (ctx.step() == 0) {
                return keep(ctx, placed, re::placeContainerAt(ahead(AWAY, HEIGHT))) ? Step::next() : Step::fail("no container could be placed");
            }
            if (!placed.ready() || ++placed.frames < 30) {
                return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, placed, Step::fail("the container has no 3D"));
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto box = placed.get(0);
            RE::NiPoint3 middle;
            box->GetObjectCenter(middle);
            const auto cast = [&](RE::BGSProjectile* a_projectile, const float a_part, bool& a_hit) {
                const auto start = ahead(60.0f, HEIGHT);
                RE::bhkPickData pick;
                pick.SetStartEnd(start, start + (middle - start) * a_part);
                pick.collisionFilter = player->GetCollisionFilter();
                const bool sphere = a_projectile->data.collisionRadius >= 5.0f;
                RE::hknpClosestHitCollector collector;
                if (sphere) {
                    pick.collector = reinterpret_cast<std::int64_t>(&collector);
                }
                auto* object = RE::CombatUtilities::CalculateProjectileLOS(player, a_projectile, pick);
                a_hit = sphere ? collector.hasHit : pick.HasHit();
                return object;
            };
            for (const bool sphere : { false, true }) {
                auto* projectile = projectileOf(sphere);
                const std::string kind = sphere ? "sphere" : "ray";
                if (!projectile) {
                    ctx.note(kind, "no such projectile in the load order");
                    continue;
                }
                bool hit = false;
                bool hitShort = false;
                RE::NiPointer<RE::NiAVObject> object{ cast(projectile, 1.5f, hit) };
                const auto* before = cast(projectile, 0.2f, hitShort);
                const auto* owner = object ? RE::TESObjectREFR::FindReferenceFor3D(object.get()) : nullptr;
                ctx.note(kind,
                    std::format("{:08X} radius {:.1f}: a {} (low byte {:02X}), the reference {:08X}, hit {}; short of it {}, hit {}",
                        projectile->GetFormID(),
                        projectile->data.collisionRadius,
                        classOf(object.get()),
                        reinterpret_cast<std::uintptr_t>(object.get()) & 0xFF,
                        owner ? owner->GetFormID() : 0,
                        hit,
                        before ? "3D" : "null",
                        hitShort));
                if (!object || !hit || owner != box.get()) {
                    return finish(ctx, placed, Step::fail(std::format("the {} through the container didn't give its 3D", kind)));
                }
                if (before || hitShort) {
                    return finish(ctx, placed, Step::fail(std::format("the {} that ends before the container hit something", kind)));
                }
            }
            return finish(ctx, placed, Step::pass("the 3D of the container in the ray, null short of it"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/framework-movement-safe

        /**
         * The framework's isMovementSafe against castRay, which asks the physics world itself: no step through a container
         * of the probe's, but one that ends before it and one that ends just inside it; then a turn of steps around the
         * player.
         */
        Step movementSafeStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            constexpr float HEIGHT = 90.0f;
            if (ctx.step() == 0) {
                return keep(ctx, placed, re::placeContainerAt(ahead(250.0f, HEIGHT))) ? Step::next() : Step::fail("no container could be placed");
            }
            if (!placed.ready() || ++placed.frames < 30) {
                return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, placed, Step::fail("the container has no 3D"));
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto ray = [&](const RE::NiPoint3& a_from, const RE::NiPoint3& a_to) {
                return game::castRay(a_from, a_to, { .passThrough = 0, .filter = player->GetCollisionFilter().filter }).hit;
            };
            RE::NiPoint3 middle;
            placed.get(0)->GetObjectCenter(middle);
            const auto start = ahead(60.0f, HEIGHT);
            const auto through = start + (middle - start) * 1.5f;
            const auto hit = ray(start, through);
            const auto* owner = hit && hit->object ? RE::TESObjectREFR::FindReferenceFor3D(hit->object.get()) : nullptr;
            if (!hit || owner != placed.get(0).get()) {
                return finish(ctx, placed, Step::fail("the ray through the container doesn't meet it"));
            }
            const auto toward = (through - start) / (through - start).Length();
            const bool safeThrough = game::isMovementSafe(player, start, through);
            const bool safeBefore = game::isMovementSafe(player, start, start + toward * (hit->distance * 0.8f));
            const bool safeInto = game::isMovementSafe(player, start, start + toward * (hit->distance / 0.95f));
            ctx.note("the container",
                std::format("met at {:.1f} of {:.1f}: safe through it {}, before it {}, to just inside it {}",
                    hit->distance,
                    (through - start).Length(),
                    safeThrough,
                    safeBefore,
                    safeInto));
            if (safeThrough || !safeBefore || !safeInto) {
                return finish(ctx, placed, Step::fail("isMovementSafe misjudges a step at the container"));
            }
            constexpr int TURN = 24;
            constexpr float REACH = 1500.0f;
            int blocked = 0;
            const auto from = ahead(0.0f, HEIGHT);
            for (int i = 0; i < TURN; ++i) {
                const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / TURN;
                const auto to = from + RE::NiPoint3{ std::sin(angle) * REACH, std::cos(angle) * REACH, 0.0f };
                const auto met = ray(from, to);
                const bool safe = !met || met->distance / REACH >= 0.9f;
                blocked += !safe;
                if (game::isMovementSafe(player, from, to) != safe) {
                    return finish(ctx, placed, Step::fail(std::format("a step at {} of {} of a turn: the ray says {}", i, TURN, safe ? "safe" : "blocked")));
                }
            }
            ctx.note("a turn of steps", std::format("{} of {} blocked, as the ray says", blocked, TURN));
            return finish(ctx, placed, Step::pass("isMovementSafe answers as the ray does"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/ui-load-movie

        /**
         * A menu of the probe's, never registered or shown.
         */
        class ProbeMenu : public RE::IMenu
        {};

        /**
         * LoadMovie by the cursor menu's name into a menu of the probe's. On 1.11.240 the engine's LoadMovie hands its wide
         * screen argument to InitMovieViewport, which is watched there: it must get the value the binding passed, true and
         * then false.
         */
        Step loadMovieStep(Context& ctx)
        {
            const bool ae = REL::Module::IsAE();
            static const REL::Relocation<std::uintptr_t> viewport{ REL::RelocationID(206895, 2287430, 206895, 4494254) };
            re::Watch* watch = nullptr;
            if (ae) {
                watch = &re::installWatch({ .binding = "BSScaleformManager::InitMovieViewport",
                    .function = viewport.address(),
                    .prologues = { "", "", "488BC448895808", "" },
                    .shape = re::WatchShape::ThisIntTwoFloats });
                if (!watch->written()) {
                    return Step::fail("the InitMovieViewport watch wasn't written: " + watch->failure());
                }
            }
            auto* manager = RE::BSScaleformManager::GetSingleton();
            for (const bool bars : { true, false }) {
                const std::unique_ptr<ProbeMenu> menu{ new ProbeMenu() };
                if (watch) {
                    watch->clear();
                }
                const bool loaded = manager->LoadMovie(*menu, menu->uiMovie, "CursorMenu", nullptr, RE::BSScaleformManager::ScaleModeType::kShowAll, 0.0f, bars);
                RE::Scaleform::GFx::Value root;
                if (!loaded || !menu->uiMovie || !menu->uiMovie->GetVariable(&root, "root") || !root.IsDisplayObject()) {
                    return Step::fail(std::format("LoadMovie gave {} and {}", loaded, menu->uiMovie ? "a movie without a root" : "no movie"));
                }
                if (!watch) {
                    continue;
                }
                std::optional<std::uint64_t> passed;
                for (const auto& call : watch->recent()) {
                    if (call.args[1] == reinterpret_cast<std::uintptr_t>(menu->uiMovie.get())) {
                        passed = call.args[4] & 0xFF;
                    }
                }
                ctx.note(bars ? "bars true" : "bars false", passed ? std::format("InitMovieViewport got {}", *passed) : "InitMovieViewport wasn't called on the movie");
                if (passed != std::optional<std::uint64_t>(bars ? 1 : 0)) {
                    return Step::fail("the wide screen argument didn't reach InitMovieViewport");
                }
            }
            return Step::pass(ae ? "the movie loads, and InitMovieViewport gets the argument given" : "the movie loads");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/refs-results

        /**
         * Results the bindings hand back: a placed container's middle and rotation, its body's ID, the cell's root node, a
         * pistol's template mods put on an extra list of the probe's, and a settler's eye level.
         */
        Step resultsStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            if (ctx.step() == 0) {
                auto* settler = RE::TESForm::GetFormByID<RE::TESBoundObject>(SETTLER);
                return settler && keep(ctx, placed, re::placeContainerAt(ahead(250.0f, 90.0f))) && keep(ctx, placed, game::placeInWorld(*settler, ahead(350.0f, 0.0f), 0.0f))
                           ? Step::next()
                           : finish(ctx, placed, Step::fail("the container or the settler couldn't be placed"));
            }
            if (!placed.ready() || ++placed.frames < 30) {
                return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, placed, Step::fail("the container or the settler has no 3D"));
            }
            const auto box = placed.get(0);
            const auto& bounds = box->GetObjectReference()->boundData;
            const RE::NiPoint3 half{ (bounds.boundMin.x + bounds.boundMax.x) / 2.0f,
                (bounds.boundMin.y + bounds.boundMax.y) / 2.0f,
                (bounds.boundMin.z + bounds.boundMax.z) / 2.0f };
            RE::NiPoint3 middle;
            auto* givenMiddle = &box->GetObjectCenter(middle);
            RE::NiMatrix3 rotation;
            auto* givenRotation = &box->GetOrientation(rotation);
            const auto wanted = box->data.location + half;
            ctx.note("container's middle", std::format("{:.1f} from the middle of its bounds", middle.GetDistance(wanted)));
            if (givenMiddle != &middle || !isNear(middle, wanted, 2.0f)) {
                return finish(ctx, placed, Step::fail("GetObjectCenter isn't the middle of the bounds, or doesn't return its argument"));
            }
            if (givenRotation != &rotation) {
                return finish(ctx, placed, Step::fail("GetOrientation doesn't return its argument"));
            }

            auto* cell = RE::PlayerCharacter::GetSingleton()->parentCell;
            auto* root = cell->Load3D();
            ctx.note("cell's 3D", classOf(root));
            if (!root || root != cell->Get3D()) {
                return finish(ctx, placed, Step::fail("Load3D of the loaded cell doesn't give its root node"));
            }

            auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);
            RE::BSTSmartPointer<RE::ExtraDataList> extra{ new RE::ExtraDataList() };
            const bool first = pistol && RE::BGSMod::Template::Items::CreateInstanceDataForObjectAndExtra(*pistol, *extra, nullptr, true);
            const bool mods = extra->HasType(RE::EXTRA_DATA_TYPE::kObjectInstance);
            const bool second = pistol && RE::BGSMod::Template::Items::CreateInstanceDataForObjectAndExtra(*pistol, *extra, nullptr, true);
            ctx.note("template mods", std::format("{}, on the list {}, again {}", first, mods, second));
            if (!first || !mods || second) {
                return finish(ctx, placed, Step::fail("CreateInstanceDataForObjectAndExtra isn't true for the mods it adds and false for a list that has some"));
            }

            auto* settler = placed.get(1)->As<RE::Actor>();
            const float level = settler->CalculateCachedEyeLevel();
            ctx.note("eye level", std::format("{:.2f}, GetEyeLevel {:.2f}", level, settler->GetEyeLevel()));
            if (level < 10.0f || !common::fEqual(level, settler->GetEyeLevel())) {
                return finish(ctx, placed, Step::fail("CalculateCachedEyeLevel doesn't return the level GetEyeLevel reads"));
            }
            return finish(ctx, placed, Step::pass("each result is what the reference, the cell or the list holds"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/refs-disable

        struct Disabling
        {
            Placed placed;
            std::uint32_t since = 0;
            bool actorAtOnce = false;
        };

        /**
         * TESObjectREFR::Disable on a container and on a settler of the probe's: the container is disabled when the call
         * returns, the settler only on a later frame, as Actor's override queues it.
         */
        Step disableStep(Context& ctx)
        {
            auto& state = ctx.state<Disabling>();
            auto& placed = state.placed;
            if (ctx.step() == 0) {
                auto* settler = RE::TESForm::GetFormByID<RE::TESBoundObject>(SETTLER);
                return settler && keep(ctx, placed, re::placeContainerAt(ahead(250.0f, 90.0f))) && keep(ctx, placed, game::placeInWorld(*settler, ahead(350.0f, 0.0f), 0.0f))
                           ? Step::next()
                           : finish(ctx, placed, Step::fail("the container or the settler couldn't be placed"));
            }
            if (!state.since) {
                if (!placed.ready() || ++placed.frames < 30) {
                    return ctx.step() < PLACING_FRAMES ? Step::next() : finish(ctx, placed, Step::fail("the container or the settler has no 3D"));
                }
                const auto box = placed.get(0);
                const auto settler = placed.get(1);
                box->Disable();
                settler->Disable();
                state.actorAtOnce = settler->IsDisabled();
                state.since = ctx.step();
                ctx.note("right after the call", std::format("container disabled {}, settler disabled {}", box->IsDisabled(), state.actorAtOnce));
                return box->IsDisabled() ? Step::next() : finish(ctx, placed, Step::fail("the container isn't disabled when the call returns"));
            }
            const auto settler = placed.get(1);
            const auto frames = ctx.step() - state.since;
            if (settler && !settler->IsDisabled() && frames < 120) {
                return Step::next();
            }
            ctx.note("settler disabled after", std::format("{} frames", frames));
            if (!settler || !settler->IsDisabled()) {
                return finish(ctx, placed, Step::fail("the settler is never disabled"));
            }
            return finish(ctx,
                placed,
                state.actorAtOnce ? Step::fail("the settler is disabled when the call returns") : Step::pass("the container at once, the settler on a later frame"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R20/scene-grass-trees

        /**
         * An INI setting's value, a bool as 0 or 1; NaN without the setting.
         */
        float iniValue(const char* a_name)
        {
            const auto* setting = RE::GetINISetting(a_name);
            if (!setting) {
                return std::numeric_limits<float>::quiet_NaN();
            }
            return setting->GetType() == RE::Setting::SETTING_TYPE::kBinary ? (setting->GetBinary() ? 1.0f : 0.0f) : setting->GetFloat();
        }

        struct Trees
        {
            bool before = false;
            // How often the console's toggle was queued, and the step of the last one
            int toggles = 0;
            std::uint32_t since = 0;
        };

        /**
         * The grass and tree managers' singletons: the grass node is a NiNode, SetEnabled follows the INI's grass settings,
         * and the console's own ToggleTrees, which runs on a later frame, flips treesEnabled, as SetTreesEnabled does. Each
         * is put back.
         */
        Step grassTreesStep(Context& ctx)
        {
            auto& state = ctx.state<Trees>();
            auto* grass = RE::BGSGrassManager::GetSingleton();
            auto* trees = RE::BSTreeManager::GetSingleton();
            if (!grass || !trees) {
                return Step::fail("a manager's singleton is null");
            }
            if (state.toggles) {
                const bool wanted = state.toggles == 1 ? !state.before : state.before;
                if (trees->treesEnabled != wanted) {
                    if (ctx.step() - state.since < 60) {
                        return Step::next();
                    }
                    trees->SetTreesEnabled(state.before);
                    return Step::fail("the console's ToggleTrees doesn't flip treesEnabled");
                }
                ctx.note(state.toggles == 1 ? "ToggleTrees" : "ToggleTrees again", std::format("{} after {} frames", trees->treesEnabled, ctx.step() - state.since));
                if (state.toggles == 2) {
                    return Step::pass("the node is a NiNode, and both managers' switches do what the console's do");
                }
                state.toggles = 2;
                state.since = ctx.step();
                RE::Console::ExecuteCommand("ToggleTrees");
                return Step::next();
            }
            auto* node = grass->grassNode.get();
            ctx.note("grass node", std::format("{} \"{}\", culled {}", classOf(node), node && node->name.c_str() ? node->name.c_str() : "", node && node->GetAppCulled()));
            if (classOf(node) != "NiNode") {
                return Step::fail("the grass node isn't a NiNode");
            }

            const bool grassBefore = grass->enabled;
            const bool allowed = iniValue("bDrawShaderGrass:Grass") > 0.5f && iniValue("fGrassStartFadeDistance:Grass") >= iniValue("fGrassMinStartFadeDistance:Grass") + 0.5f;
            grass->SetEnabled(false);
            const bool off = !grass->enabled;
            grass->SetEnabled(true);
            const bool on = grass->enabled;
            grass->SetEnabled(grassBefore);
            ctx.note("grass enabled", std::format("{} at first, off {}, on {}, the INI allows it {}, put back {}", grassBefore, off, on, allowed, grass->enabled));
            if (!off || on != allowed || grass->enabled != grassBefore) {
                return Step::fail("SetEnabled doesn't set enabled as the INI's grass settings allow");
            }

            state.before = trees->treesEnabled;
            trees->SetTreesEnabled(!state.before);
            const bool set = trees->treesEnabled;
            trees->SetTreesEnabled(state.before);
            ctx.note("trees enabled", std::format("{} at first, SetTreesEnabled(!) {}, put back {}", state.before, set, trees->treesEnabled));
            if (set == state.before || trees->treesEnabled != state.before) {
                return Step::fail("SetTreesEnabled doesn't set treesEnabled");
            }
            state.toggles = 1;
            state.since = ctx.step();
            RE::Console::ExecuteCommand("ToggleTrees");
            return Step::next();
        }
    }

    REBENCH_PROBE("R20", "scene-parent-fade", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSFadeNode::FindParentFadeNode over the cell's 3D against the parent chain; the second pointer 1.10.984 and later write null through",
        },
        parentFadeStep);

    REBENCH_PROBE("R20", "combat-projectile-los", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "CombatUtilities::CalculateProjectileLOS gives the 3D of a container placed in the ray, as a ray and as a sphere, and null short of it",
        },
        projectileLosStep);

    REBENCH_PROBE("R20", "framework-movement-safe", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the framework's isMovementSafe against castRay: at a container placed in the way, and all around the player",
        },
        movementSafeStep);

    REBENCH_PROBE("R20", "ui-load-movie", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSScaleformManager::LoadMovie loads the cursor menu's movie; on 1.11.240 its wide screen argument reaches InitMovieViewport",
        },
        loadMovieStep);

    REBENCH_PROBE("R20", "refs-results", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the results of GetObjectCenter, GetOrientation, TESObjectCELL::Load3D, CreateInstanceDataForObjectAndExtra and CalculateCachedEyeLevel",
        },
        resultsStep);

    REBENCH_PROBE("R20", "refs-disable", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "TESObjectREFR::Disable takes effect at once on a container and on a later frame on an actor",
        },
        disableStep);

    REBENCH_PROBE("R20", "scene-grass-trees", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "BGSGrassManager and BSTreeManager: the grass node by RTTI, SetEnabled against the INI, treesEnabled by the console's ToggleTrees; each put back",
        },
        grassTreesStep);
}
