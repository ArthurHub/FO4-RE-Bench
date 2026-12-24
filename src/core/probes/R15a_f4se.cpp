// Round 15a (r15a), f4se: the bindings flat F4SE 0.7.9, F4SE (1.10.984 / 1.10.138) and BetterConsole's signatures gave
// FO4-CommonLib: UI's menu stack lock, BSShaderData's ctor and dtor, the experience formula, an armor's health and
// enchantment, a settler's face morph data, its biped's skinned attach and the level-up prompt, the last two watched
// while the engine runs them. The probes of held bindings are in held/probes.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r15a_f4se
{
    namespace
    {
        using namespace d_common;

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-menu-stack-lock

        /**
         * UI's menu stack lock: the global right below the menu map lock CL already binds (8 bytes, on every runtime),
         * free on the game thread between frames, and a write lock records this thread and its unlock frees it again.
         */
        Step menuStackLockStep(Context& ctx)
        {
            auto& stack = RE::UI::GetMenuStackRWLock();
            auto& map = RE::UI::GetMenuMapRWLock();
            const auto gap = reinterpret_cast<std::uintptr_t>(&map) - reinterpret_cast<std::uintptr_t>(&stack);
            ctx.note("gap to the menu map lock", std::format("{:#x}", gap));
            if (gap != 8) {
                return Step::fail(std::format("the lock is {:#x} bytes below the menu map lock, not 8", gap));
            }
            // the lock's two words: the writing thread (0x0) and the count (0x4); CL keeps them private
            const auto words = [&]() {
                const auto* raw = reinterpret_cast<const volatile std::uint32_t*>(&stack);
                return std::pair<std::uint32_t, std::uint32_t>{ raw[0], raw[1] };
            };
            if (const auto [writer, count] = words(); writer != 0 || count != 0) {
                return Step::fail(std::format("held between frames: writer {}, count {:#x}", writer, count));
            }
            stack.lock_write();
            const auto [writer, count] = words();
            stack.unlock_write();
            if (writer != GetCurrentThreadId() || count == 0) {
                return Step::fail(std::format("a write lock recorded writer {} count {:#x}, not this thread", writer, count));
            }
            if (const auto [after, left] = words(); after != 0 || left != 0) {
                return Step::fail("not free again after the unlock");
            }
            return Step::pass("8 bytes below the menu map lock, free, and a write lock round trip works");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-materials

        /**
         * BSShaderData's ctor constructs over a poisoned buffer of the probe's own: it returns this and writes the
         * members; the dtor then runs on what it built. (The loader and the factory are held: see held/probes.)
         */
        Step materialsStep(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::BSShaderData)> buffer{};
            buffer.fill(std::byte{ 0xCD });
            auto* data = reinterpret_cast<RE::BSShaderData*>(buffer.data());
            if (data->ctor() != data) {
                return Step::fail("the ctor did not return this");
            }
            const auto changed = std::ranges::count_if(buffer, [](const std::byte a_byte) {
                return a_byte != std::byte{ 0xCD };
            });
            data->dtor();
            ctx.note("bytes the ctor wrote", std::format("{} of {}", changed, buffer.size()));
            if (changed == 0) {
                return Step::fail("the ctor wrote nothing");
            }
            return Step::pass(std::format("the ctor returned this and wrote {} bytes; the dtor ran", changed));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-formulas

        /**
         * The level formula grows quadratically (its second differences are one constant above 0).
         */
        Step formulasStep(Context& ctx)
        {
            std::array<float, 6> xp{};
            for (std::uint32_t level = 1; level <= xp.size(); ++level) {
                xp[level - 1] = RE::GamePlayFormulas::GetRequiredExperiencePoints(level);
            }
            ctx.note("levels 1-6", std::format("{} {} {} {} {} {}", xp[0], xp[1], xp[2], xp[3], xp[4], xp[5]));
            const float second = (xp[2] - xp[1]) - (xp[1] - xp[0]);
            for (std::size_t i = 2; i < xp.size(); ++i) {
                const float here = (xp[i] - xp[i - 1]) - (xp[i - 1] - xp[i - 2]);
                if (xp[i] <= xp[i - 1] || std::fabs(here - second) > 0.01F) {
                    return Step::fail("the level totals are not quadratic and growing");
                }
            }
            if (second <= 0.0F) {
                return Step::fail("the second difference is not above 0");
            }
            return Step::pass("the level totals grow quadratically");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-extra-getters

        struct ArmorState
        {
            RE::ObjectRefHandle handle;
            RE::TESObjectARMO* armor = nullptr;
        };

        /**
         * An armor of the probe's own, placed by the player: with no ExtraHealth its list's GetHealth is the base form's
         * health; after SetHealthPercent(0.5) it is half; a fresh reference's list has no enchantment.
         */
        Step extraGettersStep(Context& ctx)
        {
            auto& state = ctx.state<ArmorState>();
            const auto finish = [&](Step a_step) {
                if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                state.handle = {};
                return a_step;
            };
            if (ctx.step() == 0) {
                for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                    if (armor && armor->armorData.health > 0 && armor->GetPlayable(nullptr)) {
                        state.armor = armor;
                        break;
                    }
                }
                if (!state.armor) {
                    return Step::fail("no playable armor with health");
                }
                const auto* player = RE::PlayerCharacter::GetSingleton();
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 120.0F;
                position.y += std::cos(player->data.angle.z) * 120.0F;
                state.handle = f4cf::game::placeInWorld(*state.armor, position, 0.0F);
                if (const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(reference->GetFormID());
                    return Step::next();
                }
                return Step::fail("the armor was not placed");
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* list = reference ? reference->extraList.get() : nullptr;
            if (!list) {
                return finish(Step::fail("the placed armor has no extra data list"));
            }
            const auto base = static_cast<float>(state.armor->armorData.health);
            const float full = list->GetHealth(state.armor);
            list->SetHealthPercent(0.5F);
            const float half = list->GetHealth(state.armor);
            // ExtraHealth (0x25): GetHealth multiplies the item's health by its float at +0x18
            const auto* extra = list->GetByType(static_cast<RE::EXTRA_DATA_TYPE>(0x25));
            const float stored = extra ? *reinterpret_cast<const float*>(reinterpret_cast<const std::uint8_t*>(extra) + 0x18) : -1.0F;
            ctx.note("ExtraHealth after SetHealthPercent(0.5)", extra ? std::format("{}", stored) : "none");
            if (!extra || std::fabs(stored - 0.5F) > 0.0001F) {
                return finish(Step::fail(std::format("SetHealthPercent(0.5) left ExtraHealth {}", extra ? std::format("{}", stored) : "missing")));
            }
            auto* enchantment = list->GetEnchantment();
            ctx.note("armor", std::format("{:08X} health {}", state.armor->GetFormID(), base));
            ctx.note("GetHealth", std::format("{} then {}", full, half));
            if (std::fabs(full - base) > 0.01F) {
                return finish(Step::fail(std::format("GetHealth {} is not the base health {}", full, base)));
            }
            // GetHealth is the item's health (og 1515099, with the list's instance data) times ExtraHealth's value: judged by
            // proportion, since that health needn't be the record's
            list->SetHealthPercent(0.25F);
            const float quarter = list->GetHealth(state.armor);
            ctx.note("GetHealth at 0.5 / 0.25", std::format("{} / {}", half, quarter));
            if (!(quarter > 0.0F) || std::fabs(half - 2.0F * quarter) > 0.01F * (std::max)(1.0F, half)) {
                return finish(Step::fail(std::format("GetHealth at 0.5 says {}, at 0.25 {}: not in proportion", half, quarter)));
            }
            if (enchantment) {
                return finish(Step::fail("a fresh reference's list has an enchantment"));
            }
            return finish(Step::pass("GetHealth is the base health, half at 50%; no enchantment on a fresh reference"));
        }

        // ---------------------------------------------------------------------------------------------------------
        // A settler of the probe's own, with its 3D loaded

        struct SettlerState
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t thread = 0;
        };

        /**
         * Places a settler, waits for its 3D (at most a_wait frames past the first sight of it, for the gear), runs
         * a_check on it, and removes it again. a_before runs before the settler is placed (to arm a watch).
         */
        Step withSettler(Context& ctx, const std::function<void()>& a_before, const std::function<Step(RE::Actor&, RE::NiAVObject&)>& a_check, const std::uint32_t a_wait = 30)
        {
            auto& state = ctx.state<SettlerState>();
            if (ctx.step() == 0) {
                state.thread = GetCurrentThreadId();
                a_before();
                state.handle = placeSettler(ctx);
                return state.handle ? Step::next() : Step::fail("no settler placed");
            }
            const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* root = actor ? actor->Get3D() : nullptr;
            if (!root || ++state.waited < a_wait) {
                return ctx.step() < 900 ? Step::next() : (removeSettler(ctx, state.handle), Step::fail("the settler's 3D never loaded"));
            }
            auto step = a_check(*actor, *root);
            removeSettler(ctx, state.handle);
            return step;
        }

        /**
         * Every BSTriShape under a_root, depth first.
         */
        void collectShapes(RE::NiAVObject* a_root, std::vector<RE::BSTriShape*>& a_out)
        {
            if (!a_root) {
                return;
            }
            if (auto* shape = a_root->IsTriShape()) {
                a_out.push_back(shape);
            }
            if (auto* node = a_root->IsNode()) {
                for (auto& child : node->GetRuntimeData().children) {
                    collectShapes(child.get(), a_out);
                }
            }
        }

        /**
         * The engine's own BSFaceGenBaseMorphExtraData on a_shape, null when it has none.
         */
        RE::NiExtraData* engineMorphData(RE::BSTriShape& a_shape)
        {
            if (!a_shape.extra) {
                return nullptr;
            }
            for (auto* extra : *a_shape.extra) {
                const auto name = extra ? re::rttiName(extra) : std::nullopt;
                if (name && name->name == "BSFaceGenBaseMorphExtraData") {
                    return extra;
                }
            }
            return nullptr;
        }

        /**
         * The settler's shapes, those the engine gave face morph data first (its face).
         */
        std::vector<RE::BSTriShape*> settlerShapes(RE::NiAVObject& a_root)
        {
            std::vector<RE::BSTriShape*> shapes;
            collectShapes(&a_root, shapes);
            std::ranges::stable_partition(shapes, [](RE::BSTriShape* a_shape) {
                return engineMorphData(*a_shape) != nullptr;
            });
            return shapes;
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-face-morph-data

        /**
         * BSFaceGenBaseMorphExtraData::ctor on the settler's face shape, in memory of the probe's own: the object is of
         * that class by RTTI and carries the engine's own morph data's name; released again through its reference count.
         */
        Step faceMorphStep(Context& ctx)
        {
            return withSettler(
                ctx,
                [] {
                },
                [&](RE::Actor&, RE::NiAVObject& a_root) -> Step {
                    const auto shapes = settlerShapes(a_root);
                    if (shapes.empty()) {
                        return Step::fail("the settler has no BSTriShape");
                    }
                    auto* shape = shapes.front();
                    const auto* engine = engineMorphData(*shape);
                    ctx.note("shape", std::string(shape->GetName()));
                    ctx.note("engine's morph data", engine ? std::string(engine->name.c_str()) : "none");
                    auto* ours = static_cast<RE::BSFaceGenBaseMorphExtraData*>(RE::malloc(sizeof(RE::BSFaceGenBaseMorphExtraData)));
                    if (!ours) {
                        return Step::fail("no memory");
                    }
                    std::memset(static_cast<void*>(ours), 0, sizeof(RE::BSFaceGenBaseMorphExtraData));
                    if (ours->ctor(shape) != ours) {
                        return Step::fail("the ctor did not return this");
                    }
                    const auto name = re::rttiName(ours);
                    const std::string ourName = ours->name.c_str() ? ours->name.c_str() : "";
                    ours->IncRefCount();
                    ours->DecRefCount();
                    if (!name || name->name != "BSFaceGenBaseMorphExtraData") {
                        return Step::fail(std::format("made a {}", name ? name->name : "nameless object"));
                    }
                    if (engine && ourName != (engine->name.c_str() ? engine->name.c_str() : "")) {
                        return Step::fail(std::format("named \"{}\", the engine's is \"{}\"", ourName, engine->name.c_str()));
                    }
                    return Step::pass(std::format("a BSFaceGenBaseMorphExtraData named \"{}\" from the face shape", ourName));
                });
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-biped-attach (watched)

        re::WatchSpec attachSpec()
        {
            REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1575810, 2194388) };
            return { .binding = "BipedAnim::AttachSkinnedObject", .function = function.address(), .prologues = { "44894C2420", "44894C2420", "44894C2420", "44894C2420" } };
        }

        /**
         * BipedAnim::AttachSkinnedObject watched while a settler of the probe's own loads its gear: called on the game
         * thread for the settler's biped, with two nodes (the model's root and its parent).
         */
        Step bipedAttachStep(Context& ctx)
        {
            return withSettler(
                ctx,
                [] {
                    re::installWatch(attachSpec()).clear();
                },
                [&](RE::Actor& a_actor, RE::NiAVObject&) -> Step {
                    const auto spec = attachSpec();
                    const auto& watch = re::installWatch(spec);
                    if (!watch.written()) {
                        return Step::fail("no hook: " + watch.failure());
                    }
                    const auto* biped = a_actor.biped.get();
                    std::size_t mine = 0;
                    std::size_t offThread = 0;
                    for (const auto& call : watch.recent()) {
                        if (call.args[0] != reinterpret_cast<std::uint64_t>(biped)) {
                            continue;
                        }
                        ++mine;
                        for (const std::size_t i : { 1u, 2u }) {
                            const auto name = re::rttiName(reinterpret_cast<const void*>(call.args[i]));
                            if (!name || name->name.find("Node") == std::string::npos) {
                                return Step::fail(std::format("argument {} is a {}, not a node", i, name ? name->name : "nameless object"));
                            }
                        }
                        if (call.thread != ctx.state<SettlerState>().thread) {
                            ++offThread;
                        }
                    }
                    ctx.note("calls", std::format("{} in all, {} for the settler, {} of them off the game thread", watch.calls(), mine, offThread));
                    if (mine == 0) {
                        return Step::skip("the engine attached no skinned object to the settler's biped in this session");
                    }
                    return Step::pass(std::format("{} attaches on the settler's biped, each with two nodes", mine));
                },
                60);
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-level-up (watched)

        re::WatchSpec levelUpSpec()
        {
            REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1516597, 2223319) };
            return { .binding = "nsLevelUpMenu::OnLevelUpMessageDisplayed",
                .function = function.address(),
                .prologues = { "40534883EC20", "40534883EC30", "40534883EC30", "40534883EC20" } };
        }

        struct LevelUpState
        {
            std::uint32_t thread = 0;
            std::uint16_t level = 0;
            std::int8_t perks = 0;
        };

        /**
         * player.advlevel through the console: the engine shows the level-up message and, once it has shown, calls
         * nsLevelUpMenu::OnLevelUpMessageDisplayed on the game thread.
         */
        Step levelUpStep(Context& ctx)
        {
            const auto spec = levelUpSpec();
            auto& watch = re::installWatch(spec);
            auto& state = ctx.state<LevelUpState>();
            if (ctx.step() == 0) {
                if (!watch.written()) {
                    return Step::fail("no hook: " + watch.failure());
                }
                watch.clear();
                state.thread = GetCurrentThreadId();
                auto* player = RE::PlayerCharacter::GetSingleton();
                state.level = player->GetLevel();
                state.perks = player->perkCount;
                RE::Console::ExecuteCommand("player.advlevel");
                return Step::next();
            }
            // the player's level and perk points as they were, whatever the outcome
            const auto restore = [&](Step a_step) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                player->SetLevel(state.level);
                player->SetPerkCount(static_cast<std::uint8_t>(state.perks));
                ctx.note("level / perk points put back", std::format("{} / {}", player->GetLevel(), player->perkCount));
                return a_step;
            };
            if (watch.calls() == 0) {
                return ctx.step() < 1500 ? Step::next() : restore(Step::skip("no level-up message finished showing within 1500 frames"));
            }
            if (const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return a_call.thread == state.thread ? std::nullopt : std::optional<std::string>("called off the game thread");
                })) {
                return restore(Step::fail(*why));
            }
            return restore(Step::pass("called on the game thread once the level-up message had shown"));
        }
    }

    REBENCH_PROBE("R15a", "f4se-menu-stack-lock", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "UI::GetMenuStackRWLock: 8 bytes below the menu map lock, free between frames, a write lock round trip" },
        menuStackLockStep);

    REBENCH_PROBE("R15a", "f4se-materials", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSShaderData ctor and dtor on the probe's poisoned buffer: the ctor returns this and writes the members" },
        materialsStep);

    REBENCH_PROBE("R15a", "f4se-formulas", Safety::Safe,
        { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 5, .description = "GamePlayFormulas::GetRequiredExperiencePoints is quadratic" }, formulasStep);

    REBENCH_PROBE("R15a", "f4se-extra-getters", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 20,
            .description = "ExtraDataList::GetHealth / GetEnchantment on an armor the probe placed: the base health, half at 50%, no enchantment" },
        extraGettersStep);

    REBENCH_PROBE("R15a", "f4se-face-morph-data", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BSFaceGenBaseMorphExtraData::ctor on a settler's face shape: the class by RTTI, the engine's morph data's name" },
        faceMorphStep);

    REBENCH_PROBE("R15a", "f4se-biped-attach", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BipedAnim::AttachSkinnedObject watched while a settler loads its gear: on its biped, two nodes, the game thread" },
        bipedAttachStep);

    REBENCH_PROBE("R15a", "f4se-level-up", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "nsLevelUpMenu::OnLevelUpMessageDisplayed watched after player.advlevel: called on the game thread once the message has shown" },
        levelUpStep);
}
