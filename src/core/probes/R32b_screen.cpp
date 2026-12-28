// Round 32 (R32), second batch, the screen and magic: the image space effects and their shaders, the menus that are open when the
// probe runs, the HUD's data, and the effects of spells and drugs on a settler of the probe's own.

#include <set>

#include "RE/Bethesda/ActiveEffect.h"
#include "RE/Bethesda/BSImagespaceShader.h"
#include "RE/Bethesda/HUDComponents.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/ImageSpaceEffect.h"
#include "RE/Bethesda/ImageSpaceManager.h"
#include "RE/Bethesda/MagicCaster.h"
#include "RE/Bethesda/MagicItems.h"

#include "core/probes/R32_common.h"

namespace re_bench::probe::r32b_screen
{
    namespace
    {
        using namespace r32_common;

        bool isAmount(const float a_value)
        {
            return std::isfinite(a_value) && a_value >= 0.0F;
        }

        /**
         * The whole object a_part is a base of: a vtable's locator, in front of it, says how far the part is inside it.
         */
        const void* wholeOf(const void* a_part)
        {
            const auto* table = *static_cast<const std::uintptr_t* const*>(a_part);
            const auto* locator = reinterpret_cast<const std::uint32_t*>(table[-1]);
            return static_cast<const std::uint8_t*>(a_part) - locator[1];
        }

        /**
         * A shader of the image space, so placed that its members are where 1.10.163's layout has them: from 1.10.984 on BSShader is
         * 0x78 larger, and all that follows it lies that much further. Only its own members may be read through this.
         */
        const RE::BSImagespaceShader& shaderOf(const void* a_whole)
        {
            const bool isLarger = re::runtimeIndex() == 1 || re::runtimeIndex() == 2;
            return *reinterpret_cast<const RE::BSImagespaceShader*>(static_cast<const std::uint8_t*>(a_whole) + (isLarger ? 0x78 : 0));
        }

        /**
         * That a text is one of the exe's own literals, printable and ended.
         */
        void literal(Tally& a_tally, const char* a_text, const std::string_view a_member)
        {
            if (!a_text) {
                return;
            }
            const bool isOwn = d_common::moduleOf(a_text) == "game";
            const std::string_view text(a_text, isOwn ? strnlen(a_text, 128) : 0);
            a_tally.that(isOwn && !text.empty() && text.size() < 128 &&
                             std::ranges::all_of(text,
                                 [](const char a_one) {
                                     return a_one >= ' ' && a_one <= '~';
                                 }),
                a_member,
                [&] {
                    return isOwn ? std::string(text) : std::string("not in the exe");
                });
        }

        /**
         * A shader of the image space: its names are the exe's own texts.
         */
        void imageShader(Tally& a_tally, const RE::BSImagespaceShader& a_shader, const std::string& a_class)
        {
            literal(a_tally, a_shader.techniqueName, "BSImagespaceShader::techniqueName");
            literal(a_tally, a_shader.shaderFileName, "BSImagespaceShader::shaderFileName");
            const auto names = [&](const RE::BSTArray<const char*>& a_names, const std::string_view a_member) {
                a_tally.that(a_names.size() < 64, a_member, [&] {
                    return std::to_string(a_names.size());
                });
                for (std::uint32_t i = 0; i < a_names.size() && i < 64; ++i) {
                    literal(a_tally, a_names[i], a_member);
                }
            };
            names(a_shader.vertexConstantNames, "BSImagespaceShader::vertexConstantNames");
            names(a_shader.pixelConstantNames, "BSImagespaceShader::pixelConstantNames");
            names(a_shader.textureNames, "BSImagespaceShader::textureNames");
            names(a_shader.unorderedAccessNames, "BSImagespaceShader::unorderedAccessNames");
            const auto light = [&](const RE::BSShadowFrustumLight* a_light) {
                a_tally.isA(a_light, { "Light" }, a_class + "::light");
            };
            if (a_class == "BSImagespaceShaderVLSScatterAccum") {
                light(static_cast<const RE::BSImagespaceShaderVLSScatterAccum&>(a_shader).light);
            } else if (a_class == "BSImagespaceShaderVLSSliceScatterRay") {
                light(static_cast<const RE::BSImagespaceShaderVLSSliceScatterRay&>(a_shader).light);
            } else if (a_class == "BSImagespaceShaderVLSSliceCoord") {
                light(static_cast<const RE::BSImagespaceShaderVLSSliceCoord&>(a_shader).light);
            } else if (a_class == "BSImagespaceShaderVLSSliceInterp") {
                light(static_cast<const RE::BSImagespaceShaderVLSSliceInterp&>(a_shader).light);
            } else if (a_class == "BSImagespaceShaderVLSSliceStencil") {
                light(static_cast<const RE::BSImagespaceShaderVLSSliceStencil&>(a_shader).light);
            } else if (a_class == "BSImagespaceShaderLensFlare") {
                const auto& own = static_cast<const RE::BSImagespaceShaderLensFlare&>(a_shader);
                a_tally.that(std::isfinite(own.angle) && std::isfinite(own.alignment), "BSImagespaceShaderLensFlare::angle");
            }
        }

