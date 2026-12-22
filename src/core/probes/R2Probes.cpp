// Round 2 (R2) of the beyond-libxse slices: the next-ranked items mods hard-code, by area (core, files, misc, havok, vr).
// Each area keeps its helpers in its own namespace; VR-only probes are guarded.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <format>
#include <new>
#include <string>
#include <utility>
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"

// ---- area core
namespace re_bench::probe::r2_core
{
    namespace
    {
        constexpr std::uint32_t CAPS = 0xF;
        constexpr std::uint32_t DELETE_FRAMES = 60;

        /**
         * HUDMenu's movie, else that of another open menu: VR's HUDMenu has none. Notes which menu's it is.
         */
        RE::Scaleform::GFx::Movie* anyMovie(Context& ctx)
        {
            const auto ui = RE::UI::GetSingleton();
            if (ui->GetMenuOpen<RE::HUDMenu>()) {
                if (const auto hud = ui->GetMenu<RE::HUDMenu>(); hud && hud->uiMovie) {
                    ctx.note("movie of", "HUDMenu");
                    return hud->uiMovie.get();
                }
            }
            for (const auto& menu : ui->menuStack) {
                if (menu && menu->uiMovie) {
                    const auto name = re::rttiName(menu.get());
                    ctx.note("movie of", name ? name->name : "?");
                    return menu->uiMovie.get();
                }
            }
            return nullptr;
        }

        /**
         * The ints of the elements a visit passes, by index; an element of another type is -1.
         */
        struct Collect : RE::Scaleform::GFx::Value::ArrayVisitor
        {
            std::vector<std::pair<std::uint32_t, std::int32_t>> seen;

            void Visit(std::uint32_t a_idx, const RE::Scaleform::GFx::Value& a_val) override
            {
                seen.emplace_back(a_idx, a_val.IsInt() ? a_val.GetInt() : -1);
            }
        };

        std::optional<double> numberMember(const RE::Scaleform::GFx::Value& a_object, const char* a_name)
        {
            RE::Scaleform::GFx::Value value;
            if (!a_object.GetMember(a_name, &value) || !value.IsNumber()) {
                return std::nullopt;
            }
            return value.GetNumber();
        }

        /**
         * A display object's name property, empty when it has none.
         */
        std::string nameOf(const RE::Scaleform::GFx::Value& a_object)
        {
            RE::Scaleform::GFx::Value value;
            return a_object.GetMember("name", &value) && value.IsString() ? value.GetString() : "";
        }

        struct Placed
        {
            RE::ObjectRefHandle handle;
            std::uint32_t formID = 0;
        };

        /**
         * Places caps in front of the player, persistent or not, and owns the reference.
         */
        std::optional<Placed> placeCaps(Context& ctx, bool a_persistent, float a_side)
        {
            auto* caps = RE::TESForm::GetFormByID<RE::TESBoundObject>(CAPS);
            if (!caps) {
                return std::nullopt;
            }
            constexpr float DISTANCE = 150.0f;
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * DISTANCE + std::cos(player.data.angle.z) * a_side;
            position.y += std::cos(player.data.angle.z) * DISTANCE - std::sin(player.data.angle.z) * a_side;
            position.z += 60.0f;
            Placed placed;
            placed.handle = game::placeInWorld(*caps, position, 0.0f, a_persistent);
            const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return std::nullopt;
            }
            placed.formID = reference->GetFormID();
            ctx.ownRef(placed.formID);
            return placed;
        }

        void removePlaced(Context& ctx, Placed& a_placed)
        {
            if (const auto reference = a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_placed = {};
        }
    }

