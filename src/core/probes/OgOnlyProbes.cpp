// The relocations that had only a 1.10.163 ID (bare REL::ID): each is called here on every runtime it has a function on,
// and checked through something else. SpellItem::Cast and UIUtils::GetComparisonItems have none on 1.10.984 and 1.11.x.

#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <numbers>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // the condition functions by their index in the script function table, the same on every runtime
        constexpr std::uint16_t GET_DEAD = 46;
        constexpr std::uint16_t GET_LEVEL = 80;
        constexpr std::uint32_t PISTOL = 0x4822;

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        bool contains(const std::string_view text, const std::string_view part)
        {
            return text.find(part) != std::string_view::npos;
        }

        RE::TESConditionItem makeItem(const std::uint16_t function, const RE::ENUM_COMPARISON_CONDITION comparison, const float value)
        {
            RE::TESConditionItem item{};
            item.data.value = value;
            item.data.functionData.function = static_cast<RE::SCRIPT_OUTPUT>(function);
            item.data.condition = comparison;
            item.data.object = RE::CONDITIONITEMOBJECT::kSelf;
            return item;
        }
    }

    namespace
    {
        /**
         * Whether one of a_vtable's first slots holds a_function.
         */
        bool inVtable(const std::uintptr_t a_vtable, const std::uintptr_t a_function)
        {
            const auto* slots = reinterpret_cast<const std::uintptr_t*>(a_vtable);
            return a_function && std::ranges::find(slots, slots + 0x60, a_function) != slots + 0x60;
        }

        /**
         * Whether the first bytes of a_function hold a direct call or jump to a_target.
         */
        bool callsWithin(const std::uintptr_t a_function, const std::uintptr_t a_target)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; a_function && i < 0x20; ++i) {
                if (code[i] == 0xE8 || code[i] == 0xE9) {
                    std::int32_t displacement = 0;
                    std::memcpy(&displacement, code + i + 1, sizeof(displacement));
                    if (a_function + i + 5 + displacement == a_target) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * Whether the code at a_function loads a_vtable by a RIP-relative lea within its first bytes, as a constructor does.
         */
        bool loadsVtable(const std::uintptr_t a_function, const std::uintptr_t a_vtable)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; a_function && i < 0x100; ++i) {
                if ((code[i] == 0x48 || code[i] == 0x4C) && code[i + 1] == 0x8D && (code[i + 2] & 0xC7) == 0x05) {
                    std::int32_t displacement = 0;
                    std::memcpy(&displacement, code + i + 3, sizeof(displacement));
                    if (a_function + i + 7 + displacement == a_vtable) {
                        return true;
                    }
                }
            }
            return false;
        }

        template <class ID>
        std::uintptr_t vtableOf(const ID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }
    }

    // TESCondition::IsTrueForAllButFunction leaves out the items of one function: with "alive" and "level 100000 or more"
    // on the player, leaving out the level makes the list true, leaving out "alive" doesn't, and IsTrue says false
    REBENCH_PROBE("ogonly", "condition-all-but", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESCondition::IsTrueForAllButFunction leaves out the one function it is given, against IsTrue on the same list",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto alive = makeItem(GET_DEAD, RE::ENUM_COMPARISON_CONDITION::kEqual, 0.0f);
            auto high = makeItem(GET_LEVEL, RE::ENUM_COMPARISON_CONDITION::kGreaterThanEqual, 100000.0f);
            alive.next = &high;
            RE::TESCondition condition;
            condition.head = &alive;
            RE::ConditionCheckParams raw;
            raw.actionRef = player;
            raw.targetRef = player;
            const bool all = condition.IsTrue(player, player);
            const bool butLevel = condition.IsTrueForAllButFunction(raw, static_cast<RE::SCRIPT_OUTPUT>(GET_LEVEL));
            const bool butLevelOp = condition.IsTrueForAllButFunction(raw, static_cast<RE::SCRIPT_OUTPUT>(0x1000 + GET_LEVEL));
            const bool butDead = condition.IsTrueForAllButFunction(raw, static_cast<RE::SCRIPT_OUTPUT>(GET_DEAD));
            condition.head = nullptr; // the items are the probe's, on its stack
            ctx.note("answers", std::format("IsTrue {}, all but GetLevel {} (as opcode {}), all but GetDead {}", all, butLevel, butLevelOp, butDead));
            if (all || !butLevel || !butLevelOp || butDead) {
                return Step::fail("the answers don't leave out the function given");
            }
            return Step::pass();
        });

    // SettingCollectionList::GetPtr finds a setting by name, as FO4-CommonLib's own walk of the list does; MenuCursor's
    // ConstrainForPipboy reads the same four settings by their IDs: SetCursorConstraintsRaw with GetPtr's values must
    // give the same constraints
    REBENCH_PROBE("ogonly", "pipboy-settings", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "INISettingCollection::GetPtr finds the Pip-Boy constraint settings GetSetting finds; MenuCursor::ConstrainForPipboy(PA) sets what they give",
        },
        [](Context& ctx) -> Step {
            auto* ini = RE::INISettingCollection::GetSingleton();
            auto* cursor = RE::MenuCursor::GetSingleton();
            if (!ini || !cursor) {
                return Step::fail("no INI settings or no menu cursor");
            }
            const auto constraints = [&] {
                return std::array{ cursor->leftConstraintPct, cursor->rightConstraintPct, cursor->topConstraintPct, cursor->bottomConstraintPct };
            };
            const auto before = constraints();
            std::string problem;
            for (const auto suffix : { ""sv, "_PowerArmor"sv }) {
                std::array<std::uint32_t, 4> values{};
                const std::array names{ "TLX"sv, "TLY"sv, "Width"sv, "Height"sv };
                for (std::size_t i = 0; i < names.size(); ++i) {
                    // VR's power armor set is its own: uPipboyConstraint*_PowerArmor_VR:VRPipboy
                    const auto name = suffix.empty() || !REL::Module::IsVR() ? std::format("uPipboyConstraint{}{}:Pipboy", names[i], suffix)
                                                                             : std::format("uPipboyConstraint{}_PowerArmor_VR:VRPipboy", names[i]);
                    auto* found = ini->GetPtr(name.c_str());
                    if (!found || found != ini->GetSetting(name)) {
                        problem = std::format("GetPtr({}) gives {}, the list has {}", name, static_cast<void*>(found), static_cast<void*>(ini->GetSetting(name)));
                        break;
                    }
                    values[i] = found->GetUInt();
                }
                if (!problem.empty()) {
                    break;
                }
                cursor->SetCursorConstraintsRaw(values[0], values[1], values[2], values[3]);
                const auto expected = constraints();
                cursor->ClearConstraints();
                suffix.empty() ? cursor->ConstrainForPipboy() : cursor->ConstrainForPipboyPA();
                const auto set = constraints();
                ctx.note(std::format("settings{}", suffix), std::format("{} {} {} {}", values[0], values[1], values[2], values[3]));
                ctx.note(std::format("constraints{}", suffix), std::format("{} {} {} {}", set[0], set[1], set[2], set[3]));
                if (set != expected) {
                    problem = std::format("ConstrainForPipboy{} sets other constraints than its settings give", suffix);
                    break;
                }
            }
            cursor->leftConstraintPct = before[0];
            cursor->rightConstraintPct = before[1];
            cursor->topConstraintPct = before[2];
            cursor->bottomConstraintPct = before[3];
            return problem.empty() ? Step::pass() : Step::fail(problem);
        });

    // Actor::GetCollisionFilter is the filter of the actor's character controller, on the character controller's layer
    REBENCH_PROBE("ogonly", "collision-filter", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Actor::GetCollisionFilter on the player is its character controller's filter word, on the charController layer",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* controller = player->GetCharController();
            if (!controller) {
                return Step::fail("the player has no character controller");
            }
            const auto filter = player->GetCollisionFilter();
            const auto expected = controller->GetCollisionFilterInfo();
            ctx.note("filter", std::format("{:08X}, the controller's {:08X}", filter.filter, expected));
            if (filter.filter != expected || filter.GetCollisionLayer() != RE::COL_LAYER::kCharController) {
                return Step::fail("not the character controller's filter");
            }
            return Step::pass();
        });

    // Forms: GetLooseMod gives a misc item, GetDefaultNPC the one NPC it makes, GetShotsPerSecond the same rate from the
    // form as from its own instance data, RemoveAllScriptAddedLeveledObjects empties what AddScriptAddedLeveledObject added
    REBENCH_PROBE("ogonly", "forms", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BGSMod::Attachment::Mod::GetLooseMod, TESNPC::GetDefaultNPC, TESObjectWEAP::GetShotsPerSecond, TESLeveledList::RemoveAllScriptAddedLeveledObjects",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            int loose = 0;
            for (auto* mod : data->GetFormArray<RE::BGSMod::Attachment::Mod>()) {
                auto* misc = mod ? mod->GetLooseMod() : nullptr;
                if (!misc) {
                    continue;
                }
                if (className(misc) != "TESObjectMISC" || misc->GetFormType() != RE::ENUM_FORM_ID::kMISC) {
                    return Step::fail(std::format("the loose mod of {:08X} is a {}", mod->GetFormID(), className(misc)));
                }
                ++loose;
            }
            ctx.note("loose mods", std::to_string(loose));
            if (loose == 0) {
                return Step::fail("no mod has a loose mod");
            }

            auto* npc = RE::TESNPC::GetDefaultNPC(nullptr);
            ctx.note("default NPC", std::format("{} {:08X}", className(npc), npc ? npc->GetFormID() : 0));
            if (className(npc) != "TESNPC" || RE::TESNPC::GetDefaultNPC(nullptr) != npc) {
                return Step::fail("GetDefaultNPC gives no TESNPC, or another one the second time");
            }

            auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            const float fromForm = pistol ? pistol->GetShotsPerSecond(nullptr) : -1.0f;
            const float fromData = pistol ? pistol->GetShotsPerSecond(&pistol->weaponData) : -1.0f;
            ctx.note("10mm shots per second", std::format("{} from the form, {} from its instance data", fromForm, fromData));
            if (!(fromForm > 0.1f && fromForm < 100.0f) || std::abs(fromForm - fromData) > 0.0001f) {
                return Step::fail("no rate a pistol has, or two rates");
            }

            for (auto* list : data->GetFormArray<RE::TESLevItem>()) {
                if (!list || list->scriptListCount != 0) {
                    continue;
                }
                list->AddScriptAddedLeveledObject(list, 1, 1, pistol);
                const auto added = list->scriptListCount;
                list->RemoveAllScriptAddedLeveledObjects();
                ctx.note("leveled list", std::format("{:08X}: {} added, {} after the removal", list->GetFormID(), added, list->scriptListCount));
                if (added != 1 || list->scriptListCount != 0 || list->scriptAddedLists) {
                    return Step::fail("the script-added objects are still there");
                }
                return Step::pass();
            }
            return Step::fail("no leveled item list without script-added objects");
        });

    // ExtraDataList::SetCurrentCharge writes the ExtraCharge the list holds, which GetCurrentCharge reads back
    REBENCH_PROBE("ogonly", "extra-charge", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "ExtraDataList::SetCurrentCharge sets the player's ExtraCharge, read directly and through GetCurrentCharge",
        },
        [](Context& ctx) -> Step {
            auto* extra = RE::PlayerCharacter::GetSingleton()->extraList.get();
            if (!extra) {
                return Step::fail("the player has no extra data list");
            }
            std::string answers;
            for (const float charge : { 37.5f, 81.25f }) {
                extra->SetCurrentCharge(charge);
                const auto* stored = static_cast<const RE::ExtraCharge*>(extra->GetByType(RE::EXTRA_DATA_TYPE::kCharge));
                const float read = extra->GetCurrentCharge();
                answers += std::format("{}: stored {}, read {}; ", charge, stored ? stored->charge : -1.0f, read);
                if (!stored || std::abs(stored->charge - charge) > 0.0001f || std::abs(read - charge) > 0.0001f) {
                    ctx.note("charges", answers);
                    return Step::fail("the charge isn't the one set");
                }
            }
            ctx.note("charges", answers);
            return Step::pass();
        });

    // SendHUDMessage::PushHUDMode adds a mode to the HUD menu's modes, PopHUDMode takes it out again
    REBENCH_PROBE("ogonly", "hud-mode", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "SendHUDMessage::PushHUDMode / PopHUDMode add and take out a mode in HUDMenu's hudModes",
        },
        [](Context& ctx) -> Step {
            static const RE::HUDModeType MODE{ "REBenchProbe" };
            const auto hud = RE::UI::GetSingleton()->GetMenu<RE::HUDMenu>();
            if (!hud) {
                return Step::fail("no HUD menu");
            }
            const auto count = [&] {
                return std::ranges::count_if(hud->hudModes, [](const RE::HUDModeType& a_mode) {
                    return a_mode.modeString == MODE.modeString;
                });
            };
            struct Seen
            {
                std::int64_t pushed = -1;
            };
            auto& seen = ctx.state<Seen>();
            if (ctx.step() == 0) {
                ctx.note("before", std::format("{} modes, ours {} times", hud->hudModes.size(), count()));
                RE::SendHUDMessage::PushHUDMode(MODE);
                return Step::next();
            }
            if (seen.pushed < 0) {
                if (count() == 0 && ctx.step() < 30) {
                    return Step::next();
                }
                seen.pushed = count();
                ctx.note("pushed", std::format("{} modes, ours {} times, at frame {}", hud->hudModes.size(), seen.pushed, ctx.step()));
                RE::SendHUDMessage::PopHUDMode(MODE);
                return seen.pushed == 1 ? Step::next() : Step::fail("the mode isn't in the HUD's modes after the push");
            }
            if (count() != 0 && ctx.step() < 58) {
                return Step::next();
            }
            ctx.note("popped", std::format("{} modes, ours {} times", hud->hudModes.size(), count()));
            return count() == 0 ? Step::pass() : Step::fail("the mode is still there after the pop");
        });

    // Textures: BSScaleformExternalTexture holds the renderer's white texture after SetTexture and lets it go on
    // ReleaseTexture; the texture and model databases are the engine's EntryDBs
    REBENCH_PROBE("ogonly", "textures", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSScaleformExternalTexture::SetTexture / ReleaseTexture, BSTextureDB / BSModelDB singletons by RTTI",
        },
        [](Context& ctx) -> Step {
            const auto* textures = RE::BSTextureDB::DBTraits::GetSingleton();
            const auto* models = RE::BSModelDB::DBTraits::GetSingleton();
            ctx.note("databases", std::format("{} / {}", className(textures), className(models)));
            if (!contains(className(textures), "BSTextureDB") || !contains(className(models), "BSModelDB")) {
                return Step::fail("a database singleton isn't its EntryDB");
            }
            // NiTexture::Create(path) can't be called here: it hands the shader resource manager a texture without a stream,
            // whose loader reads the stream and crashes (1.10.163 1071950, VR the same). The texture is the renderer's own.
            const auto* state = RE::BSGraphics::State::GetSingleton();
            RE::NiPointer<RE::NiTexture> texture{ state ? state->defaultTextureWhite.get() : nullptr };
            ctx.note("texture", std::format("{} \"{}\"", className(texture.get()), texture ? texture->name.c_str() : ""));
            if (!texture || !contains(className(texture.get()), "Texture")) {
                return Step::fail("the renderer has no white texture");
            }
            RE::BSScaleformExternalTexture external{};
            external.SetTexture(texture.get());
            const bool held = external.gamebryoTexture.get() == texture.get();
            external.ReleaseTexture();
            const bool released = external.gamebryoTexture.get() == nullptr;
            ctx.note("external texture", std::format("held {}, released {}", held, released));
            return held && released ? Step::pass() : Step::fail("the external texture doesn't hold or let go of the texture");
        });

    namespace
    {
        /**
         * The flag word FO4-CommonLib's setters give, against the game's own setters where the runtime has them
         * (1.10.163 and VR); empty when they agree. 1.10.984 and 1.11.x inline the setters, so they are checked against
         * the word their HUD-alpha code writes.
         */
        std::string checkAlpha(Context& ctx)
        {
            RE::NiPointer<RE::NiAlphaProperty> ours{ new RE::NiAlphaProperty() };
            ours->SetAlphaBlending(true);
            ours->SetSrcBlendMode(RE::NiAlphaProperty::AlphaFunction::kSrcAlpha);
            ours->SetDestBlendMode(RE::NiAlphaProperty::AlphaFunction::kInvSrcAlpha);
            ctx.note("blend from 0xEC", std::format("{:04X}", ours->flags.flags));
            if (ours->flags.flags != 0xED) {
                return "the setters don't give the word the engine writes for that blend (0xED)";
            }
            if (REL::Module::IsNG()) {
                return {};
            }
            RE::NiPointer<RE::NiAlphaProperty> game{ new RE::NiAlphaProperty() };
            using Mode = void (*)(RE::NiAlphaProperty*, std::uint32_t);
            using Flag = void (*)(RE::NiAlphaProperty*, bool);
            const REL::Relocation<Mode> dest{ REL::ID(725249) };
            const REL::Relocation<Mode> src{ REL::ID(976961) };
            const REL::Relocation<Mode> test{ REL::ID(976961), 0x20 };
            const REL::Relocation<Flag> blending{ REL::ID(645586) };
            const REL::Relocation<Flag> testing{ REL::ID(645586), 0x20 };
            for (const std::uint16_t start : { std::uint16_t{ 0 }, std::uint16_t{ 0xFFFF }, std::uint16_t{ 0x5A5A } }) {
                for (std::uint32_t value = 0; value < 16; ++value) {
                    const auto function = static_cast<RE::NiAlphaProperty::AlphaFunction>(value);
                    const auto testFunction = static_cast<RE::NiAlphaProperty::TestFunction>(value & 7);
                    ours->flags.flags = start;
                    game->flags.flags = start;
                    ours->SetDestBlendMode(function);
                    dest(game.get(), value);
                    ours->SetSrcBlendMode(function);
                    src(game.get(), value);
                    ours->SetTestMode(testFunction);
                    test(game.get(), value & 7);
                    ours->SetAlphaBlending((value & 1) != 0);
                    blending(game.get(), (value & 1) != 0);
                    ours->SetAlphaTesting((value & 2) != 0);
                    testing(game.get(), (value & 2) != 0);
                    if (ours->flags.flags != game->flags.flags) {
                        return std::format("from {:04X} with {}: ours {:04X}, the game's {:04X}", start, value, ours->flags.flags, game->flags.flags);
                    }
                }
            }
            ctx.note("against the game's setters", "48 words alike");
            return {};
        }
    }

    // NiAlphaProperty's setters, written in FO4-CommonLib: the same flag bits the game's own setters give
    REBENCH_PROBE("ogonly", "alpha-property", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "NiAlphaProperty's blend and test setters give the engine's own flag words",
        },
        [](Context& ctx) -> Step {
            const auto problem = checkAlpha(ctx);
            return problem.empty() ? Step::pass() : Step::fail(problem);
        });

    // TESObjectLIGH::GenDynamic builds a light on the player; its BSLight is bright where it is, dimmer far away, and dark
    // when it is the light left out. TogglePipBoyLight flips what IsPipboyLightOn says, twice.
    REBENCH_PROBE("ogonly", "light", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 40,
            .description = "TESObjectLIGH::GenDynamic, BSLight::GetLuminanceAtPoint, PlayerCharacter::TogglePipBoyLight against IsPipboyLightOn",
        },
        [](Context& ctx) -> Step {
            struct Seen
            {
                RE::NiPointer<RE::BSLight> light;
                bool wasOn = false;
            };
            auto& seen = ctx.state<Seen>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* parent = player->Get3D();
                RE::TESObjectLIGH* form = nullptr;
                // a plain point light that shines: a color, a radius, and none of off, negative, spot, flicker or pulse
                using Flag = RE::TES_LIGHT_FLAGS;
                for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>()) {
                    if (candidate && candidate->data.radius >= 64 && candidate->data.color.red + candidate->data.color.green + candidate->data.color.blue >= 128 &&
                        candidate->data.flags
                            .none(Flag::kNegative, Flag::kOffByDefault, Flag::kSpotlight, Flag::kSpotShadow, Flag::kFlicker, Flag::kFlickerSlow, Flag::kPulse, Flag::kPulseSlow)) {
                        form = candidate;
                        break;
                    }
                }
                if (!parent || !form) {
                    return Step::fail("no 3D on the player or no light form");
                }
                auto* light = form->GenDynamic(nullptr, parent, true, true, false, &seen.light, 0.0f, true);
                ctx.note("light", std::format("{:08X}: {}, BSLight {}", form->GetFormID(), className(light), className(seen.light.get())));
                if (!light || !seen.light || seen.light->light.get() != light) {
                    return Step::fail("GenDynamic gives no light, or a BSLight of another");
                }
                seen.wasOn = player->IsPipboyLightOn();
                player->TogglePipBoyLight(false);
                return Step::next();
            }
            if (ctx.step() < 10) {
                return Step::next();
            }
            if (ctx.step() == 10) {
                const bool on = player->IsPipboyLightOn();
                ctx.note("Pip-Boy light", std::format("{} then {}", seen.wasOn, on));
                player->TogglePipBoyLight(false);
                if (on == seen.wasOn) {
                    return Step::fail("TogglePipBoyLight didn't turn the light over");
                }
                return Step::next();
            }
            if (ctx.step() < 20) {
                return Step::next();
            }
            if (player->IsPipboyLightOn() != seen.wasOn) {
                return Step::fail("the second TogglePipBoyLight didn't turn it back");
            }
            auto* light = seen.light->light.get();
            // a point near the light, not the light's own: at distance 0 the direction the game divides by is null
            const RE::NiPoint3 at{ light->world.translate.x + 30.0f, light->world.translate.y + 30.0f, light->world.translate.z + 30.0f };
            const RE::NiPoint3 far{ at.x + 100000.0f, at.y, at.z };
            const float near = seen.light->GetLuminanceAtPoint(at, nullptr);
            const float distant = seen.light->GetLuminanceAtPoint(far, nullptr);
            const float excluded = seen.light->GetLuminanceAtPoint(at, light);
            ctx.note("luminance", std::format("{} near the light, {} 100000 away, {} when it is left out", near, distant, excluded));
            // what the game's function reads before it computes (1.10.163 170662), at flat's NiLight offsets (VR's NiLight is
            // laid out otherwise): the hidden bit, the BSLight's byte at 0x17E, the color, radius, dimmer and falloff
            const auto* bsBytes = reinterpret_cast<const std::byte*>(seen.light.get());
            if (!REL::Module::IsVR()) {
                const auto* lightBytes = reinterpret_cast<const std::byte*>(light);
                ctx.note("light state",
                    std::format("flags {:X}, BSLight 17E {}, diffuse {} {} {}, radius {}, dimmer {}",
                        *reinterpret_cast<const std::uint64_t*>(lightBytes + 0x108),
                        static_cast<int>(*reinterpret_cast<const std::uint8_t*>(bsBytes + 0x17E)),
                        *reinterpret_cast<const float*>(lightBytes + 0x12C),
                        *reinterpret_cast<const float*>(lightBytes + 0x130),
                        *reinterpret_cast<const float*>(lightBytes + 0x134),
                        *reinterpret_cast<const float*>(lightBytes + 0x138),
                        *reinterpret_cast<const float*>(lightBytes + 0x144)));
                ctx.note("falloff",
                    std::format("BSLight 170 {}, NiLight 170 {} 174 {} 178 {}",
                        static_cast<int>(*reinterpret_cast<const std::uint8_t*>(bsBytes + 0x170)),
                        *reinterpret_cast<const float*>(lightBytes + 0x170),
                        *reinterpret_cast<const float*>(lightBytes + 0x174),
                        *reinterpret_cast<const float*>(lightBytes + 0x178)));
            }
            // the light's type (BSLight 0x180): types 5 and 6 test the point against the light's volume first and answer 0 outside
            const auto type = *reinterpret_cast<const std::uint32_t*>(bsBytes + 0x180);
            ctx.note("type", std::to_string(type));
            const bool volume = type == 5 || type == 6;
            if (near < 0.0f || distant > near || std::abs(excluded) > 0.0001f || (!volume && !(near > 0.0f && distant < near))) {
                return Step::fail("the luminance doesn't follow the light");
            }
            return Step::pass();
        });

    // hkLifoAllocator::Quit frees what Init set up and hands back the three allocators Init was given
    REBENCH_PROBE("ogonly", "lifo-allocator", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "hkLifoAllocator::Quit on the probe's own allocator: the implementation goes, the three allocators come back",
        },
        [](Context& ctx) -> Step {
            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::fail("the thread has no Havok heap");
            }
            auto* heap = router->heap;
            RE::hkLifoAllocator lifo;
            lifo.Init(heap, heap, heap);
            const bool initialised = lifo.impl != nullptr;
            RE::hkMemoryAllocator* back[3]{};
            lifo.Quit(back);
            ctx.note("after Quit",
                std::format("impl {} (was set {}), allocators {} {} {}",
                    static_cast<void*>(lifo.impl),
                    initialised,
                    static_cast<void*>(back[0]),
                    static_cast<void*>(back[1]),
                    static_cast<void*>(back[2])));
            if (!initialised || lifo.impl || back[0] != heap || back[1] != heap || back[2] != heap) {
                return Step::fail("Quit didn't free the implementation or hand back the allocators");
            }
            return Step::pass();
        });

    // BGSSaveGameBuffer::SaveDataEndian appends to the probe's own buffer: the bytes are there, the position moved on
    REBENCH_PROBE("ogonly", "save-buffer", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BGSSaveGameBuffer::SaveDataEndian writes two values into a buffer of the probe's own, one after the other",
        },
        [](Context& ctx) -> Step {
            const REL::Relocation<std::uintptr_t> vtable{ RE::BGSSaveGameBuffer::VTABLE[0] };
            alignas(8) std::array<std::byte, sizeof(RE::BGSSaveGameBuffer)> storage{};
            *reinterpret_cast<std::uintptr_t*>(storage.data()) = vtable.address();
            auto* buffer = reinterpret_cast<RE::BGSSaveGameBuffer*>(storage.data());
            constexpr std::uint32_t FIRST = 0x12345678;
            constexpr std::uint64_t SECOND = 0x0102030405060708;
            buffer->SaveDataEndian(&FIRST, sizeof(FIRST));
            buffer->SaveDataEndian(&SECOND, sizeof(SECOND));
            std::uint32_t first = 0;
            std::uint64_t second = 0;
            if (buffer->buffer) {
                std::memcpy(&first, buffer->buffer, sizeof(first));
                std::memcpy(&second, static_cast<const std::byte*>(buffer->buffer) + sizeof(first), sizeof(second));
            }
            ctx.note("buffer", std::format("position {}, size {}, {:08X} {:016X}", buffer->bufferPosition, buffer->size, first, second));
            // the buffer the game allocated is left to it: a small leak, once
            if (buffer->bufferPosition != 12 || first != FIRST || second != SECOND) {
                return Step::fail("the values aren't in the buffer one after the other");
            }
            return Step::pass();
        });

    namespace
    {
        /**
         * UIUtils::GetComparisonItems, on the runtimes that have it: the comparison items of the equipped weapon are items
         * of the player's inventory. Empty when they are.
         */
        std::string checkOgVrOnly(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* inventory = player->inventoryList;
            auto* weapon = player->GetEquippedItem(RE::BGSEquipIndex{ 0 }).object;
            auto* bound = weapon ? weapon->As<RE::TESBoundObject>() : nullptr;
            if (!inventory || !bound) {
                return "no inventory, or no weapon equipped";
            }
            RE::UIUtils::ComparisonItems items;
            RE::UIUtils::GetComparisonItems(bound, items);
            for (const auto& entry : items) {
                const auto* item = entry.first;
                const bool inList = item >= inventory->data.data() && item < inventory->data.data() + inventory->data.size();
                if (!inList) {
                    return "a comparison item isn't one of the player's inventory";
                }
            }
            ctx.note("comparison items", std::to_string(items.size()));

            return {};
        }

        /**
         * A fire-and-forget spell on oneself whose effects all last, are plain value modifiers (archetype 0), neither hostile
         * nor detrimental, and have no conditions: a cast must leave an active effect on the target.
         */
        RE::SpellItem* findLastingSelfSpell()
        {
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                // a fire-and-forget spell (1) on oneself (0) of the plain spell type (0)
                if (!candidate || std::to_underlying(candidate->GetSpellType()) != 0 || std::to_underlying(candidate->GetCastingType()) != 1 ||
                    std::to_underlying(candidate->GetDelivery()) != 0 || candidate->listOfEffects.empty()) {
                    continue;
                }
                const bool lasting = std::ranges::all_of(candidate->listOfEffects, [](const RE::EffectItem* a_effect) {
                    const auto* setting = a_effect ? a_effect->effectSetting : nullptr;
                    return setting && a_effect->data.duration >= 10 && !a_effect->conditions.head && !setting->conditions.head &&
                           std::to_underlying(setting->data.archetype.get()) == 0 &&
                           !setting->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kHostile, RE::EffectSetting::EffectSettingData::Flag::kDetrimental);
                });
                if (lasting) {
                    return candidate;
                }
            }
            return nullptr;
        }

        struct CastState
        {
            RE::SpellItem* spell = nullptr;
            std::size_t before = 0;
            std::uint32_t castAt = 0;
        };
    }

    // 1.10.984 and 1.11.x have neither function: there the probe says so and passes without a call. The cast's effect is
    // applied in a later frame. An unarmed player gets the 10mm pistol first (lasting).
    REBENCH_PROBE("ogonly", "og-vr-only", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 340,
            .description = "SpellItem::Cast adds an active effect to the player; GetComparisonItems gives items of the player's inventory (1.10.163 and VR)",
        },
        [](Context& ctx) -> Step {
            if (REL::Module::IsNG()) {
                ctx.note("runtime", "1.10.984 and 1.11.x inline both functions: nothing to call");
                return Step::pass();
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* effects = player->GetActiveEffectList();
            auto& state = ctx.state<CastState>();
            if (!state.spell) {
                constexpr std::uint32_t MOST_EQUIP_FRAMES = 300;
                if (!player->GetEquippedItem(RE::BGSEquipIndex{ 0 }).object && ctx.step() < MOST_EQUIP_FRAMES) {
                    if (ctx.step() == 0) {
                        auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                        player->AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                        RE::ActorEquipManager::GetSingleton()->EquipObject(player, RE::BGSObjectInstance(pistol, nullptr), 0, 1, nullptr, false, false, false, true, false);
                    }
                    return Step::next();
                }
                if (const auto problem = checkOgVrOnly(ctx); !problem.empty()) {
                    return Step::fail(problem);
                }
                state.spell = findLastingSelfSpell();
                if (!state.spell || !effects) {
                    return Step::fail("no lasting self spell, or no active effect list");
                }
                state.before = effects->data.size();
                state.castAt = ctx.step();
                const auto vm = RE::GameVM::GetSingleton()->GetVM();
                const bool cast = state.spell->Cast(player, player, player, vm.get());
                ctx.note("cast", std::format("{:08X}: {}, {} active effects before", state.spell->GetFormID(), cast, state.before));
                return cast ? Step::next() : Step::fail("Cast says it didn't cast");
            }
            if (effects->data.size() > state.before) {
                ctx.note("effect", std::format("{} active effects from frame {}", effects->data.size(), ctx.step() - state.castAt));
                return Step::pass();
            }
            return ctx.step() - state.castAt < 30 ? Step::next() : Step::fail("the cast added no active effect in 30 frames");
        });

    // Handles, range and the cell: the player's handle looks up the player as an Actor and as a reference, the actors
    // in 300 units of the player include it, and the player's weapon answers for its own equip index
    REBENCH_PROBE("ogonly", "lookups", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "LookupReferenceByHandle, ProcessLists::GetActorsWithinRangeOfPoint, TESObjectCELL::GetLandHeight, Actor's ammo and equip-index helpers, IsPlayerThrowingWeapon",
        },
        [](Context& ctx) -> Step {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto handle = player->GetHandle();
            RE::NiPointer<RE::Actor> actor;
            RE::NiPointer<RE::TESObjectREFR> reference;
            const bool foundActor = RE::LookupReferenceByHandle(handle.native_handle(), actor);
            const bool foundReference = RE::LookupReferenceByHandle(handle.native_handle(), reference);
            if (!foundActor || actor.get() != player || !foundReference || reference.get() != player) {
                return Step::fail("the player's handle doesn't look up the player");
            }
            RE::BSScrapArray<RE::NiPointer<RE::Actor>> near;
            RE::ProcessLists::GetSingleton()->GetActorsWithinRangeOfPoint(player->GetPosition(), 300.0f, near);
            const bool hasPlayer = std::ranges::any_of(near, [&](const auto& a_actor) {
                return a_actor.get() == player;
            });
            ctx.note("actors in 300", std::format("{}, the player among them {}", near.size(), hasPlayer));
            if (!hasPlayer) {
                return Step::fail("the actors around the player don't include it");
            }
            float height = 0.0f;
            auto* cell = player->GetParentCell();
            const bool land = cell && cell->GetLandHeight(player->GetPosition(), height);
            ctx.note("land height", land ? std::format("{} (player at z {})", height, player->GetPosition().z) : "none (interior or no land)");
            if (land && std::abs(height - player->GetPosition().z) > 2000.0f) {
                return Step::fail("the land is nowhere near the player");
            }
            ctx.note("throwing", std::format("{}", RE::AttackBlockHandler::IsPlayerThrowingWeapon()));
            const auto equipped = player->GetEquippedItem(RE::BGSEquipIndex{ 0 });
            auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon) {
                return Step::pass("no weapon equipped: the weapon helpers weren't called");
            }
            const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ weapon, equipped.instanceData.get() };
            const auto index = player->GetWeaponEquipIndex(instance);
            const float clip = player->GetAmmoClipPercentage(RE::BGSEquipIndex{ 0 });
            ctx.note("weapon", std::format("{:08X}: equip index {}, clip {}, can throw {}", weapon->GetFormID(), index.index, clip, player->CanThrow(RE::BGSEquipIndex{ 0 })));
            if (index.index != 0 || !(clip >= 0.0f && clip <= 1.0f)) {
                return Step::fail("the equipped weapon isn't at index 0, or its clip isn't a share");
            }
            return Step::pass();
        });

    // Nodes: the player's flattened bone tree finds each bone's index by the node's name and the node by the index, the
    // fade node's bounds merge to a sphere, and a node of the probe's own clones with its name and no parent
    REBENCH_PROBE("ogonly", "bones-and-nodes", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "BSFlattenedBoneTree::GetBoneIndex / GetBoneNode(index) / UpdateBoneArray, BSFadeNode::MergeWorldBounds, NiObject::Clone",
        },
        [](Context& ctx) -> Step {
            auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
            auto* tree = root ? RE::BSUtilities::GetFlattenedBoneTree(root) : nullptr;
            if (className(tree) != "BSFlattenedBoneTree") {
                return Step::fail("no bone tree in the player's 3D");
            }
            tree->UpdateBoneArray();
            const auto count = tree->GetBoneTreeRuntimeData().numTransforms;
            int named = 0;
            for (std::int32_t index = 0; index < count; ++index) {
                auto* node = tree->GetBoneNode(index);
                if (!node || node->name.empty()) {
                    continue;
                }
                if (tree->GetBoneIndex(node->name) != index || root->GetObjectByName(node->name) == nullptr) {
                    return Step::fail(std::format("bone {} \"{}\": its name gives index {}", index, node->GetName(), tree->GetBoneIndex(node->name)));
                }
                ++named;
            }
            ctx.note("bones", std::format("{} of {} found by name both ways", named, count));
            if (named == 0) {
                return Step::fail("no bone has a node");
            }
            if (auto* fade = root->IsFadeNode()) {
                fade->MergeWorldBounds();
                ctx.note("fade node bound", std::format("radius {}", fade->worldBound.fRadius));
                if (!(fade->worldBound.fRadius > 0.0f)) {
                    return Step::fail("the merged bound has no size");
                }
            }
            RE::NiPointer<RE::NiNode> node{ new RE::NiNode(0) };
            node->name = "REBenchClone";
            RE::NiCloningProcess cloning;
            RE::NiPointer<RE::NiObject> clone{ node->Clone(cloning) };
            auto* cloned = clone ? clone->IsNode() : nullptr;
            ctx.note("clone", std::format("{} \"{}\"", className(clone.get()), cloned ? cloned->GetName() : ""));
            if (!cloned || cloned == node.get() || cloned->GetName() != "REBenchClone" || cloned->parent) {
                return Step::fail("the clone isn't a parentless node of the same name");
            }
            return Step::pass();
        });

    // BGSKeywordForm::ClearAllKeywords leaves a form with keywords without any
    REBENCH_PROBE("ogonly", "keywords", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BGSKeywordForm::ClearAllKeywords empties the keywords of a misc item that had some",
        },
        [](Context& ctx) -> Step {
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!misc || misc->GetNumKeywords() == 0) {
                    continue;
                }
                const auto before = misc->GetNumKeywords();
                misc->ClearAllKeywords();
                ctx.note("misc item", std::format("{:08X}: {} keywords, then {}", misc->GetFormID(), before, misc->GetNumKeywords()));
                return misc->GetNumKeywords() == 0 ? Step::pass() : Step::fail("keywords are left");
            }
            return Step::fail("no misc item has keywords");
        });

    namespace
    {
        constexpr std::uint32_t SETTLER = 0x20593; // WorkshopNPC
        constexpr std::uint32_t GHOUL_RACE = 0xEAFB6;
        constexpr std::uint32_t PLACING_FRAMES = 900;

        /**
         * What the game's own condition function answers, by its name in the script function table. NaN without one.
         */
        float askCondition(const std::string_view a_name, RE::TESObjectREFR* a_subject)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && a_name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = a_subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, nullptr, nullptr, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * Where the first direct call in a_function goes when that is outside the game's exe (another plugin's hook): the
         * module that holds the final target, or its address. Empty when the call stays in the exe.
         */
        std::string hookOfFirstCall(const std::uintptr_t a_function)
        {
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; i < 0x20; ++i) {
                if (code[i] != 0xE8) {
                    continue;
                }
                std::int32_t displacement = 0;
                std::memcpy(&displacement, code + i + 1, sizeof(displacement));
                auto target = a_function + i + 5 + displacement;
                const auto text = REL::Module::get().segment(REL::Segment::text);
                if (target >= text.address() && target < text.address() + text.size()) {
                    return {};
                }
                // a branch trampoline: jmp [rip+0] then the address
                const auto* jump = reinterpret_cast<const std::uint8_t*>(target);
                if (jump[0] == 0xFF && jump[1] == 0x25 && jump[2] == 0 && jump[3] == 0 && jump[4] == 0 && jump[5] == 0) {
                    std::memcpy(&target, jump + 6, sizeof(target));
                }
                REX::W32::MEMORY_BASIC_INFORMATION memory{};
                char name[260]{};
                if (REX::W32::VirtualQuery(reinterpret_cast<const void*>(target), &memory, sizeof(memory)) && memory.allocationBase &&
                    REX::W32::GetModuleFileNameA(static_cast<REX::W32::HMODULE>(memory.allocationBase), name, sizeof(name))) {
                    return std::filesystem::path{ name }.filename().string();
                }
                return std::format("{:X}", target);
            }
            return {};
        }

        struct Settler
        {
            RE::ObjectRefHandle handle;
            RE::Actor* actor = nullptr;
            std::uint32_t waited = 0;
            std::uint32_t ready = 0; // the step its AI first ran
            std::string notes;
        };

        /**
         * Places a settler in front of the player on step 0, then waits for its 3D and AI. Empty while it waits.
         */
        std::optional<std::string> placeSettler(Context& ctx, Settler& a_settler)
        {
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 250.0f;
                position.y += std::cos(player.data.angle.z) * 250.0f;
                a_settler.handle = base ? game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>) : RE::ObjectRefHandle{};
                const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return std::string{ "the settler wasn't placed" };
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            a_settler.actor = reference ? reference->As<RE::Actor>() : nullptr;
            const auto* process = a_settler.actor ? a_settler.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && a_settler.actor->Get3D()) {
                if (a_settler.ready == 0) {
                    a_settler.ready = ctx.step();
                }
                return std::string{};
            }
            if (++a_settler.waited > PLACING_FRAMES) {
                return std::string{ "the settler's AI never ran" };
            }
            return std::nullopt;
        }

        Step finishSettler(Context& ctx, Settler& a_settler, Step a_outcome)
        {
            if (const auto reference = a_settler.handle ? a_settler.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            return a_outcome;
        }
    }

    // A placed settler: its process's graph manager, restrained and freed as the GetRestrained condition reads it, given the
    // ghoul race, started in combat with the player through the task queue; the calls with nothing of their own to read
    // (ClearMuzzleFlashes, ReEquipAll, GetOfferBarter, IsActorUsingMagic, Set3DSimple) run and are noted
    REBENCH_PROBE("ogonly", "settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 300,
            .description = "AIProcess::GetAnimationGraphManager, BSAnimationGraphManager::SetActiveGraph, Actor::SetRestrained / SwitchRace / ReEquipAll / GetOfferBarter, "
                           "TaskQueueInterface::QueueActorStartCombat, IsActorUsingMagic, ClearMuzzleFlashes, Set3DSimple",
        },
        [](Context& ctx) -> Step {
            auto& settler = ctx.state<Settler>();
            const auto placed = placeSettler(ctx, settler);
            if (!placed) {
                return Step::next();
            }
            if (!placed->empty()) {
                return finishSettler(ctx, settler, Step::fail(*placed));
            }
            auto* actor = settler.actor;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == settler.ready) {
                RE::BSTSmartPointer<RE::BSAnimationGraphManager> graphs;
                actor->currentProcess->GetAnimationGraphManager(graphs);
                ctx.note("graph manager", className(graphs.get()));
                if (!contains(className(graphs.get()), "BSAnimationGraphManager")) {
                    return finishSettler(ctx, settler, Step::fail("GetAnimationGraphManager gives no graph manager"));
                }
                const auto active = graphs->activeGraph;
                graphs->SetActiveGraph(static_cast<std::int32_t>(active));
                if (graphs->activeGraph != active) {
                    return finishSettler(ctx, settler, Step::fail("SetActiveGraph to the active graph changed it"));
                }
                actor->SetRestrained(true);
                const float restrained = askCondition("GetRestrained", actor);
                actor->SetRestrained(false);
                const float freed = askCondition("GetRestrained", actor);
                ctx.note("GetRestrained", std::format("{} then {}", restrained, freed));
                if (!std::isnan(restrained) && (restrained < 0.5f || freed > 0.5f)) {
                    return finishSettler(ctx, settler, Step::fail("SetRestrained doesn't change what GetRestrained reads"));
                }
                return Step::next();
            }
            // one call a frame from here, so a crash's trail names the call
            const auto at = ctx.step() - settler.ready;
            if (at == 1) {
                actor->currentProcess->ClearMuzzleFlashes();
                return Step::next();
            }
            if (at == 2) {
                actor->ReEquipAll();
                return Step::next();
            }
            if (at == 3) {
                auto* root = actor->Get3D();
                actor->Set3DSimple(root, false);
                ctx.note("Set3DSimple", std::format("3D kept {}", actor->Get3D() == root));
                return actor->Get3D() == root ? Step::next() : finishSettler(ctx, settler, Step::fail("Set3DSimple with the actor's own 3D changed it"));
            }
            if (at == 4) {
                // another plugin may hook GetOfferBarter's first call (the 1.11.240 test install does, and its hook crashes
                // outside dialogue): then the probe names the plugin and leaves the call out
                if (const auto hook = hookOfFirstCall(REL::Relocation<std::uintptr_t>{ REL::VariantID(1482717, 2230005, 0xDE7BB0) }.address()); !hook.empty()) {
                    ctx.note("offers barter", std::format("not called: its first call goes to {}", hook));
                } else {
                    ctx.note("offers barter", std::format("{}", actor->GetOfferBarter()));
                }
                return Step::next();
            }
            if (at == 5) {
                ctx.note("using magic", std::format("{}", RE::CombatUtilities::IsActorUsingMagic(actor)));
                return Step::next();
            }
            if (at == 6) {
                if (auto* ghoul = RE::TESForm::GetFormByID<RE::TESRace>(GHOUL_RACE)) {
                    actor->SwitchRace(ghoul, false, false);
                    ctx.note("race", std::format("{:08X} after SwitchRace to {:08X}", actor->race ? actor->race->GetFormID() : 0, ghoul->GetFormID()));
                    if (actor->race != ghoul) {
                        return finishSettler(ctx, settler, Step::fail("SwitchRace didn't give the race"));
                    }
                }
                RE::TaskQueueInterface::GetSingleton()->QueueActorStartCombat(*actor, *player, false);
                return Step::next();
            }
            if (!actor->IsInActiveCombat()) {
                return ctx.step() < settler.ready + 240 ? Step::next() : finishSettler(ctx, settler, Step::fail("the settler never went into combat"));
            }
            ctx.note("combat", std::format("from frame {} after the queue", ctx.step() - settler.ready));
            return finishSettler(ctx, settler, Step::pass());
        });

    namespace
    {
        /**
         * The functions FO4-CommonLib now writes itself, against the game's own where the runtime has them (1.10.163 and
         * VR), and against what they must answer everywhere. Empty when they agree.
         */
        std::string checkWritten(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* data = RE::TESDataHandler::GetSingleton();
            const bool game = !REL::Module::IsNG();

            RE::BGSListForm* list = nullptr;
            for (auto* candidate : data->GetFormArray<RE::BGSListForm>()) {
                if (candidate && !candidate->arrayOfForms.empty() && candidate->arrayOfForms[0]) {
                    list = candidate;
                    break;
                }
            }
            if (!list || !list->ContainsItem(list->arrayOfForms[0]) || list->ContainsItem(player)) {
                return "ContainsItem doesn't find a list's first form, or finds the player";
            }

            RE::TESForm::FormSortFunc sort;
            auto* pistol = RE::TESForm::GetFormByID(PISTOL);
            auto* race = player->race;
            if (sort(pistol, pistol) != 0 || sort(nullptr, pistol) != -1 || sort(pistol, nullptr) != 1 || sort(pistol, race) != -sort(race, pistol) || sort(pistol, race) == 0) {
                return "FormSortFunc doesn't order as a sort must";
            }

            RE::BGSMod::Attachment::Mod* mod = nullptr;
            for (auto* candidate : data->GetFormArray<RE::BGSMod::Attachment::Mod>()) {
                if (candidate) {
                    mod = candidate;
                    break;
                }
            }
            RE::BGSMod::Attachment::Mod::Data ours{};
            mod->GetData(ours);

            alignas(16) std::array<std::byte, sizeof(RE::hknpClosestHitCollector)> built{};
            new (built.data()) RE::hknpClosestHitCollector();
            ctx.note("collector", className(built.data()));
            if (className(built.data()) != "hknpClosestHitCollector") {
                return "the collector has another vtable";
            }

            const REL::Relocation<RE::msvc::type_info*> type{ RE::RTTI::TESForm };
            const std::string_view name = type->name();
            ctx.note("type_info::name", std::string{ name });
            if (!contains(name, "TESForm")) {
                return "type_info::name doesn't name TESForm";
            }

            if (game) {
                using Contains = bool (*)(RE::BGSListForm*, const RE::TESForm*);
                using Sort = std::int32_t (*)(RE::TESForm::FormSortFunc*, const RE::TESForm*, const RE::TESForm*);
                using GetData = void (*)(const RE::BGSMod::Attachment::Mod*, RE::BGSMod::Attachment::Mod::Data&);
                using InWater = bool (*)(RE::TESObjectREFR*);
                using Construct = void* (*)(void*);
                const REL::Relocation<Contains> contains{ REL::VariantID(688500, 0, 0x252390) };
                const REL::Relocation<Sort> gameSort{ REL::VariantID(705530, 0, 0x5356F0) };
                const REL::Relocation<GetData> getData{ REL::VariantID(33658, 0, 0x4F3C0) };
                const REL::Relocation<InWater> inWater{ REL::VariantID(315318, 0, 0x4C7550) };
                const REL::Relocation<Construct> construct{ REL::VariantID(951692, 0, 0x1FA60), 0x10 };
                int forms = 0;
                for (auto* form : list->arrayOfForms) {
                    if (form && (contains(list, form) != list->ContainsItem(form) || gameSort(&sort, form, race) != sort(form, race))) {
                        return std::format("{:08X}: ContainsItem or FormSortFunc answers otherwise than the game's", form->GetFormID());
                    }
                    ++forms;
                }
                RE::BGSMod::Attachment::Mod::Data theirs{};
                getData(mod, theirs);
                if (std::memcmp(&ours, &theirs, sizeof(ours)) != 0) {
                    return "Mod::GetData fills other data than the game's";
                }
                if (inWater(player) != player->IsInWater()) {
                    return "IsInWater answers otherwise than the game's";
                }
                alignas(16) std::array<std::byte, sizeof(RE::hknpClosestHitCollector)> gameBuilt{};
                construct(gameBuilt.data());
                if (std::memcmp(built.data(), gameBuilt.data(), built.size()) != 0) {
                    return "the collector's fields differ from the game's constructor's";
                }
                ctx.note("against the game's", std::format("{} list forms, Mod {:08X}, IsInWater, the collector: alike", forms, mod->GetFormID()));
            }
            return {};
        }
    }

    // ContainsItem, FormSortFunc, Mod::GetData, IsInWater, the hit collector's constructor and type_info::name, now
    // written in FO4-CommonLib: the game's own answers on 1.10.163 and VR, what they must answer everywhere
    REBENCH_PROBE("ogonly", "written", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description =
                "BGSListForm::ContainsItem, TESForm::FormSortFunc, BGSMod::Attachment::Mod::GetData, TESObjectREFR::IsInWater, hknpClosestHitCollector(), msvc::type_info::name",
        },
        [](Context& ctx) -> Step {
            const auto problem = checkWritten(ctx);
            return problem.empty() ? Step::pass() : Step::fail(problem);
        });

    // More forms and helpers: a book teaches the perk SetPerkToAdd gives it, a message gets the button AddButton adds, the
    // default object table starts as the game's, the extra data's scale is the GetScale condition's, the bone tree finds
    // a node by name, the lifo allocator hands out and takes back blocks; CanPerformAction and UpdateGeomArray are noted
    REBENCH_PROBE("ogonly", "more", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESObjectBOOK::SetPerkToAdd, BGSMessage::AddButton, GetDefaultObjectData, ExtraDataList::GetScale, BSFlattenedBoneTree::GetBoneNode(name), "
                           "hkLifoAllocator block and buffer calls, PlayerControls::CanPerformAction, BSFadeNode::UpdateGeomArray, SettingHandlerMap::SettingUpdated",
        },
        [](Context& ctx) -> Step {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::BGSPerk* perk = nullptr;
            for (auto* candidate : data->GetFormArray<RE::BGSPerk>()) {
                if (candidate) {
                    perk = candidate;
                    break;
                }
            }
            RE::TESObjectBOOK* book = nullptr;
            for (auto* candidate : data->GetFormArray<RE::TESObjectBOOK>()) {
                if (candidate) {
                    book = candidate;
                    break;
                }
            }
            if (!perk || !book) {
                return Step::fail("no perk or no book");
            }
            book->SetPerkToAdd(perk);
            ctx.note("book",
                std::format("{:08X} teaches {:08X}, flags {:X}", book->GetFormID(), book->data.teaches.perk ? book->data.teaches.perk->GetFormID() : 0, book->data.flags));
            if (book->data.teaches.perk != perk) {
                return Step::fail("the book doesn't teach the perk");
            }

            RE::BGSMessage* message = nullptr;
            for (auto* candidate : data->GetFormArray<RE::BGSMessage>()) {
                if (candidate) {
                    message = candidate;
                    break;
                }
            }
            if (message) {
                const auto count = [&] {
                    return std::ranges::distance(message->buttonList.begin(), message->buttonList.end());
                };
                const auto before = count();
                auto* button = new RE::MESSAGEBOX_BUTTON{};
                message->AddButton(button);
                ctx.note("message buttons", std::format("{} then {}", before, count()));
                if (count() != before + 1 || std::find(message->buttonList.begin(), message->buttonList.end(), button) == message->buttonList.end()) {
                    return Step::fail("the button isn't in the message's list");
                }
            }

            const auto defaults = RE::GetDefaultObjectData();
            ctx.note("default objects", std::format("{}, the first \"{}\"", defaults.size(), defaults.empty() || !defaults[0].name ? "" : defaults[0].name));
            if (defaults.empty() || !defaults[0].name || std::string_view{ defaults[0].name } != "UNUSED01") {
                return Step::fail("the default object table doesn't start as the game's");
            }

            const float scale = player->extraList ? player->extraList->GetScale() : -1.0f;
            const float condition = askCondition("GetScale", player);
            ctx.note("scale", std::format("extra data {}, GetScale condition {}", scale, condition));
            if (!std::isnan(condition) && std::abs(scale - condition) > 0.001f) {
                return Step::fail("the extra data's scale isn't the GetScale condition's");
            }

            auto* root = player->Get3D();
            auto* tree = root ? RE::BSUtilities::GetFlattenedBoneTree(root) : nullptr;
            if (className(tree) == "BSFlattenedBoneTree") {
                for (std::int32_t index = 0; index < tree->GetBoneTreeRuntimeData().numTransforms; ++index) {
                    auto* node = tree->GetBoneNode(index);
                    if (node && !node->name.empty()) {
                        if (tree->GetBoneNode(node->name) != node) {
                            return Step::fail(std::format("GetBoneNode(\"{}\") isn't the node of bone {}", node->GetName(), index));
                        }
                        break;
                    }
                }
            }
            if (auto* fade = root ? root->IsFadeNode() : nullptr) {
                ctx.note("UpdateGeomArray(1)", std::format("{}", fade->UpdateGeomArray(1)));
            }
            ctx.note("CanPerformAction(jump)", std::format("{}", RE::PlayerControls::GetSingleton()->CanPerformAction(RE::DEFAULT_OBJECT::kActionJump)));
            if (auto* setting = RE::INISettingCollection::GetSingleton()->GetSetting("uPipboyConstraintTLX:Pipboy")) {
                RE::SettingHandlerMap::SettingUpdated(*setting);
            }

            const auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (!router || !router->heap) {
                return Step::fail("the thread has no Havok heap");
            }
            RE::hkLifoAllocator lifo;
            lifo.Init(router->heap, router->heap, router->heap);
            auto* first = static_cast<std::byte*>(lifo.BlockAlloc(64));
            auto* second = static_cast<std::byte*>(lifo.BlockAlloc(64));
            const bool stacked = first && second == first + 64 && lifo.cur == second + 64;
            lifo.BlockFree(second, 64);
            lifo.BlockFree(first, 64);
            const bool freed = lifo.cur == first;
            std::int32_t size = 128;
            void* buffer = lifo.BufAlloc(size);
            std::int32_t larger = 256;
            buffer = lifo.BufRealloc(buffer, size, larger);
            lifo.BufFree(buffer, larger);
            RE::hkMemoryAllocator* back[3]{};
            lifo.Quit(back);
            ctx.note("lifo", std::format("blocks stacked {}, freed back {}, buffer {} of {}", stacked, freed, buffer != nullptr, larger));
            if (!stacked || !freed || !buffer || larger < 256) {
                return Step::fail("the lifo allocator doesn't hand out and take back in order");
            }
            return Step::pass();
        });

    namespace
    {
        constexpr std::uint32_t STIMPAK = 0x23736;

        struct Placed
        {
            RE::ObjectRefHandle handle;
            bool tried = false;
            std::uint32_t waited = 0;
        };

        RE::NiPointer<RE::TESObjectREFR> placedRef(const Placed& a_placed)
        {
            return a_placed.handle ? a_placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        /**
         * Places a_object a_distance in front of the player and a_height up on the first call, then waits for its 3D and,
         * with a_body, its physics body. Nothing while it waits; an error, or an empty text once it is there.
         */
        std::optional<std::string> placeObject(Context& ctx, Placed& a_placed, RE::TESBoundObject* a_object, const float a_distance, const float a_height, const bool a_body)
        {
            if (!a_placed.tried) {
                a_placed.tried = true;
                if (!a_object) {
                    return std::string{ "nothing to place" };
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * a_distance;
                position.y += std::cos(player.data.angle.z) * a_distance;
                position.z += a_height;
                a_placed.handle = game::placeInWorld(*a_object, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placedRef(a_placed);
                if (!reference) {
                    return std::format("{:08X} wasn't placed", a_object->GetFormID());
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            const auto reference = placedRef(a_placed);
            const auto* root = reference ? reference->Get3D() : nullptr;
            const auto* collision = root && a_body ? RE::bhkUtilFunctions::FindFirstCollisionObject(root) : nullptr;
            if (root && (!a_body || (collision && collision->GetBodyId().value != 0x7FFFFFFF))) {
                return std::string{};
            }
            if (++a_placed.waited > PLACING_FRAMES) {
                return std::format("the placed object has no {} after {} frames", root ? "body" : "3D", PLACING_FRAMES);
            }
            return std::nullopt;
        }

        void removePlaced(Context& ctx, Placed& a_placed)
        {
            if (const auto reference = placedRef(a_placed)) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_placed.handle = {};
        }

        /**
         * Whether the first three rows of a 3x4 Havok matrix are a rotation: unit length and at right angles.
         */
        bool isRotation(const float* a_rows)
        {
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    const float dot = a_rows[i * 4] * a_rows[j * 4] + a_rows[i * 4 + 1] * a_rows[j * 4 + 1] + a_rows[i * 4 + 2] * a_rows[j * 4 + 2];
                    if (std::abs(dot - (i == j ? 1.0f : 0.0f)) > 0.01f) {
                        return false;
                    }
                }
            }
            return true;
        }

        /**
         * Grabs a_reference with the player's spring and checks its world and local points, a new target above the body, a
         * goal rotation, and runs one ApplyAction. Empty when all hold, and the spring stays for the physics to pull with.
         */
        std::string checkSpring(Context& ctx, RE::TESObjectREFR& a_reference)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* root = a_reference.Get3D();
            auto* collision = RE::bhkUtilFunctions::FindFirstCollisionObject(root);
            const auto* cell = player.GetParentCell();
            auto* world = RE::hknpBSWorld::FromBhkWorld(cell ? cell->GetbhkWorld() : nullptr);
            if (!world || !collision) {
                return "no physics world or no collision object";
            }
            if (!player.CreateMouseSpring(&a_reference, RE::PlayerCharacter::GrabbingType::kNormal, 80.0f, root, a_reference.data.location) || player.grabSprings.empty()) {
                player.DestroyMouseSprings();
                return "CreateMouseSpring made no spring";
            }
            auto* action = player.grabSprings[0].get();
            const auto* bytes = reinterpret_cast<const std::byte*>(action);
            const auto inAction = [&](const void* a_pointer) {
                const auto* at = static_cast<const std::byte*>(a_pointer);
                return at >= bytes && at + sizeof(RE::hkVector4f) <= bytes + 0xE0;
            };
            std::string problem;
            ctx.note("spring", std::format("{} on body {:X}, the object's {:X}", className(action), action->bodyId.value, collision->GetBodyId().value));
            auto* target = action->GetWorldPosition();
            auto* local = action->GetLocalPosition();
            if (className(action) != "hknpBSMouseSpringAction" || action->bodyId.value != collision->GetBodyId().value) {
                problem = "the grab spring isn't a mouse spring action on the object's body";
            } else if (!inAction(target) || !inAction(local) || target == local) {
                problem = "GetWorldPosition / GetLocalPosition point outside the action, or at one place";
            }
            if (problem.empty()) {
                RE::hkVector4f goal{ target->x, target->y, target->z + 0.7f, 0.0f };
                action->SetWorldPosition(goal);
                const auto* moved = action->GetWorldPosition();
                ctx.note("target", std::format("({:.3f} {:.3f} {:.3f}) after SetWorldPosition to z {:.3f}", moved->x, moved->y, moved->z, goal.z));
                if (std::abs(moved->x - goal.x) > 0.0001f || std::abs(moved->y - goal.y) > 0.0001f || std::abs(moved->z - goal.z) > 0.0001f) {
                    problem = "GetWorldPosition doesn't give what SetWorldPosition set";
                }
            }
            if (problem.empty()) {
                alignas(16) float identity[12]{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
                alignas(16) float transform[16]{ 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
                std::memset(action->goalRotation, 0, sizeof(action->goalRotation));
                action->SetGoalRotation(identity, transform);
                float goal[12]{};
                std::memcpy(goal, action->goalRotation, sizeof(goal));
                ctx.note("goal rotation",
                    std::format("{:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f} / {:.3f} {:.3f} {:.3f}",
                        goal[0],
                        goal[1],
                        goal[2],
                        goal[4],
                        goal[5],
                        goal[6],
                        goal[8],
                        goal[9],
                        goal[10]));
                if (!isRotation(goal)) {
                    problem = "SetGoalRotation of two rotations gives no rotation";
                }
            }
            if (problem.empty()) {
                // the action's virtual applyAction (slot 6) is a thunk that calls ApplyAction(..., true): the physics step runs it
                const REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::hknpBSMouseSpringAction[0] };
                const REL::Relocation<std::uintptr_t> apply{ REL::VariantID(40673, 2278520, 0x1E4AA30) };
                const auto thunk = reinterpret_cast<const std::uintptr_t*>(vtable.address())[6];
                if (!callsWithin(thunk, apply.address())) {
                    problem = "the action's applyAction doesn't call ApplyAction";
                } else {
                    RE::hkVector4f before;
                    RE::hkVector4f after;
                    collision->GetLinearVelocity(before);
                    action->ApplyAction(world, 1.0f / 60.0f, true);
                    collision->GetLinearVelocity(after);
                    ctx.note("velocity z", std::format("{:.3f} before one ApplyAction, {:.3f} after", before.z, after.z));
                    return {};
                }
            }
            player.DestroyMouseSprings();
            return problem;
        }
    }

    // hknpBSMouseSpringAction on the spring the player's grab makes: what its setters set the getters give, its ApplyAction
    // is the action's own virtual, and with the target set above the body the physics steps pull it up
    REBENCH_PROBE("ogonly", "mouse-spring", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 100,
            .description = "hknpBSMouseSpringAction::GetWorldPosition / GetLocalPosition / SetWorldPosition / SetGoalRotation / ApplyAction on the player's grab spring",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t RISE_FRAMES = 90;
            struct SpringState
            {
                Placed placed;
                std::uint32_t grabbed = 0; // the step the spring was made
                float startZ = 0.0f;
            };
            auto& state = ctx.state<SpringState>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto finish = [&](Step a_outcome) {
                if (state.grabbed != 0) {
                    player.DestroyMouseSprings();
                }
                removePlaced(ctx, state.placed);
                return a_outcome;
            };
            const auto ready = placeObject(ctx, state.placed, RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK), 80.0f, 90.0f, true);
            if (!ready) {
                return Step::next();
            }
            if (!ready->empty()) {
                return finish(Step::fail(*ready));
            }
            const auto reference = placedRef(state.placed);
            const float z = reference->Get3D()->world.translate.z;
            if (state.grabbed == 0) {
                state.startZ = z;
                if (const auto problem = checkSpring(ctx, *reference); !problem.empty()) {
                    return finish(Step::fail(problem));
                }
                state.grabbed = ctx.step();
                return Step::next();
            }
            // the target is 0.7 Havok units (49 game units) above where the body was
            if (z > state.startZ + 20.0f) {
                ctx.note("rise", std::format("{:.1f} to {:.1f} in {} frames", state.startZ, z, ctx.step() - state.grabbed));
                return finish(Step::pass());
            }
            if (ctx.step() < state.grabbed + RISE_FRAMES) {
                return Step::next();
            }
            ctx.note("rise", std::format("{:.1f} to {:.1f} in {} frames", state.startZ, z, RISE_FRAMES));
            return finish(Step::fail("the spring didn't pull the body up to its new target"));
        });

    namespace
    {
        constexpr std::uint32_t PROCESS_TYPE_OWN = 4; // the engine works out the actor's process type itself

        /**
         * The vanilla power armor frame: the furniture with the FurnitureTypePowerArmor keyword.
         */
        RE::TESFurniture* findFrame()
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            RE::BGSKeyword* keyword = nullptr;
            for (auto* candidate : data->GetFormArray<RE::BGSKeyword>()) {
                const char* name = candidate ? candidate->GetFormEditorID() : nullptr;
                if (name && std::string_view{ name } == "FurnitureTypePowerArmor") {
                    keyword = candidate;
                    break;
                }
            }
            for (auto* furniture : data->GetFormArray<RE::TESFurniture>()) {
                if (furniture && keyword && furniture->HasKeyword(keyword)) {
                    return furniture;
                }
            }
            return nullptr;
        }

        struct ArmorState
        {
            Settler settler;
            Placed frame;
            std::uint32_t entered = 0; // the step SwitchToPowerArmor ran
            std::uint32_t inside = 0; // the step the settler was first in power armor
            std::optional<std::string> wrong;
        };

        /**
         * The mods on the frame the actor wears, by its stack's instance data; -1 without the frame in his inventory.
         */
        std::int64_t frameMods(RE::Actor& a_actor)
        {
            const auto* frame = RE::PowerArmor::GetPowerArmorArmorObject(a_actor, false);
            const auto* item = frame ? a_actor.GetInventoryItem(frame) : nullptr;
            for (const auto* stack = item ? item->stackData.get() : nullptr; stack; stack = stack->nextStack.get()) {
                if (stack->IsEquipped() && stack->extra) {
                    auto* mods = stack->extra->GetByType<RE::BGSObjectInstanceExtra>();
                    return mods ? mods->GetNumMods(false) : 0;
                }
            }
            return -1;
        }

        /**
         * The battery's mod put on the frame he wears and taken off, and the frame put on anew: still worn, still in power armor.
         */
        std::optional<std::string> checkFrame(Context& ctx, RE::Actor& a_actor)
        {
            RE::PowerArmor::AddRemoveBatteryMod(a_actor, false);
            const auto without = frameMods(a_actor);
            RE::PowerArmor::AddRemoveBatteryMod(a_actor, true);
            const auto with = frameMods(a_actor);
            RE::PowerArmor::AddRemoveBatteryMod(a_actor, false);
            const auto again = frameMods(a_actor);
            RE::PowerArmor::ReEquipArmor(a_actor);
            const auto anew = frameMods(a_actor);
            const bool inside = RE::PowerArmor::ActorInPowerArmor(a_actor);
            ctx.note("the frame's mods",
                std::format("{} without the battery's, {} with it, {} without again; {} put on anew, in power armor {}", without, with, again, anew, inside));
            if (without < 0 || with != without + 1 || again != without) {
                return "AddRemoveBatteryMod didn't put one mod on the frame and take it off";
            }
            return anew == again && inside ? std::nullopt : std::optional<std::string>("ReEquipArmor didn't leave the frame worn as it was");
        }

        Step finishArmor(Context& ctx, ArmorState& a_state, Step a_outcome)
        {
            removePlaced(ctx, a_state.frame);
            return finishSettler(ctx, a_state.settler, std::move(a_outcome));
        }
    }

    // PowerArmor::SwitchToPowerArmor puts a settler of the probe's own into a frame it placed, which ActorInPowerArmor then
    // says; SwitchFromPowerArmorFurnitureLoaded takes it out again
    REBENCH_PROBE("ogonly", "power-armor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 700,
            .description = "PowerArmor::SwitchToPowerArmor / SwitchFromPowerArmorFurnitureLoaded on a placed settler and frame, against ActorInPowerArmor",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t WAIT = 300;
            auto& state = ctx.state<ArmorState>();
            const auto settler = placeSettler(ctx, state.settler);
            // the frame's 3D goes once the settler is in it: wait for it only before the switch
            const auto frame = state.entered == 0 ? placeObject(ctx, state.frame, findFrame(), 150.0f, 0.0f, false) : std::optional<std::string>{ "" };
            if (settler && !settler->empty()) {
                return finishArmor(ctx, state, Step::fail(*settler));
            }
            if (frame && !frame->empty()) {
                return finishArmor(ctx, state, Step::fail(*frame));
            }
            if (!settler || !frame) {
                return Step::next();
            }
            auto* actor = state.settler.actor;
            if (state.entered == 0) {
                state.entered = ctx.step();
                const auto reference = placedRef(state.frame);
                ctx.note("frame",
                    std::format("{:08X} at ({:.0f} {:.0f} {:.0f})",
                        reference->GetObjectReference()->GetFormID(),
                        reference->data.location.x,
                        reference->data.location.y,
                        reference->data.location.z));
                const bool switched = RE::PowerArmor::SwitchToPowerArmor(*actor, reference.get(), false);
                ctx.note("SwitchToPowerArmor", std::format("{}, in power armor {}", switched, RE::PowerArmor::ActorInPowerArmor(*actor)));
                return Step::next();
            }
            if (state.inside == 0) {
                if (!RE::PowerArmor::ActorInPowerArmor(*actor)) {
                    return ctx.step() < state.entered + WAIT ? Step::next() : finishArmor(ctx, state, Step::fail("the settler never was in power armor"));
                }
                state.inside = ctx.step();
                ctx.note("in power armor", std::format("from frame {} after the switch", state.inside - state.entered));
                state.wrong = checkFrame(ctx, *actor);
                RE::PowerArmor::SwitchFromPowerArmorFurnitureLoaded(*actor, PROCESS_TYPE_OWN);
                return Step::next();
            }
            if (RE::PowerArmor::ActorInPowerArmor(*actor)) {
                return ctx.step() < state.inside + WAIT ? Step::next() : finishArmor(ctx, state, Step::fail("the settler is still in power armor"));
            }
            ctx.note("out of power armor", std::format("from frame {} after the switch back", ctx.step() - state.inside));
            return finishArmor(ctx, state, state.wrong ? Step::fail(*state.wrong) : Step::pass());
        });

    // The ID members VRCodeMatches reads resolve on every runtime: each Ni function is in its class's vtable, the dynamic
    // compound shape's constructor loads its vtable, and on VR VRCodeMatches finds the code it expects
    REBENCH_PROBE("ogonly", "code-ids", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSGeometry / NiAVObject / NiNode / hknp* ID members: in their class's vtable or loading it; VRCodeMatches on VR",
        },
        [](Context& ctx) -> Step {
            const std::array<std::pair<const char*, bool>, 5> found{ {
                { "BSGeometry::UpdateWorldData", inVtable(vtableOf(RE::VTABLE::BSGeometry[0]), RE::BSGeometry::UpdateWorldDataID.address()) },
                { "NiAVObject::GetObjectByName", inVtable(vtableOf(RE::VTABLE::NiAVObject[0]), RE::NiAVObject::GetObjectByNameID.address()) },
                { "NiAVObject::UpdateWorldData", inVtable(vtableOf(RE::VTABLE::NiAVObject[0]), RE::NiAVObject::UpdateWorldDataID.address()) },
                { "NiNode::GetObjectByName", inVtable(vtableOf(RE::VTABLE::NiNode[0]), RE::NiNode::GetObjectByNameID.address()) },
                { "hknpDynamicCompoundShape constructor", loadsVtable(RE::hknpDynamicCompoundShape::ConstructorID.address(), vtableOf(RE::VTABLE::hknpDynamicCompoundShape[0])) },
            } };
            std::string missing;
            for (const auto& [name, ok] : found) {
                if (!ok) {
                    missing += std::format("{}; ", name);
                }
            }
            const bool others =
                RE::hknpCompoundShapeCinfo::ConstructorID.address() && RE::hknpDynamicCompoundShape::UpdateInstancesID.address() && RE::hknpShapeInstance::SetTransformID.address();
            ctx.note("vtables", missing.empty() ? "all five found" : missing);
            if (!missing.empty() || !others) {
                return Step::fail(missing.empty() ? "an hknp ID member has no address" : "not where the class has it: " + missing);
            }
            if (REL::Module::IsVR()) {
                const bool matches = RE::BSGeometry::VRCodeMatches() && RE::NiAVObject::VRCodeMatches() && RE::NiNode::VRCodeMatches() &&
                                     RE::hknpCompoundShapeCinfo::VRCodeMatches() && RE::hknpDynamicCompoundShape::VRCodeMatches() && RE::hknpShapeInstance::VRCodeMatches();
                ctx.note("VRCodeMatches", std::format("{}", matches));
                if (!matches) {
                    return Step::fail("a VRCodeMatches doesn't find its code");
                }
            }
            return Step::pass();
        });
}
