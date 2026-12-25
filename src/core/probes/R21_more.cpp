// Round 21 (r21), more bindings called on what the probe made itself: a workshop item's link, the Pip-Boy's picture, an
// effect shader ended, the barter container and a screen point in the world.

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <string>
#include <vector>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r21_more
{
    namespace
    {
        using namespace d_common;

        // a toolbox without items or scripts
        constexpr RE::TESFormID TOOLBOX = 0x1930B;

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        /**
         * A toolbox of the probe's own, 200 units ahead of the player; an empty handle when none was placed.
         */
        RE::ObjectRefHandle placeToolbox(Context& ctx)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
            auto position = player.data.location;
            position.x += std::sin(player.data.angle.z) * 200.0F;
            position.y += std::cos(player.data.angle.z) * 200.0F;
            const auto handle = form ? f4cf::game::placeInWorld(*form, position, 0.0F) : RE::ObjectRefHandle();
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        /**
         * The menu renderer of a name; one of the probe's own, never enabled and released again, when the game has none now.
         */
        class MenuRenderer
        {
        public:
            explicit MenuRenderer(const char* a_name)
                : renderer(RE::Interface3D::Renderer::GetByName(RE::BSFixedString(a_name)))
            {
                if (!renderer) {
                    renderer = RE::Interface3D::Renderer::Create(RE::BSFixedString(a_name), RE::UI_DEPTH_PRIORITY::kStandard3DModel, 60.0F, false);
                    isOwn = true;
                }
            }

            MenuRenderer(const MenuRenderer&) = delete;
            MenuRenderer& operator=(const MenuRenderer&) = delete;

            ~MenuRenderer()
            {
                if (isOwn && renderer) {
                    renderer->Release();
                }
            }

            RE::Interface3D::Renderer* renderer = nullptr;
            bool isOwn = false;
        };

        // =========================================================================================================
        // more-workshop-item: a toolbox linked to a workshop, freed, then deleted as workshop mode deletes an item

        struct ItemRun
        {
            RE::ObjectRefHandle handle;
            // the step DeleteWorkshopItem was called at
            std::uint32_t since = 0;
        };

        Step workshopItem(Context& ctx)
        {
            auto& [handle, since] = ctx.state<ItemRun>();
            if (ctx.step() == 0) {
                handle = placeToolbox(ctx);
                return handle ? Step::next() : Step::fail("no toolbox was placed");
            }
            const auto reference = handle.get();
            if (since) {
                // the deletion is a task of the engine's queue
                const auto waited = ctx.step() - since;
                const bool isGone = !reference || reference->IsDeleted();
                if (!isGone && waited < 240) {
                    return Step::next();
                }
                ctx.note("deleted by DeleteWorkshopItem", std::format("{} after {} frames", isGone, waited));
                removeSettler(ctx, handle);
                return isGone ? Step::pass("the link comes and goes, and the item is deleted") : Step::fail("DeleteWorkshopItem left the toolbox");
            }
            if (!reference) {
                return Step::fail("the toolbox is gone");
            }
            if (!reference->Get3D() && ctx.step() < 240) {
                return Step::next();
            }
            RE::NiPointer<RE::TESObjectREFR> workshop;
            for (const auto& each : *RE::Workshop::QAllWorkshopsArray()) {
                workshop = each.get();
                if (workshop) {
                    break;
                }
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, handle);
                return a_step;
            };
            if (!workshop) {
                return finish(Step::skip("no workshop resolves"));
            }
            const auto* before = RE::Workshop::GetWorkshop(*reference);
            RE::Workshop::SetIsWorkshopItem(*reference, true, workshop.get());
            const auto* linked = RE::Workshop::GetWorkshop(*reference);
            const bool isBlocked = RE::Workshop::IsInteractionBlocked(*reference);
            RE::Workshop::SetIsWorkshopItem(*reference, false, workshop.get());
            const auto* after = RE::Workshop::GetWorkshop(*reference);
            ctx.note("workshop: before / as its item / freed", std::format("{} / {} / {}", formText(before), formText(linked), formText(after)));
            ctx.note("a plain toolbox is kept from workshop mode", std::to_string(isBlocked));
            if (before || linked != workshop.get() || after) {
                return finish(Step::fail("GetWorkshop doesn't follow SetIsWorkshopItem"));
            }
            if (isBlocked) {
                return finish(Step::fail("IsInteractionBlocked keeps workshop mode off a plain toolbox"));
            }
            RE::Workshop::DeleteWorkshopItem(nullptr);
            RE::Workshop::DeleteWorkshopItem(reference.get());
            since = ctx.step();
            return Step::next();
        }

        // =========================================================================================================
        // more-pipboy-picture: the disturbances of the Pip-Boy's picture, read from its renderer, which takes them back

        Step pipboyPicture(Context& ctx)
        {
            auto* manager = RE::PipboyManager::GetSingleton();
            const MenuRenderer menu("PipboyMenu");
            if (!manager || !menu.renderer) {
                return Step::fail("no Pip-Boy manager, or no renderer was made");
            }
            ctx.note("renderer", menu.isOwn ? "the probe's" : "the Pip-Boy's");
            auto& picture = menu.renderer->pipfx;
            const auto was = picture;
            const auto reset = [&] {
                picture.burstState = picture.burstFadeRate = picture.vHoldState = picture.vHoldRate = picture.shudderScale = picture.shudderLength = -1.0F;
                picture.shudderState = -1.0F;
            };
            reset();
            manager->TriggerLargeBurst();
            const float strong = picture.burstState;
            const bool isBurst = strong > 0.0F && picture.burstFadeRate > 0.0F && picture.vHoldState < 0.0F && picture.shudderScale < 0.0F;
            reset();
            manager->TriggerSmallBurst();
            const float weak = picture.burstState;
            reset();
            manager->TriggerShudder();
            const float shudder = picture.shudderScale;
            const bool isShudder = shudder > 0.0F && picture.shudderLength > 0.0F && std::abs(picture.shudderState) < 0.001F && picture.burstState < 0.0F;
            reset();
            manager->TriggerVHold();
            const float roll = picture.vHoldState;
            const bool isRoll = roll > 0.0F && picture.vHoldRate >= 0.0F && picture.burstState < 0.0F;
            picture = was;
            ctx.note("large burst / small burst / shudder / roll", std::format("{} / {} / {} / {}", strong, weak, shudder, roll));
            return isBurst && weak > 0.0F && weak < strong && isShudder && isRoll ? Step::pass("each call sets its own disturbance")
                                                                                  : Step::fail("a call doesn't set its disturbance of the picture");
        }

        // =========================================================================================================
        // more-effect-shader: an effect shader on a settler of the probe's own, ended before its time

        struct ShaderRun
        {
            RE::ObjectRefHandle handle;
            RE::NiPointer<RE::ShaderReferenceEffect> effect;
            std::uint32_t since = 0;
        };

        Step effectShader(Context& ctx)
        {
            auto& run = ctx.state<ShaderRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                run.effect = nullptr;
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto reference = run.handle.get();
            if (!reference) {
                return finish(Step::fail("the settler is gone"));
            }
            const auto& shaders = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESEffectShader>();
            if (shaders.size() < 2 || !shaders[0] || !shaders[1]) {
                return finish(Step::skip("the game has no two effect shaders"));
            }
            if (!run.effect) {
                if (!reference->Get3D()) {
                    return ctx.step() < 240 ? Step::next() : finish(Step::fail("the settler's 3D didn't come up"));
                }
                run.effect.reset(reference->ApplyEffectShader(shaders[0], 60.0F));
                run.since = ctx.step();
                ctx.note("effect", std::format("{} of {:08X}", className(run.effect.get()), shaders[0]->GetFormID()));
                return run.effect ? Step::next() : finish(Step::fail("ApplyEffectShader made no effect"));
            }
            if (ctx.step() - run.since < 5) {
                return Step::next();
            }
            auto* lists = RE::ProcessLists::GetSingleton();
            const bool before = run.effect->finished;
            lists->FinishShaderEffect(reference.get(), shaders[1]);
            const bool other = run.effect->finished;
            lists->FinishShaderEffect(reference.get(), shaders[0]);
            const bool after = run.effect->finished;
            ctx.note("finished: before / by another shader / by its own", std::format("{} / {} / {}", before, other, after));
            return finish(!before && !other && after ? Step::pass("only the effect's own shader ends it") : Step::fail("FinishShaderEffect doesn't end the shader's effect"));
        }

        // =========================================================================================================
        // more-barter: the barter container for a vendor that is no actor, so it holds what the vendor does

        Step barter(Context& ctx)
        {
            auto vendor = placeToolbox(ctx);
            const auto reference = vendor ? vendor.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("no toolbox was placed");
            }
            // bottle caps
            auto* item = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xF);
            reference->AddObjectToContainer(item, RE::BSTSmartPointer<RE::ExtraDataList>{ new RE::ExtraDataList() }, 7, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto goods = reference->GetInventoryObjectCount(item);
            const auto container = RE::TESDataHandler::GetSingleton()->CreateBarterContainer(reference.get()).get();
            const auto copied = container ? container->GetInventoryObjectCount(item) : 0;
            const bool isOwn = container && container != reference && container->GetObjectReference();
            ctx.note("container / of", std::format("{} / {}", formText(container.get()), formText(container ? container->GetObjectReference() : nullptr)));
            ctx.note("caps: the vendor's / its container's", std::format("{} / {}", goods, copied));
            removeSettler(ctx, vendor);
            return isOwn && goods == 7 && copied == 7 ? Step::pass("a container of its own with the vendor's goods")
                                                      : Step::fail("CreateBarterContainer gives no container with the vendor's goods");
        }

        // =========================================================================================================
        // more-switches: a call that sets or reads one switch of the engine's, against that switch

        /**
         * The static a rip-relative instruction at a_function + a_at names, its displacement and its end given.
         */
        std::uint8_t* staticAt(const std::uintptr_t a_function, const std::size_t a_displacement, const std::size_t a_end)
        {
            return reinterpret_cast<std::uint8_t*>(a_function + a_end + *reinterpret_cast<const std::int32_t*>(a_function + a_displacement));
        }

        bool isCode(const std::uintptr_t a_at, const std::initializer_list<std::uint8_t> a_bytes)
        {
            return std::memcmp(reinterpret_cast<const void*>(a_at), a_bytes.begin(), a_bytes.size()) == 0;
        }

        std::optional<std::string> newItemMode(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1206052, 2195218) };
            const auto at = function.address();
            std::uint8_t* moving = nullptr;
            if (isCode(at, { 0x33, 0xC0, 0x38, 0x05 })) {
                moving = staticAt(at, 4, 8);
            } else if (isCode(at, { 0x80, 0x3D })) {
                moving = staticAt(at, 2, 7);
            } else {
                return "QNewItemMode isn't the code it was read from";
            }
            const auto was = *moving;
            *moving = 0;
            const bool off = RE::Workshop::QNewItemMode();
            *moving = 1;
            const bool on = RE::Workshop::QNewItemMode();
            *moving = was;
            ctx.note("QNewItemMode with its flag off / on", std::format("{} / {}", off, on));
            return off && !on ? std::nullopt : std::optional<std::string>("QNewItemMode doesn't follow its flag");
        }

        std::optional<std::string> cachedValues(Context& ctx)
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::RelocationID(1524552, 2204189) };
            const auto at = function.address();
            // xor eax, eax, then a store of rax into each pointer kept
            if (!isCode(at, { 0x33, 0xC0, 0x48, 0x89, 0x05 }) || !isCode(at + 9, { 0x48, 0x89, 0x05 })) {
                return "ClearCachedValues isn't the code it was read from";
            }
            auto* first = reinterpret_cast<std::uint64_t*>(staticAt(at, 5, 9));
            auto* second = reinterpret_cast<std::uint64_t*>(staticAt(at, 12, 16));
            *first = 1;
            *second = 1;
            RE::Script::ClearCachedValues();
            ctx.note("the cache's first two after ClearCachedValues", std::format("{:#x} {:#x}", *first, *second));
            return *first == 0 && *second == 0 ? std::nullopt : std::optional<std::string>("ClearCachedValues left the cache");
        }

        std::optional<std::string> mapMode(Context& ctx)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            auto* world = cell ? cell->worldSpace : nullptr;
            auto* terrain = world ? world->terrainManager : nullptr;
            if (!terrain || !terrain->hasLOD) {
                ctx.note("SetMapMode", "not judged: no distant land here");
                return std::nullopt;
            }
            const bool was = terrain->mapMode;
            terrain->SetMapMode(!was);
            const bool turned = terrain->mapMode;
            terrain->SetMapMode(was);
            ctx.note("map mode of the distant land", std::format("{} -> {} -> {}", was, turned, terrain->mapMode));
            return turned != was && terrain->mapMode == was ? std::nullopt : std::optional<std::string>("SetMapMode doesn't set the map mode");
        }

        /**
         * SetWeaponBloodAmount on a shape of the player's with an alpha property, made a blended decal for the call: it
         * sets the property's threshold (+2A) to 255 less the amount's share, and its test flag (+28, 0x200).
         */
        std::optional<std::string> weaponBlood(Context& ctx)
        {
            constexpr auto DECAL = RE::BSShaderProperty::EShaderPropertyFlag::kDecal;
            RE::BSGeometry* shape = nullptr;
            RE::BSShaderProperty* shader = nullptr;
            RE::BSVisit::TraverseScenegraphGeometries(RE::PlayerCharacter::GetSingleton()->Get3D(false), [&](RE::BSGeometry* a_geometry) {
                const auto& own = a_geometry->GetRuntimeData().properties;
                if (own[0] && className(own[0].get()) == "NiAlphaProperty" && className(own[1].get()) == "BSLightingShaderProperty") {
                    shape = a_geometry;
                    shader = static_cast<RE::BSShaderProperty*>(own[1].get());
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            if (!shape) {
                ctx.note("SetWeaponBloodAmount", "not judged: no shape of the player's has an alpha property");
                return std::nullopt;
            }
            auto* alpha = shape->GetRuntimeData().properties[0].get();
            auto& test = REL::RelocateMember<std::uint16_t>(alpha, 0x28);
            auto& threshold = REL::RelocateMember<std::uint8_t>(alpha, 0x2A);
            const auto wasTest = test;
            const auto wasThreshold = threshold;
            const bool wasDecal = shader->flags.any(DECAL);
            shader->flags.set(DECAL);
            test |= 1; // a blended decal
            RE::BSShaderUtil::SetWeaponBloodAmount(shape, 0.25F);
            const std::uint32_t quarter = threshold;
            RE::BSShaderUtil::SetWeaponBloodAmount(shape, 1.0F);
            const std::uint32_t full = threshold;
            const bool isTested = (test & 0x200) != 0;
            if (!wasDecal) {
                shader->flags.reset(DECAL);
            }
            test = wasTest;
            threshold = wasThreshold;
            ctx.note("blood 0.25 / 1: threshold", std::format("{} / {} on '{}'", quarter, full, shape->name.c_str()));
            return quarter == 191 && full == 0 && isTested ? std::nullopt : std::optional<std::string>("SetWeaponBloodAmount doesn't set the alpha threshold");
        }

        Step switches(Context& ctx)
        {
            const auto why = firstOf({ newItemMode(ctx), cachedValues(ctx), mapMode(ctx), weaponBlood(ctx) });
            return why ? Step::fail(*why) : Step::pass("each call sets or reads its switch");
        }

        // =========================================================================================================
        // more-material-swap: a swap of the game's queued for a copy of a world shape it is for

        struct SwapRun
        {
            RE::NiPointer<RE::NiObject> copy;
            RE::BSShaderProperty* property = nullptr;
            const RE::BSShaderMaterial* before = nullptr;
            std::string nameBefore;
        };

        /**
         * A material's path as swaps and shapes both can be compared by: lower case, backslashes, no leading folder.
         */
        std::string materialKey(const char* a_path)
        {
            std::string text = a_path ? a_path : "";
            std::ranges::transform(text, text.begin(), [](const unsigned char a_char) {
                return a_char == '/' ? '\\' : static_cast<char>(std::tolower(a_char));
            });
            return text.starts_with("materials\\") ? text.substr(10) : text;
        }

        RE::BSShaderProperty* lightingOf(RE::BSGeometry* a_shape)
        {
            auto* property = a_shape ? a_shape->GetRuntimeData().properties[1].get() : nullptr;
            return className(property) == "BSLightingShaderProperty" ? static_cast<RE::BSShaderProperty*>(property) : nullptr;
        }

        Step materialSwap(Context& ctx)
        {
            auto& run = ctx.state<SwapRun>();
            if (ctx.step() == 0) {
                std::map<std::string, RE::BGSMaterialSwap*> swaps;
                for (auto* swap : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMaterialSwap>()) {
                    for (const auto& [original, entry] : swap->swapMap) {
                        const auto key = materialKey(original.c_str());
                        if (!key.empty() && !entry.swapMaterial.empty() && key != materialKey(entry.swapMaterial.c_str())) {
                            swaps.try_emplace(key, swap);
                        }
                    }
                }
                RE::BSGeometry* shape = nullptr;
                RE::BGSMaterialSwap* swap = nullptr;
                // not the player's: a weapon in the hand has materials of its own mods
                const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
                for (const auto& reference : cell->references) {
                    auto* root = reference && reference.get() != RE::PlayerCharacter::GetSingleton() ? reference->Get3D() : nullptr;
                    if (!root) {
                        continue;
                    }
                    RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_geometry) {
                        if (const auto* property = lightingOf(a_geometry)) {
                            if (const auto found = swaps.find(materialKey(property->name.c_str())); found != swaps.end()) {
                                shape = a_geometry;
                                swap = found->second;
                                return RE::BSVisit::BSVisitControl::kStop;
                            }
                        }
                        return RE::BSVisit::BSVisitControl::kContinue;
                    });
                    if (shape) {
                        break;
                    }
                }
                if (!shape) {
                    return Step::skip("no world shape uses a material a swap replaces");
                }
                run.copy.reset(shape->Clone());
                auto* copy = run.copy ? static_cast<RE::NiAVObject*>(run.copy.get())->IsGeometry() : nullptr;
                run.property = lightingOf(copy);
                if (!run.property || run.property == lightingOf(shape)) {
                    return Step::fail("the copy has no lighting property of its own");
                }
                run.before = run.property->material;
                run.nameBefore = run.property->name.c_str();
                ctx.note("swap", std::format("{} on '{}'", formText(swap), shape->name.c_str()));
                RE::TaskQueueInterface::GetSingleton()->QueueApplyMaterialSwap(copy, swap, FLT_MAX, false, false);
            }
            const bool isSwapped = run.property->material != run.before || run.nameBefore != run.property->name.c_str();
            if (!isSwapped && ctx.step() < 240) {
                return Step::next();
            }
            ctx.note("the copy's material", std::format("'{}' -> '{}' after {} frames", run.nameBefore, run.property->name.c_str(), ctx.step()));
            return isSwapped ? Step::pass("the copy has the swap's material") : Step::fail("QueueApplyMaterialSwap left the copy's material");
        }

        // =========================================================================================================
        // more-screen-point: a point of a menu renderer's screen in its world, at two depths

        Step screenPoint(Context& ctx)
        {
            const MenuRenderer menu("REBenchScreen");
            auto* renderer = menu.renderer;
            // the camera it goes through depends on the screen's shape
            if (!renderer || !renderer->nativeAspect || !renderer->nativeAspectLongRange || !renderer->pipboyAspect) {
                return Step::fail("a new renderer has no cameras");
            }
            const RE::NiPoint2 screen{ 300.0F, 200.0F };
            RE::NiPoint3 close{ 7.0F, 7.0F, 7.0F };
            RE::NiPoint3 away{ 7.0F, 7.0F, 7.0F };
            renderer->GetWorldPointFromScreenPoint(close, screen, 100.0F, false);
            renderer->GetWorldPointFromScreenPoint(away, screen, 200.0F, false);
            ctx.note("the point", std::format("at 100: {:.2f} {:.2f} {:.2f}, at 200: {:.2f} {:.2f} {:.2f}", close.x, close.y, close.z, away.x, away.y, away.z));
            // the camera is the origin, so twice the depth is twice the point
            const bool isTwice = away.GetDistance(close * 2.0F) < 0.5F;
            return isTwice && close.Length() > 50.0F && close.Length() < 1000.0F ? Step::pass("the point goes out with its depth")
                                                                                 : Step::fail("the point doesn't go out with its depth");
        }
    }

    REBENCH_PROBE("R21", "more-workshop-item", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "Workshop::SetIsWorkshopItem against GetWorkshop, IsInteractionBlocked and DeleteWorkshopItem on a toolbox of the probe's own",
        },
        workshopItem);

    REBENCH_PROBE("R21", "more-pipboy-picture", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "PipboyManager::TriggerLargeBurst, TriggerSmallBurst, TriggerShudder and TriggerVHold, read from the Pip-Boy renderer's picture control and put back",
        },
        pipboyPicture);

    REBENCH_PROBE("R21", "more-effect-shader", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "ProcessLists::FinishShaderEffect ends an effect shader on a settler of the probe's own, and no other shader's",
        },
        effectShader);

    REBENCH_PROBE("R21", "more-barter", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESDataHandler::CreateBarterContainer for a toolbox of the probe's own",
        },
        barter);

    REBENCH_PROBE("R21", "more-switches", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "Workshop::QNewItemMode against its flag, Script::ClearCachedValues against the cache's statics, BGSTerrainManager::SetMapMode there and back, "
                           "BSShaderUtil::SetWeaponBloodAmount against a shape's alpha threshold",
        },
        switches);

    REBENCH_PROBE("R21", "more-material-swap", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "TaskQueueInterface::QueueApplyMaterialSwap with a swap of the game's on a copy of a world shape it is for",
        },
        materialSwap);

    REBENCH_PROBE("R21", "more-screen-point", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "Interface3D::Renderer::GetWorldPointFromScreenPoint of a renderer of the probe's own at two depths",
        },
        screenPoint);
}