    // ObjectInterface's array calls on an array the probe makes: SetArraySize grows it with undefined elements (the
    // size read back by GetArraySize), VisitElements passes the elements asked for, PopBack takes the last one off
    REBENCH_PROBE("R2", "core-gfx-array", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a movie's own array: SetArraySize, VisitElements (all, and a range) and PopBack read back through GetArraySize and GetElement",
        },
        [](Context& ctx) -> Step {
            using Value = RE::Scaleform::GFx::Value;
            auto* movie = anyMovie(ctx);
            if (!movie) {
                return Step::fail("no open menu has a movie");
            }
            Value list;
            movie->CreateArray(&list);
            for (const std::int32_t i : { 10, 20, 30 }) {
                list.PushBack(Value(i));
            }
            if (!list.SetArraySize(5) || list.GetArraySize() != 5) {
                return Step::fail(std::format("SetArraySize(5): {} elements", list.GetArraySize()));
            }
            Value last;
            if (!list.GetElement(4, &last) || !last.IsUndefined()) {
                return Step::fail("the element SetArraySize added isn't undefined");
            }
            Collect all;
            list.VisitElements(&all);
            Collect range;
            list.VisitElements(&range, 1, 2);
            ctx.note("visited", std::format("{} of 5, then {} from 1", all.seen.size(), range.seen.size()));
            const std::vector<std::pair<std::uint32_t, std::int32_t>> wantAll{ { 0, 10 }, { 1, 20 }, { 2, 30 }, { 3, -1 }, { 4, -1 } };
            const std::vector<std::pair<std::uint32_t, std::int32_t>> wantRange{ { 1, 20 }, { 2, 30 } };
            if (all.seen != wantAll || range.seen != wantRange) {
                return Step::fail("VisitElements passed other elements");
            }
            if (!list.SetArraySize(3) || list.GetArraySize() != 3) {
                return Step::fail("SetArraySize(3) doesn't shrink it");
            }
            Value popped;
            if (!list.PopBack(&popped) || !popped.IsInt() || popped.GetInt() != 30 || list.GetArraySize() != 2) {
                return Step::fail("PopBack didn't take 30 off");
            }
            if (!list.PopBack() || !list.PopBack() || list.GetArraySize() != 0 || list.PopBack(&popped) || !popped.IsUndefined()) {
                return Step::fail("PopBack on the rest or on the empty array");
            }
            return Step::pass();
        });

    // CreateEmptyMovieClip adds a clip under the movie's root, its name read back as the clip's name property;
    // SetDisplayInfo moves it and fades it, read back as its x and alpha properties; the clip is removed again
    REBENCH_PROBE("R2", "core-gfx-clip", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "a clip CreateEmptyMovieClip makes under a menu's root: its name, and the x and alpha SetDisplayInfo sets, read as its properties; removed again",
        },
        [](Context& ctx) -> Step {
            using Value = RE::Scaleform::GFx::Value;
            auto* movie = anyMovie(ctx);
            Value root;
            if (!movie || !movie->GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return Step::fail("no open menu has a movie with a root");
            }
            Value clip;
            if (!root.CreateEmptyMovieClip(&clip, "REBenchClip") || !clip.IsDisplayObject()) {
                return Step::fail("CreateEmptyMovieClip gave no display object");
            }
            const auto name = nameOf(clip);
            RE::Scaleform::GFx::Value::DisplayInfo info;
            info.SetX(12.0);
            info.SetAlpha(50.0);
            const bool set = clip.SetDisplayInfo(info);
            const auto x = numberMember(clip, "x");
            const auto alpha = numberMember(clip, "alpha");
            root.Invoke("removeChild", nullptr, &clip, 1);
            ctx.note("clip", std::format("name {}, x {}, alpha {}", name, x.value_or(-1.0), alpha.value_or(-1.0)));
            if (name != "REBenchClip") {
                return Step::fail("the clip isn't named as asked");
            }
            if (!set || !x || !alpha || !common::fEqual(static_cast<float>(*x), 12.0f) || !common::fEqual(static_cast<float>(*alpha), 0.5f)) {
                return Step::fail("SetDisplayInfo didn't move and fade the clip");
            }
            return Step::pass();
        });

    // AttachMovie makes an instance of a class by its name under the movie's root, named as asked; removed again
    REBENCH_PROBE("R2", "core-gfx-attach", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "AttachMovie of flash.display.MovieClip under a menu's root gives a display object of that name; removed again",
        },
        [](Context& ctx) -> Step {
            using Value = RE::Scaleform::GFx::Value;
            auto* movie = anyMovie(ctx);
            Value root;
            if (!movie || !movie->GetVariable(&root, "root") || !root.IsDisplayObject()) {
                return Step::fail("no open menu has a movie with a root");
            }
            Value clip;
            if (!root.AttachMovie(&clip, "flash.display.MovieClip", "REBenchAttached") || !clip.IsDisplayObject()) {
                return Step::fail("AttachMovie gave no display object");
            }
            const auto name = nameOf(clip);
            root.Invoke("removeChild", nullptr, &clip, 1);
            ctx.note("clip", name);
            return name == "REBenchAttached" ? Step::pass() : Step::fail("the clip isn't named as asked");
        });

    // GameScript's workers on the player and caps the probe places: GetItemCount counts what the inventory list holds,
    // DetectionLOSToTarget for the player answers what PlayerCharacter::HasLOSToTarget answers, DeleteRefr takes the
    // non-persistent caps out of the form map and leaves the persistent ones
    REBENCH_PROBE("R2", "core-gamescript", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = DELETE_FRAMES + 30,
            .description =
                "GameScript::GetItemCount equals the player's inventory list; DetectionLOSToTarget equals HasLOSToTarget; DeleteRefr removes placed caps, not persistent ones",
        },
        [](Context& ctx) -> Step {
            struct State
            {
                Placed loose;
                Placed persistent;
                std::uint32_t waited = 0;
            };
            auto& state = ctx.state<State>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto finish = [&](Step outcome) {
                removePlaced(ctx, state.loose);
                removePlaced(ctx, state.persistent);
                return outcome;
            };

            if (ctx.step() == 0) {
                auto* vm = RE::GameVM::GetSingleton()->GetVM().get();
                const RE::TESBoundObject* item = nullptr;
                std::uint32_t listed = 0;
                for (const auto& entry : player.inventoryList->data) {
                    if (!item && entry.object && entry.GetCount() > 0) {
                        item = entry.object;
                    }
                    if (item && entry.object == item) {
                        listed += entry.GetCount();
                    }
                }
                if (!item) {
                    return Step::fail("the player carries nothing");
                }
                const auto counted = RE::GameScript::GetItemCount(&player, const_cast<RE::TESBoundObject*>(item), false, vm, 0);
                ctx.note("item count", std::format("{:08X}: {} counted, {} listed", item->GetFormID(), counted, listed));
                if (counted != listed) {
                    return Step::fail("GetItemCount differs from the inventory list");
                }

                auto loose = placeCaps(ctx, false, -40.0f);
                auto persistent = placeCaps(ctx, true, 40.0f);
                if (!loose || !persistent) {
                    return finish(Step::fail("the caps weren't placed"));
                }
                state.loose = *loose;
                state.persistent = *persistent;
                const auto target = state.persistent.handle.get();
                bool picked = false;
                bool pickedToo = false;
                const bool seen = RE::GameScript::DetectionLOSToTarget(&player, target.get(), picked);
                const bool seenToo = player.HasLOSToTarget(target.get(), pickedToo);
                bool nobody = true;
                const bool none = RE::GameScript::DetectionLOSToTarget(nullptr, target.get(), nobody);
                ctx.note("line of sight", std::format("{} (pick {}), HasLOSToTarget {} (pick {})", seen, picked, seenToo, pickedToo));
                if (seen != seenToo || picked != pickedToo || none || nobody) {
                    return finish(Step::fail("DetectionLOSToTarget differs from HasLOSToTarget, or answers for no actor"));
                }

                RE::GameScript::DeleteRefr(state.loose.handle.get().get());
                RE::GameScript::DeleteRefr(state.persistent.handle.get().get());
                return Step::next();
            }

            const bool looseGone = RE::TESForm::GetFormByID(state.loose.formID) == nullptr;
            if (!looseGone && ++state.waited < DELETE_FRAMES) {
                return Step::next();
            }
            ctx.note("deleted", std::format("after {} frames: loose {}, persistent still there {}", state.waited, looseGone, state.persistent.handle.get() != nullptr));
            if (!looseGone) {
                return finish(Step::fail("DeleteRefr left the non-persistent caps in the form map"));
            }
            if (!state.persistent.handle.get() || RE::TESForm::GetFormByID(state.persistent.formID) == nullptr) {
                return finish(Step::fail("DeleteRefr deleted the persistent caps"));
            }
            return finish(Step::pass());
        });
}