        void imageEffect(Tally& a_tally, const void* a_effect, const std::string& a_class)
        {
            if (a_class == "ImageSpaceEffectScalableAmbientObscurance") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectScalableAmbientObscurance*>(a_effect);
                a_tally.isFlag(own.editorMode, a_class + "::editorMode");
            } else if (a_class == "ImageSpaceEffectScalableAmbientObscuranceCS") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectScalableAmbientObscuranceCS*>(a_effect);
                a_tally.isFlag(own.editorMode, a_class + "::editorMode");
                a_tally.isFlag(own.depthBufferRendering, a_class + "::depthBufferRendering");
                a_tally.that(isAmount(own.previousDynamicWidthRatio) && own.previousDynamicWidthRatio <= 4.0F, a_class + "::previousDynamicWidthRatio", [&] {
                    return std::to_string(own.previousDynamicWidthRatio);
                });
            } else if (a_class == "ImageSpaceEffectBlur") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectBlur*>(a_effect);
                a_tally.that(own.radius > 0 && own.radius < 64, a_class + "::radius", [&] {
                    return std::to_string(own.radius);
                });
                a_tally.isFlag(own.brightPass, a_class + "::brightPass");
                a_tally.isFlag(own.hdrPass, a_class + "::hdrPass");
                a_tally.isFlag(own.computeShader, a_class + "::computeShader");
            } else if (a_class == "ImageSpaceEffectBlurCS") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectBlurCS*>(a_effect);
                a_tally.that(own.radius > 0 && own.radius < 64, a_class + "::radius", [&] {
                    return std::to_string(own.radius);
                });
                a_tally.isFlag(own.brightPass, a_class + "::brightPass");
                a_tally.isFlag(own.hdrPass, a_class + "::hdrPass");
            } else if (a_class == "ImageSpaceEffectNoise") {
                a_tally.isFlag(static_cast<const RE::ImageSpaceEffectNoise*>(a_effect)->loaded, a_class + "::loaded");
            } else if (a_class == "ImageSpaceEffectVatsTarget") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectVatsTarget*>(a_effect);
                a_tally.isA(own.effectsTexture.get(), { "Texture" }, a_class + "::effectsTexture");
                a_tally.isA(own.vScanTexture.get(), { "Texture" }, a_class + "::vScanTexture");
            } else if (a_class == "ImageSpaceEffectWaterDisplacement") {
                const auto& own = *static_cast<const RE::ImageSpaceEffectWaterDisplacement*>(a_effect);
                a_tally.isA(own.partialScreenTriShape.get(), { "TriShape" }, a_class + "::partialScreenTriShape");
                a_tally.that(isAmount(own.timeBetweenRipples) && isAmount(own.timeBetweenSimulations) && own.timeSinceLastSimulation < 3600.0F,
                    a_class + "::timeBetweenRipples",
                    [&] {
                        return std::format("{}, simulations {}", own.timeBetweenRipples, own.timeBetweenSimulations);
                    });
            }
        }

        /**
         * The effects of the image space's manager, and those each of them is made of.
         */
        Step imageSpace(Context& ctx)
        {
            const auto* manager = RE::ImageSpaceManager::GetSingleton();
            if (!manager) {
                return Step::fail("no ImageSpaceManager");
            }
            Tally tally;
            std::set<const void*> seen;
            std::set<std::string> kinds;
            const std::function<void(const RE::ImageSpaceEffect*)> read = [&](const RE::ImageSpaceEffect* a_effect) {
                if (!a_effect || !seen.insert(a_effect).second) {
                    return;
                }
                const auto name = className(a_effect);
                kinds.insert(name);
                const auto* whole = wholeOf(a_effect);
                if (name.starts_with("BSImagespaceShader")) {
                    imageShader(tally, shaderOf(whole), name);
                } else {
                    imageEffect(tally, whole, name);
                }
                for (std::uint16_t i = 0; i < a_effect->effectList.size(); ++i) {
                    read(a_effect->effectList[i]);
                }
            };
            const auto& effects = manager->effectList;
            for (std::uint16_t i = 0; i < effects.size(); ++i) {
                read(effects[i]);
            }
            ctx.note("effects", std::format("{} of {} classes", seen.size(), kinds.size()));
            return tally.result(ctx);
        }

        /**
         * One open menu, by its class.
         */
        void menu(Tally& a_tally, const void* a_menu, const std::string& a_class)
        {
            const auto target = [&](const auto& a_pointer, const std::string& a_member) {
                a_tally.isA(a_pointer.get(), { "BSGFx" }, a_class + "::" + a_member);
            };
            const auto flag = [&](const bool& a_flag, const std::string& a_member) {
                a_tally.isFlag(a_flag, a_class + "::" + a_member);
            };
            if (a_class == "SleepWaitMenu") {
                const auto& own = *static_cast<const RE::SleepWaitMenu*>(a_menu);
                target(own.background, "background");
                flag(own.sleeping, "sleeping");
                flag(own.resting, "resting");
                flag(own.pauseUpdate, "pauseUpdate");
                a_tally.that(isAmount(own.elapsedRestingSeconds), a_class + "::elapsedRestingSeconds");
            } else if (a_class == "LevelUpMenu") {
                const auto& own = *static_cast<const RE::LevelUpMenu*>(a_menu);
                target(own.perkInfo, "perkInfo");
                target(own.selectionRect, "selectionRect");
                target(own.xpMeter, "xpMeter");
                flag(own.texturesRegistered, "texturesRegistered");
                flag(own.fromPipboy, "fromPipboy");
                flag(own.perkAdded, "perkAdded");
            } else if (a_class == "FaderMenu") {
                const auto& own = *static_cast<const RE::FaderMenu*>(a_menu);
                target(own.fadeRect, "fadeRect");
                target(own.spinnerIcon, "spinnerIcon");
                flag(own.fadeIsVisible, "fadeIsVisible");
                flag(own.fadeIsBlack, "fadeIsBlack");
                flag(own.fadeIsActive, "fadeIsActive");
                flag(own.remainVisible, "remainVisible");
                flag(own.blockPlayerInput, "blockPlayerInput");
            } else if (a_class == "VignetteMenu") {
                flag(static_cast<const RE::VignetteMenu*>(a_menu)->closing, "closing");
            } else if (a_class == "FavoritesMenu") {
                const auto& own = *static_cast<const RE::FavoritesMenu*>(a_menu);
                for (const auto& clip : own.entryClips) {
                    target(clip, "entryClips");
                }
            } else if (a_class == "ButtonBarMenu") {
                const auto& own = *static_cast<const RE::ButtonBarMenu*>(a_menu);
                target(own.messageHolder, "messageHolder");
                flag(own.queueCollectGarbage, "queueCollectGarbage");
            } else if (a_class == "CookingMenu") {
                const auto& own = *static_cast<const RE::CookingMenu*>(a_menu);
                for (const auto* recipe : own.availableRecipes) {
                    a_tally.isA(recipe, { "BGSConstructibleObject" }, a_class + "::availableRecipes");
                }
                flag(own.filledModSlots, "filledModSlots");
                flag(own.selectedValidRecipe, "selectedValidRecipe");
            } else if (a_class == "RobotModMenu") {
                const auto& own = *static_cast<const RE::RobotModMenu*>(a_menu);
                a_tally.isA(own.robotWorkbenchRef.get(), { "TESObjectREFR" }, a_class + "::robotWorkbenchRef");
                flag(own.headTracking, "headTracking");
                flag(own.botInitialized, "botInitialized");
                flag(own.baseBotBuilt, "baseBotBuilt");
            } else if (a_class == "PromptMenu") {
                const auto& own = *static_cast<const RE::PromptMenu*>(a_menu);
                flag(own.timerRunning, "timerRunning");
                a_tally.that(std::isfinite(own.timeLeft) && isAmount(own.duration), a_class + "::timeLeft", [&] {
                    return std::format("{} of {}", own.timeLeft, own.duration);
                });
            } else if (a_class == "BookMenu") {
                const auto& own = *static_cast<const RE::BookMenu*>(a_menu);
#ifndef ENABLE_FALLOUT_VR
                a_tally.isA(own.textGeometry.get(), { "TriShape", "Geometry" }, a_class + "::textGeometry");
#endif
                flag(own.closeMenu, "closeMenu");
                flag(own.note, "note");
                flag(own.bookInitialized, "bookInitialized");
            } else if (a_class == "ScopeMenu") {
                flag(static_cast<const RE::ScopeMenu*>(a_menu)->wasInThirdPerson, "wasInThirdPerson");
            } else if (a_class == "GenericMenu") {
                flag(static_cast<const RE::GenericMenu*>(a_menu)->initGeometry, "initGeometry");
            } else if (a_class == "CreditsMenu") {
                const auto& own = *static_cast<const RE::CreditsMenu*>(a_menu);
                target(own.creditsContainer, "creditsContainer");
                target(own.background, "background");
            } else if (a_class == "VATSMenu") {
                a_tally.isA(static_cast<const RE::VATSMenu*>(a_menu)->vatsMenuObject.get(), { "VatsMenuObj" }, a_class + "::vatsMenuObject");
            }
        }

        /**
         * Whatever is open at the moment: run it by name with a menu on the screen.
         */
        Step openMenus(Context& ctx)
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return Step::fail("no UI");
            }
            Tally tally;
            std::string names;
            const RE::BSAutoReadLock guard(RE::UI::GetMenuStackRWLock());
            for (const auto& pointer : ui->menuStack) {
                const auto* one = pointer.get();
                const auto name = className(one);
                names += (names.empty() ? "" : ", ") + name;
                if (one) {
                    menu(tally, wholeOf(one), name);
                }
            }
            ctx.note("open", names);
            return tally.result(ctx);
        }

        /**
         * The members of an effect at work, by its class.
         */
        void activeEffect(Tally& a_tally, const RE::ActiveEffect* a_effect)
        {
            const auto name = className(a_effect);
            if (name == "AccumulatingValueModifierEffect") {
                const auto& own = *static_cast<const RE::AccumulatingValueModifierEffect*>(a_effect);
                a_tally.that(isAmount(own.accumulated) && own.accumulated <= own.maxMagnitude + 0.01F, name + "::accumulated", [&] {
                    return std::format("{} of {}", own.accumulated, own.maxMagnitude);
                });
                a_tally.that(own.effect && common::fEqual(own.maxMagnitude, own.effect->data.magnitude), name + "::maxMagnitude", [&] {
                    return std::format("{}, the effect item's is {}", own.maxMagnitude, own.effect ? own.effect->data.magnitude : -1.0F);
                });
            } else if (name == "CloakEffect") {
                const auto next = static_cast<const RE::CloakEffect*>(a_effect)->nextCheckTime;
                const auto now = GetTickCount64();
                a_tally.that(next <= now + 60000, name + "::nextCheckTime", [&] {
                    return std::format("{}, it is {}", next, now);
                });
            } else if (name == "DisguiseEffect") {
                const auto state = static_cast<const RE::DisguiseEffect*>(a_effect)->state;
                a_tally.that(state >= 0 && state < 8, name + "::state", [&] {
                    return std::to_string(state);
                });
            } else if (name == "EnhanceWeaponEffect") {
                const auto* value = static_cast<const RE::EnhanceWeaponEffect*>(a_effect)->secondaryActorValue;
                a_tally.isA(value, { "ActorValueInfo" }, name + "::secondaryActorValue");
            } else if (name == "GuideEffect") {
                a_tally.that(static_cast<const RE::GuideEffect*>(a_effect)->hazards.size() < 1000, name + "::hazards");
            } else if (name == "JetpackEffect") {
                const auto& own = *static_cast<const RE::JetpackEffect*>(a_effect);
                a_tally.isFlag(own.jetpackActive, name + "::jetpackActive");
                a_tally.that(std::isfinite(own.velocityModAccumulated) && std::isfinite(own.jetpackTime), name + "::velocityModAccumulated");
            } else if (name == "StimpakEffect") {
                a_tally.isFlag(static_cast<const RE::StimpakEffect*>(a_effect)->essentialTeammate, name + "::essentialTeammate");
            } else if (name.starts_with("Cure") && name.ends_with("Effect")) {
                const auto& own = *static_cast<const RE::CureEffect*>(a_effect);
                a_tally.that(own.spellType >= -1 && own.spellType < 32, "CureEffect::spellType", [&] {
                    return std::format("{}, type {}", own.spellType, own.cureType);
                });
            }
        }

        struct Cast
        {
            RE::ObjectRefHandle settler;
            std::vector<RE::MagicItem*> items;
            std::size_t next = 0;
            std::uint32_t since = 0;
            std::set<std::string> met;
            Tally tally;
        };

        /**
         * One spell or drug for each kind of effect that changes only the one it is cast on.
         */
        std::vector<RE::MagicItem*> harmlessItems()
        {
            using Kind_t = RE::EffectArchetypes::ArchetypeID;
            const std::set<Kind_t> wanted = {
                Kind_t::kAccumulatingMagnitude,
                Kind_t::kCloak,
                Kind_t::kCureAddiction,
                Kind_t::kCureDisease,
                Kind_t::kCurePoison,
                Kind_t::kDisguise,
                Kind_t::kEnhanceWeapon,
                Kind_t::kGuide,
                Kind_t::kJetpack,
                Kind_t::kStimpak,
            };
            std::map<Kind_t, RE::MagicItem*> found;
            const auto take = [&](RE::MagicItem& a_item) {
                // a mod's own may run a script, as one whose message box then pauses the game for the probes after this one
                if (a_item.GetFormID() >= 0x01000000) {
                    return;
                }
                for (const auto* effect : a_item.listOfEffects) {
                    const auto* setting = effect ? effect->effectSetting : nullptr;
                    if (!setting || !wanted.contains(setting->data.archetype.get())) {
                        return;
                    }
                }
                for (const auto* effect : a_item.listOfEffects) {
                    found.try_emplace(effect->effectSetting->data.archetype.get(), &a_item);
                }
            };
            forEachForm<RE::AlchemyItem>(take);
            forEachForm<RE::SpellItem>(take);
            std::set<RE::MagicItem*> items;
            for (const auto& [kind, item] : found) {
                items.insert(item);
            }
            return { items.begin(), items.end() };
        }

        Step end(Context& ctx, Cast& a_run, Step a_step)
        {
            std::string met;
            for (const auto& name : a_run.met) {
                met += (met.empty() ? "" : ", ") + name;
            }
            ctx.note("effects", met);
            d_common::removeSettler(ctx, a_run.settler);
            return a_step;
        }

        /**
         * Casts them one after another on the settler, and reads what is on him in between.
         */
        Step magic(Context& ctx)
        {
            constexpr std::uint32_t LOADING = 400;
            constexpr std::uint32_t EACH = 40;
            constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);
            auto& run = ctx.state<Cast>();
            if (ctx.step() == 0) {
                run.settler = d_common::placeSettler(ctx);
                run.items = harmlessItems();
                return run.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return end(ctx, run, Step::fail("the settler is gone"));
            }
            if (!actor->Get3D() || ctx.step() < 30) {
                return ctx.step() < LOADING ? Step::next() : end(ctx, run, Step::fail("his 3D never loaded"));
            }
            if (const auto* list = static_cast<RE::MagicTarget&>(*actor).GetActiveEffectList()) {
                for (const auto& pointer : list->data) {
                    run.met.insert(className(pointer.get()));
                    activeEffect(run.tally, pointer.get());
                }
            }
            if (run.since != 0 && ctx.step() - run.since < EACH) {
                return Step::next();
            }
            if (run.next == run.items.size()) {
                return end(ctx, run, run.tally.result(ctx));
            }
            auto* caster = actor->GetMagicCaster(INSTANT);
            if (!caster) {
                return end(ctx, run, Step::fail("the settler has no instant caster"));
            }
            caster->CastSpellImmediate(run.items[run.next++], true, actor, 1.0F, false, 0.0F, actor);
            run.since = ctx.step();
            return Step::next();
        }
    }

    REBENCH_PROBE("R32", "layouts-image-space", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "the image space's effects and shaders: the shaders' names are texts of the exe, the effects' flags, radii, textures and lights",
        },
        imageSpace);

    REBENCH_PROBE("R32", "layouts-open-menus", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = {},
            .frameBudget = 5,
            .description = "the members of whatever menus are open: run it by name with the menu on the screen; the note `open` lists them",
        },
        openMenus);

    REBENCH_PROBE("R32", "layouts-magic-effects", Safety::Mutating,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "one drug or spell for each kind of effect that only touches its target, cast on a settler of the probe's own: the members of the effects at work",
        },
        magic);
}
