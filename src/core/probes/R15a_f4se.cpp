// Round 15a (r15a), f4se: the bindings flat F4SE 0.7.9, F4SE (1.10.984 / 1.10.138) and BetterConsole's signatures gave
// FO4-CommonLib: UI's menu stack lock, BSShaderData's ctor and dtor, the experience formula, an armor's health and
// enchantment, a settler's face morph data and its biped's skinned attach, the last watched while the engine runs it
// (the level-up prompt is R16a/ui-level-up's).

#include <Windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdarg>
#include <cstring>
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
        // R15a/f4se-console-print

        void printTo(RE::ConsoleLog& a_log, const char* a_fmt, ...)
        {
            std::va_list args;
            va_start(args, a_fmt);
            a_log.Print(a_fmt, args);
            va_end(args);
        }

        /**
         * ConsoleLog::Print (the engine's on every runtime now) formats a line and hands it to AddString: the console's
         * pending buffer, which only the Console menu empties, must end with the formatted line and its newline.
         */
        Step consolePrintStep(Context& ctx)
        {
            auto* log = RE::ConsoleLog::GetSingleton();
            if (!log) {
                return Step::fail("no ConsoleLog");
            }
            const auto before = std::string_view(log->buffer.c_str() ? log->buffer.c_str() : "");
            ctx.note("buffer before", std::format("{} bytes", before.size()));
            const auto tag = std::format("REBench r15a print {}", GetTickCount64() % 100000);
            printTo(*log, "%s %d|%s", tag.c_str(), 42, "end");
            const auto after = std::string_view(log->buffer.c_str() ? log->buffer.c_str() : "");
            const auto want = tag + " 42|end\n";
            if (after.size() < want.size() || after.substr(after.size() - want.size()) != want) {
                return Step::fail(std::format("the buffer does not end with \"{}\" ({} bytes)", tag + " 42|end\\n", after.size()));
            }
            return Step::pass("the formatted line and its newline end the console's buffer");
        }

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

        constexpr std::array<const char*, 4> MATERIALS{
            "Materials\\Weapons\\10mmPistol\\10mmPistol.BGSM",
            "Materials\\Weapons\\10mmPistol\\10mmPistolReceiver.BGSM",
            "Materials\\Actors\\Character\\BaseHumanMale\\BaseMaleHead.BGSM",
            "Materials\\Architecture\\Buildings\\Concrete01.BGSM",
        };

        /**
         * The lighting material factory makes, per feature, the class RTTI names (feature 0 is the plain
         * BSLightingShaderMaterial); BSShaderData's ctor, BSMaterialDB::Demand and the dtor load a vanilla .bgsm into a
         * buffer of the probe's own: the loader answers 0 and fills in a texture set and a known shading model.
         */
        Step materialsStep(Context& ctx)
        {
            // the factory: its blocks come from this thread's scrap heap and are left there (a few hundred bytes)
            auto* plain = RE::BSLightingShaderMaterialBase::CreateOnScrapHeap(0);
            const auto plainName = plain ? re::rttiName(plain) : std::nullopt;
            ctx.note("feature 0", plainName ? plainName->name : "null");
            if (!plainName || plainName->name != "BSLightingShaderMaterial") {
                return Step::fail(std::format("feature 0 made {}", plainName ? plainName->name : "nothing"));
            }
            if (RE::BSLightingShaderMaterialBase::CreateOnScrapHeap(0x14)) {
                return Step::fail("feature 0x14 (past the last) made a material");
            }

            alignas(16) std::array<std::byte, sizeof(RE::BSShaderData)> buffer{};
            auto* data = reinterpret_cast<RE::BSShaderData*>(buffer.data());
            if (data->ctor() != data) {
                return Step::fail("the ctor did not return this");
            }
            const char* loaded = nullptr;
            std::uint32_t error = 0;
            for (const auto* path : MATERIALS) {
                error = RE::BSMaterialDB::Demand(path, *data, false);
                if (error == 0) {
                    loaded = path;
                    break;
                }
            }
            const bool textured = data->textureSet != nullptr;
            const auto shading = data->lightingShader.underlying();
            data->dtor();
            if (!loaded) {
                return Step::skip(std::format("none of the probe's vanilla materials loaded (last error {})", error));
            }
            ctx.note("material", loaded);
            ctx.note("shading", std::to_string(shading));
            if (!textured) {
                return Step::fail("the loaded data has no texture set");
            }
            if (shading < 0 || shading > 4) {
                return Step::fail(std::format("shading model {} is none of the five", shading));
            }
            return Step::pass(std::format("feature 0 is a BSLightingShaderMaterial, nothing past 0x13; {} loaded with a texture set", loaded));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-formulas

        /**
         * The level formula grows quadratically (its second differences are one constant above 0); a Stimpak's
         * restore-health effect gains health and a RadAway's first effect none.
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
            auto* stimpak = RE::TESForm::GetFormByID<RE::MagicItem>(0x23736);
            auto* radaway = RE::TESForm::GetFormByID<RE::MagicItem>(0x23742);
            if (!stimpak || !radaway || stimpak->listOfEffects.empty() || radaway->listOfEffects.empty()) {
                return Step::fail("no Stimpak or RadAway with effects");
            }
            float best = 0.0F;
            for (auto* effect : stimpak->listOfEffects) {
                best = (std::max)(best, RE::UIUtils::GetEffectHPGain(stimpak, effect, 1.0F));
            }
            const float none = RE::UIUtils::GetEffectHPGain(radaway, radaway->listOfEffects[0], 1.0F);
            ctx.note("Stimpak", std::format("{}", best));
            ctx.note("RadAway", std::format("{}", none));
            if (best <= 0.0F) {
                return Step::fail("no Stimpak effect gains health");
            }
            if (std::fabs(none) > 0.001F) {
                return Step::fail("RadAway's first effect gains health");
            }
            return Step::pass("the level totals grow quadratically; a Stimpak gains health, RadAway none");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-menu-controls-handlers (load time)

        /**
         * MenuControls' constructor's one call of RegisterHandlers (og, ng, ae, vr), as RVAs of the call and the callee.
         */
        re::WatchSpec registerHandlersSpec()
        {
            constexpr std::array<std::uintptr_t, 4> SITES{ 0x12A7B72, 0xFED75E, 0x107481E, 0x1323292 };
            constexpr std::array<std::uintptr_t, 4> CALLEES{ 0x12A80F0, 0xFEDDA0, 0x1074E80, 0x1323870 };
            const auto base = REL::Module::get().base();
            const auto i = re::runtimeIndex();
            return { .binding = "MenuControls::RegisterHandlers", .function = base + CALLEES[i], .site = base + SITES[i] };
        }

        /**
         * The constructor's call, recorded from plugin load: once, on the object that is the MenuControls singleton
         * now, and RegisterHandlers' own address is the callee the call reaches (CL's binding).
         */
        Step menuControlsStep(Context& ctx)
        {
            const auto spec = registerHandlersSpec();
            REL::Relocation<std::uintptr_t> bound{ REL::RelocationID(548136, 2249389) };
            if (bound.address() != spec.function) {
                return Step::fail(std::format("CL's RegisterHandlers is {:#x}, the call reaches {:#x}", bound.address(), spec.function));
            }
            const auto& watch = re::installWatch(spec, true);
            const auto* controls = RE::MenuControls::GetSingleton();
            if (const auto why = judge(ctx, spec, watch, argIs(0, controls, "the MenuControls singleton"))) {
                return Step::fail(*why);
            }
            if (watch.calls() != 1) {
                return Step::fail(std::format("{} calls, not one", watch.calls()));
            }
            return Step::pass("called once at startup, on the MenuControls singleton");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-perks

        // One entry of an actor's perk list as the engine's walker hands it to a visitor (16-byte stride).
        struct PerkEntry
        {
            RE::BGSPerk* perk;
            std::uint8_t rank;
        };

        /**
         * A visitor shaped as the engine calls PerkRankVisitor's slot 00: (this, entry) -> 1 to go on. CL declares the
         * slot without arguments, so the probe passes its own class through a cast.
         */
        class PerkCollector
        {
        public:
            virtual std::uint32_t Visit(const PerkEntry* a_entry)
            {
                seen.push_back(a_entry ? a_entry->perk : nullptr);
                return 1;
            }

            std::vector<RE::BGSPerk*> seen;
        };

        /**
         * Gives the player a perk it lacks (Actor::AddPerk, tested), then walks its perks with ForEachPerk: the new perk
         * is among them, every entry is a perk, and GetPerkRank (tested) answers a rank for each.
         */
        Step perksStep(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!player || !handler) {
                return Step::fail("no player or data handler");
            }
            RE::BGSPerk* added = nullptr;
            for (auto* perk : handler->GetFormArray<RE::BGSPerk>()) {
                if (perk && player->GetPerkRank(perk) == 0) {
                    added = perk;
                    break;
                }
            }
            if (!added) {
                return Step::fail("no perk the player lacks");
            }
            player->AddPerk(added, 0);
            PerkCollector collector;
            player->ForEachPerk(reinterpret_cast<RE::PerkRankVisitor&>(collector));
            ctx.note("added", std::format("{:08X}", added->GetFormID()));
            ctx.note("visited", std::to_string(collector.seen.size()));
            if (std::ranges::find(collector.seen, added) == collector.seen.end()) {
                return Step::fail("the perk just added was not visited");
            }
            for (auto* perk : collector.seen) {
                if (!perk || perk->GetFormType() != RE::ENUM_FORM_ID::kPERK) {
                    return Step::fail("an entry is not a perk");
                }
                if (player->GetPerkRank(perk) == 0) {
                    return Step::fail(std::format("perk {:08X} was visited but GetPerkRank says the player lacks it", perk->GetFormID()));
                }
            }
            return Step::pass(std::format("{} perks visited, the added one among them, each with a rank", collector.seen.size()));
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
        // R15a/f4se-dynamic-tri-shape

        // vanilla meshes in every runtime's Fallout4 - Meshes.ba2 (the first two are R14's): the first that loads with a
        // shape keeping its positions is used
        constexpr std::array<const char*, 3> DYN_MESHES{
            "Meshes\\SetDressing\\Park\\ChainHanging01.nif",
            "Meshes\\Marker_Error.nif",
            "Meshes\\Weapons\\10mmPistol\\10mmPistol.nif",
        };

        // the tri-shape stream flags BSModelDB::DBTraits::Create sets for a face-gen model: BSTriShape::LoadBinary then
        // keeps each shape's positions in a "DynPosData" extra (BSDynPosData)
        constexpr std::uint32_t KEEP_POSITIONS = 0x101;

        /**
         * BSModelDB::DBTraits::Create (og 817372, ng/ae 2275145, vr 0x1D0D520 by 817372): loads a model from a_stream into
         * a_model, outside the model database's cache (BSTerrainEffect::InitializeModel calls it the same way).
         */
        void createModel(RE::BSTSmartPointer<RE::BSResource::Stream>& a_stream, const char* a_name, RE::BSModelDB::DBTraits::ArgsType& a_args, RE::NiPointer<RE::NiNode>& a_model,
            std::uint32_t& a_type)
        {
            using func_t = void (*)(RE::BSTSmartPointer<RE::BSResource::Stream>&, const char*, RE::BSModelDB::DBTraits::ArgsType&, RE::NiPointer<RE::NiNode>&, std::uint32_t&);
            static REL::Relocation<func_t> func{ REL::RelocationID(817372, 2275145) };
            func(a_stream, a_name, a_args, a_model, a_type);
        }

        /**
         * a_shape's "DynPosData" extra when it is a BSDynPosData by RTTI, found by walking its extra list; else null.
         */
        RE::BSDynPosData* dynPosData(RE::NiAVObject& a_shape)
        {
            if (!a_shape.extra) {
                return nullptr;
            }
            for (auto* extra : *a_shape.extra) {
                const auto name = extra ? re::rttiName(extra) : std::nullopt;
                if (name && name->name == "BSDynPosData" && extra->name == std::string_view("DynPosData")) {
                    return static_cast<RE::BSDynPosData*>(extra);
                }
            }
            return nullptr;
        }

        /**
         * The model at a_path, loaded through DBTraits::Create with the stream flags that keep the shapes' positions;
         * null when the archives have no such file or it doesn't load.
         */
        RE::NiPointer<RE::NiNode> loadKeepingPositions(Context& ctx, const char* a_path)
        {
            auto* location = RE::BSResource::GlobalLocations::GetSingleton();
            RE::BSTSmartPointer<RE::BSResource::Stream> stream;
            if (!location || RE::BSResource::IEntryDB::GetOrCreateStream(a_path, *location, stream) != RE::BSResource::ErrorCode::kNone || !stream) {
                ctx.note(a_path, "no stream");
                return nullptr;
            }
            auto* manager = RE::BSShaderResourceManager::GetSingleton();
            if (!manager) {
                ctx.note(a_path, "no BSShaderResourceManager");
                return nullptr;
            }
            RE::BSModelDB::DBTraits::ArgsType args{};
            RE::NiPointer<RE::NiNode> model;
            std::uint32_t type = 0;
            manager->SetTriShapeStreamDynamicFlags(KEEP_POSITIONS);
            createModel(stream, a_path, args, model, type);
            // Create clears them at its end too
            manager->SetTriShapeStreamDynamicFlags(0);
            ctx.note(a_path, model ? std::format("loaded, a {}", className(model.get())) : std::string("not loaded"));
            return model;
        }

        /**
         * ConvertBSTriShapeToBSDynamicTriShape on a plain BSTriShape of a vanilla mesh the probe loads itself with its
         * positions kept: the copy is a BSDynamicTriShape by RTTI with the source's name, vertex and triangle counts,
         * and its CPU vertex data (read under its read lock) is the source's kept positions; the source keeps its
         * vertex count and loses its DynPosData, as the engine's converter removes it. The copy and the model are freed.
         */
        Step dynamicShapeStep(Context& ctx)
        {
            for (const auto* path : DYN_MESHES) {
                auto model = loadKeepingPositions(ctx, path);
                if (!model) {
                    continue;
                }
                std::vector<RE::BSTriShape*> shapes;
                collectShapes(model.get(), shapes);
                RE::BSTriShape* source = nullptr;
                RE::BSDynPosData* kept = nullptr;
                std::uint32_t plain = 0;
                for (auto* shape : shapes) {
                    const auto name = re::rttiName(shape);
                    if (!name || name->name != "BSTriShape") {
                        continue;
                    }
                    ++plain;
                    kept = dynPosData(*shape);
                    if (kept && shape->GetRuntimeData().properties[1]) {
                        source = shape;
                        break;
                    }
                }
                ctx.note(std::format("{}: shapes", path), std::format("{} in all, {} plain BSTriShapes", shapes.size(), plain));
                if (!source) {
                    continue;
                }
                const auto vertices = source->GetTriShapeRuntimeData().numVertices;
                const auto triangles = source->GetTriShapeRuntimeData().numTriangles;
                const std::string sourceName{ source->GetName() };
                const auto* positions = static_cast<const std::byte*>(kept->positions);
                if (!positions) {
                    return Step::fail(std::format("{}'s DynPosData holds no positions", sourceName));
                }
                // the converter drops the extra (and with it these bytes): copied first
                const std::vector<std::byte> want(positions, positions + std::size_t{ vertices } * 12);
                const auto descBefore = source->GetVertexDesc().desc;
                ctx.note("source", std::format("{} in {}: {} vertices, {} triangles, desc {:#x}", sourceName, path, vertices, triangles, descBefore));

                RE::NiPointer<RE::BSDynamicTriShape> copy{ RE::BSGraphics::Utility::ConvertBSTriShapeToBSDynamicTriShape(source, nullptr) };
                if (!copy) {
                    return Step::fail(std::format("no copy of {} (it kept its positions)", sourceName));
                }
                const auto copyClass = re::rttiName(copy.get());
                auto* copyShape = static_cast<RE::BSTriShape*>(copy.get());
                const auto& dynamic = copy->GetDynamicRuntimeData();
                const auto size = dynamic.dynamicDataSize;
                const auto* have = static_cast<const std::byte*>(copy->LockDynamicDataForRead());
                const bool same = have && size >= want.size() && std::memcmp(have, want.data(), want.size()) == 0;
                copy->UnlockDynamicData();
                ctx.note("copy",
                    std::format("{} '{}': {} vertices, {} triangles, desc {:#x}, {} bytes of CPU data",
                        copyClass ? copyClass->name : "nameless object",
                        copyShape->GetName(),
                        copyShape->GetTriShapeRuntimeData().numVertices,
                        copyShape->GetTriShapeRuntimeData().numTriangles,
                        copyShape->GetVertexDesc().desc,
                        size));
                ctx.note("source after",
                    std::format("{} vertices, DynPosData {}, desc {:#x}",
                        source->GetTriShapeRuntimeData().numVertices,
                        dynPosData(*source) ? "kept" : "gone",
                        source->GetVertexDesc().desc));

                std::optional<std::string> why;
                if (!copyClass || copyClass->name != "BSDynamicTriShape") {
                    why = std::format("the copy is a {}", copyClass ? copyClass->name : "nameless object");
                } else if (copyShape->GetName() != sourceName) {
                    why = std::format("the copy is named '{}', the source '{}'", copyShape->GetName(), sourceName);
                } else if (copyShape->GetTriShapeRuntimeData().numVertices != vertices || copyShape->GetTriShapeRuntimeData().numTriangles != triangles) {
                    why = "the copy's vertex or triangle count isn't the source's";
                } else if (size != want.size() || !same) {
                    why = std::format("the copy's CPU data ({} bytes) isn't the source's {} kept position bytes", size, want.size());
                } else if (source->GetTriShapeRuntimeData().numVertices != vertices || dynPosData(*source)) {
                    why = "the source lost its vertex count or kept its DynPosData";
                }
                copy.reset();
                model.reset();
                if (why) {
                    return Step::fail(*why);
                }
                return Step::pass(std::format("{} of {}: a BSDynamicTriShape with its {} vertices and its kept positions as CPU data", sourceName, path, vertices));
            }
            return Step::skip("none of the probe's meshes loaded with a plain BSTriShape keeping its positions");
        }

        // ---------------------------------------------------------------------------------------------------------
        // R15a/f4se-apply-material

        /**
         * BSShaderData::ApplyMaterialData with a vanilla .bgsm (BSMaterialDB::Demand) on a settler's shape whose lighting
         * property names a material (the engine leaves a property without a name alone; the face's have none): the
         * property gets a new lighting material by RTTI that holds the data's texture set.
         */
        Step applyMaterialStep(Context& ctx)
        {
            return withSettler(
                ctx,
                [] {
                },
                [&](RE::Actor&, RE::NiAVObject& a_root) -> Step {
                    const auto shapes = settlerShapes(a_root);
                    RE::BSTriShape* shape = nullptr;
                    RE::BSShaderProperty* property = nullptr;
                    std::uint32_t lit = 0;
                    for (auto* candidate : shapes) {
                        auto* here = static_cast<RE::BSShaderProperty*>(candidate->GetRuntimeData().properties[1].get());
                        const auto name = here ? re::rttiName(here) : std::nullopt;
                        if (!name || name->name != "BSLightingShaderProperty") {
                            continue;
                        }
                        if (lit++ == 0) {
                            ctx.note("first lit shape / its property's name", std::format("{} / '{}'", candidate->GetName(), here->name.c_str() ? here->name.c_str() : ""));
                        }
                        if (!here->name.empty()) {
                            shape = candidate;
                            property = here;
                            break;
                        }
                    }
                    if (!shape) {
                        return lit == 0 ? Step::fail("no shape of the settler has a BSLightingShaderProperty")
                                        : Step::skip(std::format("none of the settler's {} lit shapes names a material in its property", lit));
                    }
                    alignas(16) std::array<std::byte, sizeof(RE::BSShaderData)> buffer{};
                    auto* data = reinterpret_cast<RE::BSShaderData*>(buffer.data());
                    data->ctor();
                    const char* loaded = nullptr;
                    for (const auto* path : MATERIALS) {
                        if (RE::BSMaterialDB::Demand(path, *data, false) == 0) {
                            loaded = path;
                            break;
                        }
                    }
                    if (!loaded) {
                        data->dtor();
                        return Step::skip("none of the probe's vanilla materials loaded");
                    }
                    const auto* before = property->material;
                    const auto* dataSet = data->textureSet.get();
                    data->ApplyMaterialData(shape, false);
                    const auto* after = property->material;
                    const auto afterName = after ? re::rttiName(after) : std::nullopt;
                    // the engine can fill the shape's own material in place when its class fits the data
                    const void* afterSet = afterName && afterName->name.find("BSLightingShaderMaterial") != std::string::npos
                                               ? static_cast<const void*>(static_cast<const RE::BSLightingShaderMaterialBase*>(after)->textureSet.get())
                                               : nullptr;
                    const bool tookSet = dataSet && afterSet == dataSet;
                    data->dtor();
                    const auto name = after ? re::rttiName(after) : std::nullopt;
                    ctx.note("material", loaded);
                    ctx.note("shape / its property's name", std::format("{} / '{}'", shape->GetName(), property->name.c_str()));
                    ctx.note("after", name ? name->name : "null");
                    ctx.note("material object / its texture set the data's", std::format("{} / {}", after == before ? "the same" : "new", tookSet));
                    // the engine's SetupData* functions always set a material made from the data (unique, so never the old
                    // object) and SetupTexturesLightingShader gives it the data's texture set
                    if (!name || name->name.find("BSLightingShaderMaterial") == std::string::npos) {
                        return Step::fail(std::format("the material after is a {}", name ? name->name : "nameless object"));
                    }
                    if (after == before) {
                        return Step::fail("the property kept its material object");
                    }
                    if (!tookSet) {
                        return Step::fail("the new material doesn't hold the data's texture set");
                    }
                    return Step::pass(std::format("the property of {} got a new {} holding the data's texture set", shape->GetName(), name->name));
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
         * The RTTI class of an attach's node argument, "null" for none.
         */
        std::string attachArgClass(const std::uint64_t a_value)
        {
            if (a_value == 0) {
                return "null";
            }
            const auto name = re::rttiName(reinterpret_cast<const void*>(a_value));
            return name ? name->name : "nameless object";
        }

        bool isNodeClass(const std::string_view a_name)
        {
            return a_name.find("Node") != std::string_view::npos;
        }

        /**
         * BipedAnim::AttachSkinnedObject watched while a settler of the probe's own loads its gear: for the settler's biped,
         * argument 1 a node (the loaded root, or each child of a fade node root) and argument 2 its parent node, or null
         * when a fade node's children are attached (VR 0x1CE66E, 0x1CD16E: xor r8d, r8d). Both are read at the call, on
         * the attaching thread (often not the game thread): the loaded root can be freed once its clone is attached.
         */
        Step bipedAttachStep(Context& ctx)
        {
            return withSettler(
                ctx,
                [] {
                    auto& watch = re::installWatch(attachSpec());
                    watch.clear();
                    keepText(watch, [](const re::WatchCall& a_call) {
                        return attachArgClass(a_call.args[1]) + "|" + attachArgClass(a_call.args[2]);
                    });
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
                    std::size_t noParent = 0;
                    std::string classes;
                    for (const auto& call : watch.recent()) {
                        if (call.args[0] != reinterpret_cast<std::uint64_t>(biped)) {
                            continue;
                        }
                        ++mine;
                        const auto kept = keptText(watch, call);
                        classes += (classes.empty() ? "" : ", ") + kept;
                        const auto bar = kept.find('|');
                        if (bar == std::string::npos) {
                            return Step::fail(std::format("an attach's arguments weren't read at the call: {}", kept));
                        }
                        const auto root = kept.substr(0, bar);
                        const auto parent = kept.substr(bar + 1);
                        if (!isNodeClass(root)) {
                            return Step::fail(std::format("argument 1 is a {} at the call, not a node", root));
                        }
                        if (parent == "null") {
                            ++noParent;
                        } else if (!isNodeClass(parent)) {
                            return Step::fail(std::format("argument 2 is a {} at the call, not a node or null", parent));
                        }
                        if (call.thread != ctx.state<SettlerState>().thread) {
                            ++offThread;
                        }
                    }
                    ctx.note("calls", std::format("{} in all, {} for the settler, {} of them off the game thread, {} with no parent", watch.calls(), mine, offThread, noParent));
                    ctx.note("node | parent at the call", classes.empty() ? "-" : classes);
                    if (mine == 0) {
                        return Step::skip("the engine attached no skinned object to the settler's biped in this session");
                    }
                    return Step::pass(std::format("{} attaches on the settler's biped, each with a node and its parent node or none", mine));
                },
                60);
        }
    }

    REBENCH_PROBE("R15a", "f4se-console-print", Safety::Safe,
        { .kind = Kind::Call,
            .frameBudget = 5,
            .description = "ConsoleLog::Print (the engine's on og, ng, ae and vr): the formatted line and its newline end the console's pending buffer" },
        consolePrintStep);

    REBENCH_PROBE("R15a", "f4se-menu-stack-lock", Safety::Safe,
        { .kind = Kind::Read, .frameBudget = 5, .description = "UI::GetMenuStackRWLock: 8 bytes below the menu map lock, free between frames, a write lock round trip" },
        menuStackLockStep);

    REBENCH_PROBE("R15a", "f4se-materials", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "BSLightingShaderMaterialBase::CreateOnScrapHeap per RTTI; BSShaderData ctor, BSMaterialDB::Demand and dtor load a vanilla .bgsm into the probe's buffer" },
        materialsStep);

    REBENCH_PROBE("R15a", "f4se-formulas", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "GamePlayFormulas::GetRequiredExperiencePoints is quadratic; UIUtils::GetEffectHPGain: a Stimpak gains health, RadAway none" },
        formulasStep);

    REBENCH_PROBE("R15a", "f4se-menu-controls-handlers", Safety::Safe,
        { .kind = Kind::Load,
            .frameBudget = 5,
            .description = "MenuControls::RegisterHandlers, watched from plugin load at its constructor's call: once, on the MenuControls singleton",
            .atLoad =
                [] {
                    d_common::installAtLoad({ registerHandlersSpec() });
                } },
        menuControlsStep);

    REBENCH_PROBE("R15a", "f4se-perks", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Actor::ForEachPerk on the player after AddPerk of a perk it lacked: the perk is visited, each entry a perk GetPerkRank ranks" },
        perksStep);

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

    REBENCH_PROBE("R15a", "f4se-dynamic-tri-shape", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BSGraphics::Utility::ConvertBSTriShapeToBSDynamicTriShape on a shape of a vanilla mesh the probe loads with its positions "
                           "kept (BSModelDB::DBTraits::Create, the stream flags of a face-gen load): a BSDynamicTriShape with the source's counts and "
                           "positions as CPU data; the source loses its DynPosData" },
        dynamicShapeStep);

    REBENCH_PROBE("R15a", "f4se-apply-material", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BSShaderData::ApplyMaterialData with a vanilla .bgsm on a settler's shape whose lighting property names a material: "
                           "a new lighting material holding the data's texture set" },
        applyMaterialStep);

    REBENCH_PROBE("R15a", "f4se-biped-attach", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BipedAnim::AttachSkinnedObject watched while a settler loads its gear: on its biped, a node and its parent node "
                           "(or none, for a fade node's children), read at the call on the attaching thread" },
        bipedAttachStep);
}