// ---- area files
namespace re_bench::probe::r2_files
{
    namespace
    {
        /**
         * The registry settings collection is the engine's object (its RTTI names it) and holds the settings the game
         * registered in it at startup; sBasePath is one of them on every runtime.
         */
        std::optional<std::string> checkRegSettings(Context& ctx)
        {
            const auto* collection = RE::RegSettingCollection::GetSingleton();
            if (!collection) {
                return "RegSettingCollection::GetSingleton() is null";
            }
            const auto rtti = re::rttiName(collection);
            if (!rtti || rtti->name != "RegSettingCollection") {
                return std::format("the singleton's class is {}", rtti ? rtti->name : "unknown");
            }
            std::uint32_t count = 0;
            bool basePath = false;
            for (const auto* setting : collection->settings) {
                if (!setting) {
                    continue;
                }
                ++count;
                basePath = basePath || setting->GetKey().starts_with("sBasePath");
            }
            ctx.note("reg settings", std::to_string(count));
            ctx.note("reg sBasePath", basePath ? "yes" : "no");
            return std::nullopt;
        }

        /**
         * GetFileForTempID gives null or one of the data handler's files: for the loaded files' first form IDs and the
         * player's. The files that own temporary IDs are noted.
         */
        std::optional<std::string> checkTempIDOwners(Context& ctx)
        {
            const auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return "no data handler";
            }
            const auto known = [&](const RE::TESFile* a_file) {
                return std::find(handler->files.begin(), handler->files.end(), a_file) != handler->files.end();
            };
            std::vector<RE::TESFormID> ids{ 0x14, 0x7, 0xFF000800 };
            std::string owners;
            for (const auto* file : handler->files) {
                if (!file) {
                    continue;
                }
                if (file->flags.all(RE::TESFile::RecordFlag::kTempIDOwner)) {
                    owners += std::string(owners.empty() ? "" : ", ") + file->filename;
                }
                if (file->IsActive() && !file->IsLight()) {
                    ids.push_back((static_cast<RE::TESFormID>(file->compileIndex) << 24) | 0x800);
                }
            }
            std::uint32_t found = 0;
            for (const auto id : ids) {
                const auto* file = RE::TESFile::GetFileForTempID(id);
                if (file && !known(file)) {
                    return std::format("GetFileForTempID({:08X}) is not a loaded file", id);
                }
                found += file ? 1 : 0;
            }
            ctx.note("temp ID owners", owners.empty() ? "none" : owners);
            ctx.note("owned IDs found", std::format("{} of {}", found, ids.size()));
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R2", "files-settings-owners", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "RegSettingCollection's singleton is the engine's (RTTI) with its settings; TESFile::GetFileForTempID gives null or a loaded file",
        },
        [](Context& ctx) -> Step {
            if (const auto error = checkRegSettings(ctx)) {
                return Step::fail(*error);
            }
            if (const auto error = checkTempIDOwners(ctx)) {
                return Step::fail(*error);
            }
            return Step::pass("the registry collection is the engine's; every owner GetFileForTempID gave is a loaded file");
        });
}

// ---- area misc
namespace re_bench::probe::r2_misc
{
    namespace
    {
        template <class T>
        RE::Scaleform::Ptr<T> openMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<T>() ? ui->GetMenu<T>() : nullptr;
        }

        /**
         * A display object's Flash "alpha" property (0 to 1), read through the movie, not through DisplayInfo.
         */
        std::optional<double> flashAlpha(RE::BSGFxObject& a_object)
        {
            RE::Scaleform::GFx::Value alpha;
            if (!a_object.GetMember("alpha", &alpha) || !alpha.IsNumber()) {
                return std::nullopt;
            }
            return alpha.GetNumber();
        }

        bool sameColor(const RE::NiColor& a_left, const RE::NiColorA& a_right)
        {
            return common::fEqual(a_left.r, a_right.r) && common::fEqual(a_left.g, a_right.g) && common::fEqual(a_left.b, a_right.b);
        }

        /**
         * The pause menu's main panel: its alpha through BSGFxDisplayObjectScopedUpdate against the Flash property, its
         * warning color against what CreateAndSetFiltersToHUD stored, its background color against EnableShadedBackground's.
         * Everything it changes it puts back.
         */
        Step checkScaleform(Context& ctx)
        {
            const auto menu = openMenu<RE::PauseMenu>();
            if (!menu) {
                return Step::fail("PauseMenu isn't open");
            }
            auto* panel = menu->GetMember(&RE::StartMenuBase::mainPanel).get();
            const auto rtti = re::rttiName(panel);
            if (!rtti || !rtti->name.contains("BSGFxShaderFXTarget")) {
                return Step::fail("mainPanel isn't a BSGFxShaderFXTarget");
            }

            // the scoped update: SetAlpha in DisplayInfo's 0 to 100 (the Flash property's 0 to 1), written back when it goes
            const auto before = flashAlpha(*panel);
            if (!before) {
                return Step::fail("mainPanel has no alpha");
            }
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                if (update.target != panel) {
                    return Step::fail("the scoped update's target isn't the panel");
                }
                update.SetAlpha(25.0f);
            }
            const auto changed = flashAlpha(*panel);
            {
                RE::BSGFxDisplayObjectScopedUpdate update(*panel);
                update.SetAlpha(static_cast<float>(*before * 100.0));
            }
            const auto restored = flashAlpha(*panel);
            ctx.note("alpha", std::format("{:.3f}, set 25: {:.3f}, back: {:.3f}", *before, changed.value_or(-1.0), restored.value_or(-1.0)));
            if (!changed || std::abs(*changed - 0.25) > 0.01) {
                return Step::fail("SetAlpha(25) didn't reach the Flash object when the update ended");
            }
            if (!restored || std::abs(*restored - *before) > 0.01) {
                return Step::fail("the second update didn't put the alpha back");
            }

            // the colors, saved and put back
            const auto savedFX = panel->shaderFX;
            const auto savedColorType = panel->HUDColorType.get();
            const auto savedBackgroundType = panel->backgroundColorType.get();
            panel->CreateAndSetFiltersToHUD(RE::HUDColorTypes::kWarningColor);
            const auto warning = panel->GetColorMultipliersFromType();
            const auto stored = panel->shaderFX.colorMultipliers;
            panel->EnableShadedBackground(RE::HUDColorTypes::kMenuNoColorBackground);
            const auto background = panel->shaderFX.backgroundColor;
            panel->shaderFX.backgroundColor = { 0.0f, 0.0f, 0.0f, 0.0f };
            panel->ApplyBackgroundColorFromType();
            const auto applied = panel->shaderFX.backgroundColor;
            panel->CreateAndSetFiltersToHUD(savedColorType);
            panel->shaderFX = savedFX;
            panel->HUDColorType = savedColorType;
            panel->backgroundColorType = savedBackgroundType;

            ctx.note("warning color", std::format("{:.3f} {:.3f} {:.3f}, stored {:.3f} {:.3f} {:.3f}", warning.r, warning.g, warning.b, stored.r, stored.g, stored.b));
            ctx.note("background", std::format("{:.3f} {:.3f} {:.3f}, applied {:.3f} {:.3f} {:.3f}", background.r, background.g, background.b, applied.r, applied.g, applied.b));
            if (!sameColor(warning, stored)) {
                return Step::fail("GetColorMultipliersFromType isn't the color CreateAndSetFiltersToHUD stored");
            }
            if (common::fEqual(warning.r + warning.g + warning.b, 0.0f)) {
                return Step::fail("the warning color is black");
            }
            if (!sameColor(RE::NiColor{ background.r, background.g, background.b }, applied)) {
                return Step::fail("ApplyBackgroundColorFromType didn't set the color EnableShadedBackground did");
            }
            return Step::pass();
        }

        constexpr std::uint32_t fourCC(const char (&a_code)[5])
        {
            return static_cast<std::uint32_t>(a_code[0]) | (static_cast<std::uint32_t>(a_code[1]) << 8) | (static_cast<std::uint32_t>(a_code[2]) << 16) |
                   (static_cast<std::uint32_t>(a_code[3]) << 24);
        }
    }

    REBENCH_PROBE("R2", "misc-settings", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = {},
            .frameBudget = 2,
            .description = "the splash, impulse and water settings the mods read by address are found by name with their type, and "
                           "BGSPickPocketEvent's index is the one the story event manager registered for PICK",
        },
        [](Context& ctx) -> Step {
            using Type = RE::Setting::SETTING_TYPE;
            auto* games = RE::GameSettingCollection::GetSingleton();
            if (!games) {
                return Step::fail("no game settings");
            }
            for (const auto name : { "fSplashSoundHeavy", "fSplashSoundMedium", "fSplashSoundLight", "fSplashScale1", "fSplashScale2", "fSplashScale3", "fGameplayImpulseScale" }) {
                auto* setting = games->GetSetting(name);
                if (!setting || setting->GetType() != Type::kFloat) {
                    return Step::fail(std::format("{} isn't a float game setting", name));
                }
                ctx.note(name, std::format("{}", setting->GetFloat()));
            }
            for (const auto name : { "bUseWater:Water", "bUseWaterDisplacements:Water", "bUseBulletWaterDisplacements:Water" }) {
                auto* setting = RE::GetINISetting(name);
                if (!setting || setting->GetType() != Type::kBinary) {
                    return Step::fail(std::format("{} isn't a bool INI setting", name));
                }
                ctx.note(name, setting->GetBinary() ? "on" : "off");
            }

            auto* stories = RE::BGSStoryEventManager::GetSingleton();
            if (!stories) {
                return Step::fail("no story event manager");
            }
            const auto registered = stories->registeredEventIDMap.find(fourCC("PICK"));
            if (registered == stories->registeredEventIDMap.end()) {
                return Step::fail("PICK isn't registered");
            }
            const auto index = RE::BGSPickPocketEvent::EVENT_INDEX();
            ctx.note("PICK", std::format("index {}, registered {}", index, registered->second));
            return index == registered->second ? Step::pass() : Step::fail("BGSPickPocketEvent::EVENT_INDEX isn't PICK's index");
        });

    REBENCH_PROBE("R2", "misc-conditions", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = {},
            .frameBudget = 2,
            .description = "ConditionCheckParams::InitFromForm with a quest makes it the scope quest, and leaves the refs alone",
        },
        [](Context& ctx) -> Step {
            auto& quests = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>();
            if (quests.empty()) {
                return Step::fail("no quests");
            }
            auto* quest = quests[0];
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::ConditionCheckParams params{ .actionRef = player, .targetRef = player };
            params.InitFromForm(quest);
            ctx.note("quest", std::format("{:08X}", quest->GetFormID()));
            if (params.scopeQuest != quest) {
                return Step::fail("scopeQuest isn't the quest");
            }
            return params.actionRef == player && params.targetRef == player ? Step::pass() : Step::fail("InitFromForm changed the refs");
        });

    REBENCH_PROBE("R2", "misc-scaleform", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "opens PauseMenu and closes it: a scoped update's SetAlpha reaches the main panel's Flash alpha, "
                           "GetColorMultipliersFromType is what CreateAndSetFiltersToHUD stores, ApplyBackgroundColorFromType what "
                           "EnableShadedBackground sets",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = checkScaleform });
        });

    REBENCH_PROBE("R2", "misc-anim-lookup", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "the player race's behavior project has animation files, its root behavior is the first, an unknown "
                           "sub-graph gives the shared empty list, and the race's root behavior name goes through the remapping",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* race = player ? player->GetVisualsRace() : nullptr;
            if (!race) {
                return Step::fail("the player has no race");
            }
            const auto& project = race->behaviorGraphProjectName[0];
            const auto* files = RE::AnimationFileLookupSingleton::GetBehaviorProjectFilenames(project);
            if (!files) {
                return Step::fail("GetBehaviorProjectFilenames gave null");
            }
            ctx.note("project", std::format("{}: {} files", project.c_str(), files->size()));
            if (files->empty()) {
                return Step::fail("the player's behavior project has no files");
            }
            RE::BSFixedString root;
            if (!RE::AnimationFileLookupSingleton::GetProjectRootBehavior(project, root) || root != (*files)[0]) {
                return Step::fail("GetProjectRootBehavior isn't the project's first file");
            }
            ctx.note("root behavior", std::format("{} (the race's: {})", root.c_str(), race->rootBehaviorGraphName[0].c_str()));

            const RE::SubgraphIdentifier unknownA{ 0x5EEDF00D0001ull };
            const RE::SubgraphIdentifier unknownB{ 0x5EEDF00D0002ull };
            const auto* emptyA = RE::AnimationFileLookupSingleton::GetSubgraphFilenames(unknownA);
            const auto* emptyB = RE::AnimationFileLookupSingleton::GetSubgraphFilenames(unknownB);
            if (!emptyA || emptyA != emptyB || !emptyA->empty()) {
                return Step::fail("unknown sub-graphs don't give the one empty list");
            }

            RE::BSFixedString name = race->rootBehaviorGraphName[0];
            const auto remapped = RE::BehaviorNameRemappingSingleton::GetRemappedBehaviorName(name);
            ctx.note("remapped", std::format("{}: {}", remapped, name.c_str()));
            return Step::pass();
        });

    REBENCH_PROBE("R2", "misc-water", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "the water system exists in the world and AddRipple at the player takes the call (a ripple if there is water)",
        },
        [](Context& ctx) -> Step {
            auto* water = RE::TESWaterSystem::GetSingleton();
            if (!water) {
                return Step::fail("no water system");
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            water->AddRipple(player->data.location, 1.0f);
            const auto* setting = RE::GetINISetting("bUseBulletWaterDisplacements:Water");
            ctx.note("ripples", setting && setting->GetBinary() ? "on" : "off (AddRipple returns at once)");
            return Step::pass();
        });
}

// ---- area havok
namespace re_bench::probe::r2_havok
{
    namespace
    {
        constexpr std::uint32_t LISTEN_FRAMES = 60;

        std::string className(const void* a_object)
        {
            const auto rtti = re::rttiName(a_object);
            return rtti ? rtti->name : "no object";
        }

        bool isNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        bool isNear(const RE::hkVector4f& a_left, const RE::hkVector4f& a_right, const float a_tolerance)
        {
            return isNear(a_left.x, a_right.x, a_tolerance) && isNear(a_left.y, a_right.y, a_tolerance) && isNear(a_left.z, a_right.z, a_tolerance);
        }

        std::string text(const RE::hkVector4f& a_v)
        {
            return std::format("{:.3f} {:.3f} {:.3f}", a_v.x, a_v.y, a_v.z);
        }

        RE::hkTransformf at(const RE::hkVector4f& a_translation)
        {
            RE::hkTransformf transform;
            transform.SetIdentity();
            transform.translation = RE::NiPoint4(RE::NiPoint3(a_translation.x, a_translation.y, a_translation.z));
            return transform;
        }

        /**
         * GetConstraintPivots gives back what the setters put in a ball-and-socket and a limited hinge (the hinge's
         * pivots through S17a's tested members), and GetConstraintInfoUtils, on OG and VR, fills the same info as the
         * ball-and-socket's own getConstraintInfo (vtable slot 5), which hands it the atoms at +20 and their size 0x50.
         */
        Step checkConstraintUtils(Context& ctx)
        {
            alignas(16) static std::byte ballStorage[sizeof(RE::hkpBallAndSocketConstraintData)];
            alignas(16) static std::byte hingeStorage[sizeof(RE::hkpLimitedHingeConstraintData)];
            auto* ball = new (ballStorage) RE::hkpBallAndSocketConstraintData();
            auto* hinge = new (hingeStorage) RE::hkpLimitedHingeConstraintData();
            ctx.note("classes", std::format("{}, {}", className(ball), className(hinge)));
            if (className(ball) != "hkpBallAndSocketConstraintData" || className(hinge) != "hkpLimitedHingeConstraintData") {
                return Step::fail("the constructors didn't leave the classes' vtables");
            }

            const RE::hkVector4f pivotA{ 1.0f, 2.0f, 3.0f, 0.0f };
            const RE::hkVector4f pivotB{ -4.0f, 5.0f, 0.5f, 0.0f };
            ball->SetInBodySpace(pivotA, pivotB);
            RE::hkVector4f gotA{}, gotB{};
            const auto ballResult = RE::hkpConstraintDataUtils::GetConstraintPivots(ball, gotA, gotB);
            ctx.note("ball pivots", std::format("{} / {}, result {}", text(gotA), text(gotB), std::to_underlying(ballResult.e)));
            if (ballResult != RE::hkResultEnum::kSuccess || !isNear(gotA, pivotA, 1e-5f) || !isNear(gotB, pivotB, 1e-5f)) {
                return Step::fail("GetConstraintPivots didn't give the ball-and-socket's pivots");
            }

            const RE::hkVector4f pivot{ 1.0f, 2.0f, 3.0f, 0.0f };
            const RE::hkVector4f axis{ 0.0f, 0.0f, 1.0f, 0.0f };
            hinge->SetInWorldSpace(at({ 0.0f, 0.0f, 0.0f, 0.0f }), at({ 1.0f, 0.0f, 0.0f, 0.0f }), pivot, axis);
            const auto hingeResult = RE::hkpConstraintDataUtils::GetConstraintPivots(hinge, gotA, gotB);
            ctx.note("hinge pivots",
                std::format("{} / {}, result {}; members {} / {}",
                    text(gotA),
                    text(gotB),
                    std::to_underlying(hingeResult.e),
                    text(hinge->transformA[3]),
                    text(hinge->transformB[3])));
            if (hingeResult != RE::hkResultEnum::kSuccess || !isNear(gotA, hinge->transformA[3], 1e-5f) || !isNear(gotB, hinge->transformB[3], 1e-5f) ||
                !isNear(gotA, pivot, 1e-4f) || !isNear(gotB.x, 0.0f, 1e-4f)) {
                return Step::fail("GetConstraintPivots didn't give the hinge's pivots in its bodies' frames");
            }

            if (REL::Module::IsNG() || REL::Module::IsAE()) {
                ctx.note("info utils", "not on 1.10.984 / 1.11.x: no ID");
                return Step::pass();
            }
            alignas(16) std::array<std::byte, 0x20> mine{};
            alignas(16) std::array<std::byte, 0x20> engine{};
            mine.fill(std::byte{ 0xCD });
            engine.fill(std::byte{ 0xCD });
            const auto* atoms = ballStorage + 0x20;
            RE::hkpConstraintData::GetConstraintInfoUtils(atoms, 0x50, mine.data());
            using getInfo_t = void (*)(const void*, void*);
            const auto* vtable = *reinterpret_cast<getInfo_t* const*>(ball);
            vtable[5](ball, engine.data());
            const auto atomsThere = *reinterpret_cast<const std::byte* const*>(mine.data() + 0x10);
            const auto sizeThere = *reinterpret_cast<const std::int32_t*>(mine.data() + 0x18);
            ctx.note("info", std::format("atoms {}, size {:#x}, same as getConstraintInfo {}", atomsThere == atoms, sizeThere, mine == engine));
            if (atomsThere != atoms || sizeThere != 0x50 || mine != engine) {
                return Step::fail("GetConstraintInfoUtils didn't fill what the ball-and-socket's getConstraintInfo does");
            }
            return Step::pass();
        }

        /**
         * Watches the solver input the player's proxy hands its listeners: it holds at least one surface per manifold
         * contact, and the first contact's normal is the plane of one of them.
         */
        class InputListener : public RE::hknpCharacterProxyListener
        {
        public:
            InputListener()
            {
                memSizeAndRefCount = 1;
            }

            void ProcessConstraintsCallback(const RE::hknpCharacterProxy* a_proxy, const RE::hkArray<RE::hknpCharacterProxyContact>& a_manifold,
                RE::hkSimplexSolverInput& a_input) override
            {
                if (a_proxy != proxy.load()) {
                    return;
                }
                ++calls;
                const auto contacts = a_manifold.size();
                const auto count = a_input.numConstraints;
                if (count < contacts || (count > 0 && !a_input.constraints)) {
                    ++wrong;
                    return;
                }
                if (contacts == 0) {
                    return;
                }
                ++withContacts;
                lastContacts = contacts;
                lastCount = count;
                const auto& normal = a_manifold.data()[0].separatingNormal;
                const auto* rows = static_cast<const std::byte*>(a_input.constraints);
                for (std::int32_t i = 0; i < count; ++i) {
                    RE::hkVector4f plane;
                    std::memcpy(&plane, rows + i * 0x40, sizeof(plane));
                    if (isNear(plane, normal, 1e-3f)) {
                        ++matched;
                        break;
                    }
                }
            }

            std::atomic<const RE::hknpCharacterProxy*> proxy = nullptr;
            std::atomic<std::uint32_t> calls = 0;
            std::atomic<std::uint32_t> wrong = 0;
            std::atomic<std::uint32_t> withContacts = 0;
            std::atomic<std::uint32_t> matched = 0;
            std::atomic<std::int32_t> lastContacts = 0;
            std::atomic<std::int32_t> lastCount = 0;
        };

        InputListener _listener;

        struct InputState
        {
            RE::hknpCharacterProxy* proxy = nullptr;
        };

        RE::hknpBSWorld* playerWorld()
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            return cell ? RE::hknpBSWorld::FromBhkWorld(cell->GetbhkWorld()) : nullptr;
        }

        Step checkSimplexInput(Context& ctx, InputState& a_state)
        {
            if (ctx.step() == 0) {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* middleHigh = player->currentProcess ? player->currentProcess->middleHigh : nullptr;
                auto* controller = middleHigh ? middleHigh->charController.get() : nullptr;
                if (className(controller) != "bhkCharProxyController" || !playerWorld()) {
                    return Step::fail("the player has no bhkCharProxyController in a world");
                }
                auto* proxy = static_cast<RE::bhkCharProxyController*>(controller)->GetCharacterProxy();
                if (className(proxy) != "hknpBSCharacterProxy") {
                    return Step::fail("the controller has no proxy");
                }
                a_state.proxy = proxy;
                _listener.calls = 0;
                _listener.wrong = 0;
                _listener.withContacts = 0;
                _listener.matched = 0;
                _listener.proxy = proxy;
                const RE::hknpBSWorld::WriteLock lock{ *playerWorld() };
                proxy->AddListener(&_listener);
                return Step::next();
            }
            if (ctx.step() < LISTEN_FRAMES) {
                return Step::next();
            }
            {
                const RE::hknpBSWorld::WriteLock lock{ *playerWorld() };
                a_state.proxy->RemoveListener(&_listener);
            }
            ctx.note("listened",
                std::format("{} calls, {} with contacts, {} short or null, {} with the first normal among the rows; last {} contacts, {} rows",
                    _listener.calls.load(),
                    _listener.withContacts.load(),
                    _listener.wrong.load(),
                    _listener.matched.load(),
                    _listener.lastContacts.load(),
                    _listener.lastCount.load()));
            if (_listener.calls == 0 || _listener.withContacts == 0) {
                return Step::fail("the proxy never solved against a surface (is the player standing?)");
            }
            if (_listener.wrong > 0 || _listener.matched == 0) {
                return Step::fail("hkSimplexSolverInput's rows aren't the manifold's surfaces");
            }
            return Step::pass();
        }
    }

    // GetConstraintPivots and GetConstraintInfoUtils on constraint datas of the probe's own
    REBENCH_PROBE("R2", "havok-constraint-utils", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "GetConstraintPivots gives a ball-and-socket's and a limited hinge's pivots as their setters put them; GetConstraintInfoUtils (OG, VR) fills the "
                           "ball-and-socket's info as its getConstraintInfo does",
        },
        [](Context& ctx) -> Step {
            return checkConstraintUtils(ctx);
        });

    // The solver input the player's proxy hands a listener of the probe's
    REBENCH_PROBE("R2", "havok-simplex-input", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = LISTEN_FRAMES + 30,
            .description = "a listener on the player's proxy sees hkSimplexSolverInput hold at least a row per manifold contact (constraints +48, numConstraints +50), "
                           "the first contact's normal among the rows",
        },
        [](Context& ctx) {
            return checkSimplexInput(ctx, ctx.state<InputState>());
        });
}

// ---- area vr
namespace re_bench::probe::r2_vr
{
    namespace
    {
        /**
         * GetTotalFormCount against the active plugins' own headers: CompileFiles adds each opened file's formCount,
         * so the count covers the sum over the files with a compile index (it may hold more that other loaders added).
         */
        Step checkFormCount(Context& ctx)
        {
            const auto* handler = RE::TESDataHandler::GetSingleton(false);
            if (!handler) {
                return Step::fail("no TESDataHandler");
            }
            std::uint64_t sum = 0;
            std::uint32_t files = 0;
            for (const auto* file : handler->files) {
                if (file && file->compileIndex != 0xFF) {
                    sum += file->fileHeaderInfo.formCount;
                    ++files;
                }
            }
            const auto total = RE::TESDataHandler::GetTotalFormCount();
            ctx.note("active files", std::to_string(files));
            ctx.note("headers' form count", std::to_string(sum));
            ctx.note("GetTotalFormCount", std::to_string(total));
            if (files == 0 || sum == 0) {
                return Step::fail("no active file with forms");
            }
            if (total < sum) {
                return Step::fail(std::format("the count {} is below the headers' sum {}", total, sum));
            }
            return Step::pass(total == sum ? "the count is the active files' header sum" : std::format("the count covers the headers' sum, {} more", total - sum));
        }

        /**
         * Main::WindowProc answers WM_GETTEXTLENGTH for the game window as Windows does when asked through the window
         * (GetWindowTextLength sends it to whatever procedure the window has now, which ends in the game's).
         */
        Step checkWindowProc(Context& ctx)
        {
            const auto* main = RE::Main::GetSingleton();
            if (!main || !main->hwnd) {
                return Step::fail("no Main or no window");
            }
            const auto window = reinterpret_cast<HWND>(main->hwnd);
            if (!IsWindow(window)) {
                return Step::fail("Main::hwnd is no window");
            }
            const auto byWindows = GetWindowTextLengthA(window);
            const auto byProc = RE::Main::WindowProc(main->hwnd, WM_GETTEXTLENGTH, 0, 0);
            char title[128]{};
            GetWindowTextA(window, title, sizeof(title));
            ctx.note("title", title);
            ctx.note("lengths", std::format("Windows {}, WindowProc {}", byWindows, byProc));
            if (byWindows <= 0) {
                return Step::fail("the window has no title to compare");
            }
            if (byProc != byWindows) {
                return Step::fail("WindowProc answers another length");
            }
            return Step::pass("WindowProc answers the window's title length");
        }

#ifdef ENABLE_FALLOUT_VR
        // the haptic queues of one hand (VR 0x5BBCA00 + 0x50 * hand): pulses a BSTArray at +08, patterns at +38
        constexpr std::uintptr_t HAPTICS = 0x5BBCA00;
        constexpr std::uint32_t HAND = 1;
        constexpr std::uint32_t DRAIN_FRAMES = 300;

        struct HapticCounts
        {
            std::uint32_t pulses = 0;
            std::uint32_t patterns = 0;
        };

        HapticCounts hapticCounts()
        {
            const auto hand = REL::Module::get().base() + HAPTICS + 0x50 * HAND;
            return { *reinterpret_cast<const std::uint32_t*>(hand + 0x08 + 0x10), *reinterpret_cast<const std::uint32_t*>(hand + 0x38 + 0x10) };
        }

        struct HapticRun
        {
            HapticCounts before;
            std::uint32_t queuedAt = 0;
        };

        /**
         * Queues a weak 0.2 s pulse and pattern on the right hand: each queue grows by one, and the game's per-frame
         * player (VR 0x1BAA0E0, which runs off the game's frame time) takes both out again once their time is up.
         */
        Step checkHaptics(Context& ctx)
        {
            auto& run = ctx.state<HapticRun>();
            if (ctx.step() == 0) {
                run.before = hapticCounts();
                RE::VROpenVR::QueueHapticPulse(HAND, 0.05f, 0.2f);
                RE::VROpenVR::QueueHapticPattern(HAND, 0.05f, 0.2f, 0, 0);
                const auto after = hapticCounts();
                run.queuedAt = ctx.frame();
                ctx.note("queued", std::format("pulses {} to {}, patterns {} to {}", run.before.pulses, after.pulses, run.before.patterns, after.patterns));
                if (after.pulses != run.before.pulses + 1 || after.patterns != run.before.patterns + 1) {
                    return Step::fail("a queue did not grow by one");
                }
                return Step::next();
            }
            const auto now = hapticCounts();
            if (now.pulses <= run.before.pulses && now.patterns <= run.before.patterns) {
                ctx.note("drained after frames", std::to_string(ctx.frame() - run.queuedAt));
                return Step::pass("the game played both and took them out");
            }
            if (ctx.frame() - run.queuedAt > DRAIN_FRAMES) {
                return Step::fail(std::format("still queued after {} frames: pulses {}, patterns {}", DRAIN_FRAMES, now.pulses, now.patterns));
            }
            return Step::next();
        }
#endif
    }

    REBENCH_PROBE("R2", "vr-form-count", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "TESDataHandler::GetTotalFormCount covers the form counts the active plugins' headers declare",
        },
        [](Context& ctx) -> Step {
            return checkFormCount(ctx);
        });

    REBENCH_PROBE("R2", "vr-window-proc", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "Main::WindowProc answers WM_GETTEXTLENGTH for Main::hwnd as GetWindowTextLength does",
        },
        [](Context& ctx) -> Step {
            return checkWindowProc(ctx);
        });

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("R2", "vr-haptics", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 330,
            .description = "QueueHapticPulse and QueueHapticPattern each add one entry to the right hand's queue, which the game's haptics player empties after 0.2 s",
        },
        [](Context& ctx) -> Step {
            return checkHaptics(ctx);
        });
#endif
}
