// Round 21 (r21), the rest called: bindings the other R21 probes don't call, each on something the probe made itself (or
// on the player's record, put back) and judged by what changed. R21_watch.cpp sees the engine's own calls of others.

#include <Windows.h>

#include <d3d11.h>
#include <d3dcompiler.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r21_rest
{
    namespace
    {
        using namespace d_common;

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        bool isNear(const float a_left, const float a_right, const float a_tolerance)
        {
            return std::abs(a_left - a_right) <= a_tolerance;
        }

        RE::NiPoint3 ahead(const float a_forward, const float a_up = 0.0F)
        {
            const float heading = player().data.angle.z;
            auto position = player().data.location;
            position.x += std::sin(heading) * a_forward;
            position.y += std::cos(heading) * a_forward;
            position.z += a_up;
            return position;
        }

        /**
         * Places a reference the probe owns; an empty handle when the game places none. destroy deletes it.
         */
        RE::ObjectRefHandle place(Context& ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
        {
            const auto handle = f4cf::game::placeInWorld(a_object, a_position, player().data.angle.z);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void destroy(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            removeSettler(ctx, a_handle);
        }

        RE::NiPointer<RE::TESObjectREFR> refOf(const RE::ObjectRefHandle& a_handle)
        {
            return a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        RE::ShadowSceneNode* worldScene()
        {
            return RE::BSShaderManager::State::GetSingleton()->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld);
        }

        std::vector<RE::BSLightingShaderProperty*> litProperties(RE::NiAVObject* a_root)
        {
            std::vector<RE::BSLightingShaderProperty*> found;
            if (a_root) {
                RE::BSVisit::TraverseScenegraphGeometries(a_root, [&](RE::BSGeometry* a_geometry) {
                    for (const auto& property : a_geometry->GetRuntimeData().properties) {
                        if (className(property.get()) == "BSLightingShaderProperty") {
                            found.push_back(static_cast<RE::BSLightingShaderProperty*>(property.get()));
                        }
                    }
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            return found;
        }

        /**
         * A probe's phase and the step it began at, kept in its state.
         */
        struct Phase
        {
            std::uint32_t at = 0;
            std::uint32_t since = 0;

            Step to(const Context& ctx, const std::uint32_t a_phase)
            {
                at = a_phase;
                since = ctx.step();
                return Step::next();
            }
        };

        // =========================================================================================================
        // rest-actor: a settler of the probe's own

        struct ActorRun
        {
            RE::ObjectRefHandle handle;
            RE::NiPointer<RE::QueuedHead> head;
            RE::TESPackage* package = nullptr;
            Phase phase;
        };

        std::optional<std::string> swimming(Context& ctx, RE::Actor& a_actor)
        {
            const bool wasIn = static_cast<RE::ActorState&>(a_actor).IsSwimming();
            const bool ran = a_actor.SetSwimming(true);
            const bool swims = static_cast<RE::ActorState&>(a_actor).IsSwimming();
            const bool isIn = a_actor.SetSwimming(true);
            a_actor.SetSwimming(false);
            const bool after = static_cast<RE::ActorState&>(a_actor).IsSwimming();
            ctx.note("SetSwimming: in before / after true / after false; its answers", std::format("{} / {} / {}; {} {}", wasIn, swims, after, ran, isIn));
            return !wasIn && swims && isIn && !after ? std::nullopt : std::optional<std::string>("SetSwimming doesn't put the actor in and out of the swimming mode");
        }

        std::optional<std::string> factionRank(Context& ctx, RE::TESNPC& a_npc)
        {
            RE::TESFaction* unused = nullptr;
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                const auto isOwn = [&](const auto& a_entry) {
                    return a_entry.faction == faction;
                };
                if (faction && std::ranges::none_of(a_npc.factions, isOwn)) {
                    unused = faction;
                    break;
                }
            }
            if (!unused) {
                return "the settler is in every faction";
            }
            const auto count = a_npc.factions.size();
            const int before = a_npc.GetFactionRank(unused, false);
            a_npc.SetFactionRank(unused, 3);
            const int after = a_npc.GetFactionRank(unused, false);
            const auto grown = a_npc.factions.size();
            if (grown == count + 1 && a_npc.factions.back().faction == unused) {
                a_npc.factions.pop_back();
            }
            ctx.note("faction rank before / set to 3 / factions", std::format("{} / {} / {} -> {}", before, after, count, grown));
            return after == 3 && grown == count + 1 ? std::nullopt : std::optional<std::string>("SetFactionRank(3) isn't read back");
        }

        /**
         * PerformAction by default object answers as the overload that takes the object's action, for actions that end one.
         */
        std::optional<std::string> defaultActions(Context& ctx, RE::Actor& a_actor)
        {
            using Object = RE::DEFAULT_OBJECT;
            constexpr std::array ACTIONS{ Object::kActionIdleStop, Object::kActionIdleStopInstant, Object::kActionSprintStop, Object::kActionTurnStop, Object::kActionMoveStop };
            std::string answers;
            std::uint32_t ran = 0;
            for (const auto object : ACTIONS) {
                auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(object);
                if (!action) {
                    return "a default action is missing";
                }
                const bool byAction = a_actor.PerformAction(action, nullptr);
                const bool byObject = a_actor.PerformAction(object, nullptr);
                // the action may change what the actor takes next, so it is asked before and after
                const bool again = a_actor.PerformAction(action, nullptr);
                answers += std::format("{} {}/{}  ", action->GetFormEditorID(), byAction, byObject);
                if (byObject != byAction && byObject != again) {
                    return "PerformAction answers otherwise by default object: " + answers;
                }
                ran += byObject ? 1 : 0;
            }
            ctx.note("PerformAction by action / by default object", answers);
            if (!ran) {
                ctx.note("PerformAction", "not judged: the settler took none of the actions");
            }
            return std::nullopt;
        }

        std::optional<std::string> weaponDamage(Context& ctx, RE::Actor& a_actor)
        {
            // the 10mm pistol and the fat man
            constexpr std::array<RE::TESFormID, 2> WEAPONS{ 0x4822, 0xBD56F };
            std::array<float, 2> rates{};
            for (std::size_t i = 0; i < rates.size(); ++i) {
                auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(WEAPONS[i]);
                if (!weapon) {
                    return "a vanilla weapon is missing";
                }
                const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ weapon, nullptr };
                rates[i] = RE::CombatFormulas::CalcCombatWeaponDPS(&a_actor, &player(), instance, weapon->weaponData.ammo, a_actor.GetNPC()->combatStyle);
            }
            ctx.note("damage a second: 10mm pistol / fat man", std::format("{} / {}", rates[0], rates[1]));
            return rates[0] > 0.0F && std::isfinite(rates[1]) && rates[1] > rates[0] ? std::nullopt
                                                                                     : std::optional<std::string>("CalcCombatWeaponDPS doesn't rate the fat man over a pistol");
        }

        std::optional<std::string> character(Context& ctx, RE::bhkCharacterController& a_controller)
        {
            const std::uint32_t before = a_controller.GetCollisionFilterInfo();
            a_controller.SetCollisionGroup(0x123);
            const std::uint32_t after = a_controller.GetCollisionFilterInfo();
            a_controller.SetCollisionGroup(before >> 16);
            const std::uint32_t back = a_controller.GetCollisionFilterInfo();
            ctx.note("collision filter before / group 0x123 / back", std::format("{:08X} / {:08X} / {:08X}", before, after, back));
            if (after >> 16 != 0x123 || (after & 0x7F) != (before & 0x7F) || back != before) {
                return "SetCollisionGroup doesn't set the filter's group";
            }

            RE::NiPoint3 from;
            a_controller.GetPosition(from);
            a_controller.SetPosition(from + RE::NiPoint3{ 5.0F, 0.0F, 40.0F });
            RE::NiPoint3 now;
            a_controller.GetPosition(now);
            a_controller.SetPosition(from);
            ctx.note("character moved by", std::format("({}, {}, {})", now.x - from.x, now.y - from.y, now.z - from.z));
            return isNear(now.x - from.x, 5.0F, 0.5F) && isNear(now.y - from.y, 0.0F, 0.5F) && isNear(now.z - from.z, 40.0F, 0.5F)
                       ? std::nullopt
                       : std::optional<std::string>("SetPosition didn't warp the character");
        }

        Step actor(Context& ctx)
        {
            auto& run = ctx.state<ActorRun>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                run.head = nullptr;
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto waited = ctx.step() - run.phase.since;
            const auto reference = refOf(run.handle);
            auto* settler = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = settler ? settler->currentProcess : nullptr;
            auto* controller = process && process->middleHigh ? process->middleHigh->charController.get() : nullptr;
            if (!settler || !settler->Get3D() || !controller) {
                return ctx.step() < 240 ? Step::next() : finish(Step::fail("the settler's 3D or character controller didn't come up"));
            }
            const auto state = static_cast<std::uint32_t>(settler->GetLifeState());
            // kEssentialDown
            constexpr std::uint32_t DOWN = 7;
            switch (run.phase.at) {
            case 0: {
                if (const auto why = firstOf({ swimming(ctx, *settler),
                        factionRank(ctx, *settler->GetNPC()),
                        weaponDamage(ctx, *settler),
                        character(ctx, *controller),
                        defaultActions(ctx, *settler) })) {
                    return finish(Step::fail(*why));
                }
                // 3: the priority the game's own animation loads have
                RE::ModelLoader::GetSingleton()->QueueHead(run.handle, run.head, static_cast<RE::IO_TASK_PRIORITY>(3), nullptr);
                const auto kind = className(run.head.get());
                ctx.note("QueueHead's task", kind);
                if (kind != "QueuedHead") {
                    return finish(Step::fail("QueueHead queued no head"));
                }
                run.package = RE::TESPackage::CreatePackage(RE::PTYPE::kTravel);
                settler->PutCreatedPackage(run.package, true, true, true);
                return run.phase.to(ctx, 1);
            }
            case 1: {
                const auto* once = process->GetRunOncePackage();
                if (!once && waited < 30) {
                    return Step::next();
                }
                ctx.note("run once package", std::format("{}, after {} frames", once == run.package ? "the probe's" : once ? "another" : "none", waited));
                if (!once) {
                    ctx.note("ClearRunOncePackage", "not judged: the settler took no run once package");
                    return run.phase.to(ctx, 2);
                }
                process->ClearRunOncePackage(*settler);
                return process->GetRunOncePackage() ? finish(Step::fail("ClearRunOncePackage left the package")) : run.phase.to(ctx, 2);
            }
            case 2:
                if (waited < 60) {
                    return Step::next();
                }
                settler->SetEssentialDown(true);
                return run.phase.to(ctx, 3);
            case 3:
                if (state != DOWN) {
                    return waited < 120 ? Step::next() : finish(Step::fail(std::format("SetEssentialDown(true) left life state {}", state)));
                }
                ctx.note("down after", std::format("{} frames", waited));
                settler->SetEssentialDown(false);
                return run.phase.to(ctx, 4);
            default:
                if (state == DOWN) {
                    return waited < 240 ? Step::next() : finish(Step::fail("SetEssentialDown(false) left the settler down"));
                }
                ctx.note("up after", std::format("{} frames, life state {}", waited, state));
                return finish(Step::pass("the settler takes each change and gives it back"));
            }
        }

        // =========================================================================================================
        // rest-npc: the player's own record, put back

        std::optional<std::string> headPart(Context& ctx, RE::TESNPC& a_npc)
        {
            constexpr auto SCAR = RE::BGSHeadPart::HeadPartType::kScar;
            RE::BGSHeadPart* part = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                if (candidate && !candidate->IsExtraPart() && candidate->extraParts.empty() && candidate->type.get() == SCAR && !a_npc.GetHeadPart(SCAR)) {
                    part = candidate;
                    break;
                }
            }
            if (!part) {
                ctx.note("AddHeadPart", "not judged: the player has a scar, or the game has no scar part");
                return std::nullopt;
            }
            const std::vector<RE::BGSHeadPart*> before(a_npc.headParts, a_npc.headParts + a_npc.numHeadParts);
            const auto count = a_npc.numHeadParts;
            a_npc.AddHeadPart(part, false, false, false);
            const bool found = a_npc.GetHeadPart(SCAR) == part;
            const auto grown = a_npc.numHeadParts;
            if (grown == count + 1) {
                // the engine puts the new part first in an array of its own size
                std::ranges::copy(before, a_npc.headParts);
                a_npc.numHeadParts = count;
            }
            ctx.note("AddHeadPart", std::format("{:08X}: found {}, parts {} -> {}", part->GetFormID(), found, count, grown));
            return found && grown == count + 1 ? std::nullopt : std::optional<std::string>("AddHeadPart didn't add the part");
        }

        std::optional<std::string> faceTint(Context& ctx, RE::TESNPC& a_npc)
        {
            RE::BGSCharacterTint::PaletteEntry* own = nullptr;
            if (a_npc.tintingData) {
                for (auto* entry : a_npc.tintingData->entriesA) {
                    if (className(entry) == "BGSCharacterTint::PaletteEntry") {
                        own = static_cast<RE::BGSCharacterTint::PaletteEntry*>(entry);
                        break;
                    }
                }
            }
            if (!own) {
                ctx.note("SetTintingData", "not judged: the player's record has no palette tint");
                return std::nullopt;
            }
            const int value = own->tingingValue;
            const auto color = own->tintingColor;
            a_npc.SetTintingData(own->idLink, 0.5F, 0x00336699);
            const int setValue = own->tingingValue;
            const auto setColor = own->tintingColor;
            own->tingingValue = static_cast<std::uint8_t>(value);
            own->tintingColor = color;
            ctx.note("SetTintingData", std::format("tint {}: strength {} -> {}, color {:08X} -> {:08X}", own->idLink, value, setValue, color, setColor));
            return (setColor & 0xFFFFFF) == 0x336699 && (setValue == 50 || setValue == 127 || setValue == 128)
                       ? std::nullopt
                       : std::optional<std::string>("SetTintingData didn't write the entry's strength and color");
        }

        std::optional<std::string> boneRegion(Context& ctx, RE::TESNPC& a_npc)
        {
            // the first region of the player's race: the setter leaves out one the race hasn't
            const auto* face = a_npc.formRace ? a_npc.formRace->faceRelatedData[std::to_underlying(a_npc.GetSex()) & 1] : nullptr;
            const auto* regions = face ? face->facialBoneRegions : nullptr;
            if (!regions || regions->empty()) {
                ctx.note("SetFacialBoneRegionTransform", "not judged: the race has no facial bone regions");
                return std::nullopt;
            }
            const std::uint32_t REGION = (*regions)[0]->id;
            std::optional<RE::BGSCharacterMorph::Transform> before;
            if (const auto* own = a_npc.facialBoneRegionSliderValues) {
                if (const auto found = own->find(REGION); found != own->end()) {
                    before = found->second;
                }
            }
            const RE::BGSCharacterMorph::Transform wanted{ { 1.0F, 2.0F, 3.0F }, { 4.0F, 5.0F, 6.0F }, { 0.7F, 0.8F, 0.9F } };
            a_npc.SetFacialBoneRegionTransform(REGION, wanted);
            auto* values = a_npc.facialBoneRegionSliderValues;
            bool isSame = false;
            if (values) {
                if (const auto found = values->find(REGION); found != values->end()) {
                    isSame = std::memcmp(&found->second, &wanted, sizeof(wanted)) == 0;
                    if (before) {
                        found->second = *before;
                    } else {
                        values->erase(REGION);
                    }
                }
            }
            ctx.note("SetFacialBoneRegionTransform read back", std::to_string(isSame));
            return isSame ? std::nullopt : std::optional<std::string>("SetFacialBoneRegionTransform didn't write the region's transform");
        }

        Step npc(Context& ctx)
        {
            auto* base = player().GetNPC();
            if (!base) {
                return Step::fail("the player has no NPC record");
            }
            const auto why = firstOf({ headPart(ctx, *base), faceTint(ctx, *base), boneRegion(ctx, *base) });
            return why ? Step::fail(*why) : Step::pass("the record's setters write the record");
        }

        // =========================================================================================================
        // rest-placed-light: a placed light switched, then taken out of the scene

        struct LightRun
        {
            RE::ObjectRefHandle handle;
            RE::NiPointer<RE::NiLight> light;
            Phase phase;
        };

        bool isInScene(const RE::NiLight* a_light)
        {
            const auto holds = [&](const auto& a_lights) {
                return std::ranges::any_of(a_lights, [&](const auto& a_entry) {
                    return a_entry && a_entry->light.get() == a_light;
                });
            };
            const auto* scene = worldScene();
            return scene && (holds(scene->nonShadowLights) || holds(scene->shadowLights) || holds(scene->specialLights));
        }

        Step placedLight(Context& ctx)
        {
            constexpr std::uint32_t WAIT = 240;
            auto& run = ctx.state<LightRun>();
            const auto finish = [&](Step a_step) {
                run.light = nullptr;
                destroy(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                RE::TESObjectLIGH* form = nullptr;
                for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>()) {
                    // none that can be carried (2) or starts off (0x20)
                    if (candidate && candidate->data.radius >= 256 && (candidate->data.flags.underlying() & 0x22) == 0) {
                        form = candidate;
                        break;
                    }
                }
                if (!form) {
                    return Step::skip("the game has no light to place");
                }
                run.handle = place(ctx, *form, ahead(200.0F, 100.0F));
                ctx.note("light", std::format("{:08X}, radius {}, flags {:X}", form->GetFormID(), form->data.radius, form->data.flags.underlying()));
                return run.handle ? Step::next() : Step::fail("the light wasn't placed");
            }
            const auto reference = refOf(run.handle);
            if (!reference || !reference->extraList) {
                return finish(Step::fail("the light reference is gone"));
            }
            const auto* extra = reference->extraList->GetByType<RE::ExtraLight>();
            const auto waited = ctx.step() - run.phase.since;
            const auto wait = [&](const char* a_failure) {
                return waited < WAIT ? Step::next() : finish(Step::fail(a_failure));
            };
            switch (run.phase.at) {
            case 0:
                if (!extra || !extra->lightData.light) {
                    return waited < WAIT ? Step::next() : finish(Step::skip("the placed light never lit"));
                }
                RE::TESObjectLIGH::SwitchLight(*reference, true);
                return run.phase.to(ctx, 1);
            case 1:
                if (extra) {
                    return wait("SwitchLight(off) left the reference its light");
                }
                ctx.note("SwitchLight(off)", std::format("no light after {} frames", waited));
                RE::TESObjectLIGH::SwitchLight(*reference, false);
                return run.phase.to(ctx, 2);
            case 2:
                if (!extra || !extra->lightData.light || !isInScene(extra->lightData.light.get())) {
                    return wait("SwitchLight(on) put no light in the scene");
                }
                ctx.note("SwitchLight(on)", std::format("lit after {} frames", waited));
                run.light = extra->lightData.light;
                reference->RemoveLight(false);
                if (reference->extraList->GetByType<RE::ExtraLight>()) {
                    return finish(Step::fail("RemoveLight(false) left the extra light"));
                }
                return run.phase.to(ctx, 3);
            case 3:
                if (isInScene(run.light.get())) {
                    return wait("TESObjectREFR::RemoveLight left the light in the scene");
                }
                ctx.note("TESObjectREFR::RemoveLight", std::format("out of the scene after {} frames", waited));
                // into the scene again, to take it out by the NiLight alone
                static_cast<void>(worldScene()->AddLight(run.light.get(), false));
                return run.phase.to(ctx, 4);
            case 4:
                if (!isInScene(run.light.get())) {
                    return wait("AddLight didn't put the light back");
                }
                worldScene()->RemoveLight(run.light.get());
                return run.phase.to(ctx, 5);
            default:
                if (isInScene(run.light.get())) {
                    return wait("RemoveLight(NiLight*) left the light in the scene");
                }
                ctx.note("ShadowSceneNode::RemoveLight(NiLight*)", std::format("out of the scene after {} frames", waited));
                return finish(Step::pass("the light goes off, on, and out of the scene"));
            }
        }

        // =========================================================================================================
        // rest-world: the cell's image space, texture sets; then what the probes below judge on an object

        std::optional<std::string> imageSpace(Context& ctx)
        {
            auto* cell = player().GetParentCell();
            const auto read = [&]() -> RE::TESImageSpace* {
                const auto* extra = cell->extraList ? cell->extraList->GetByType<RE::ExtraCellImageSpace>() : nullptr;
                return extra ? extra->imageSpace : nullptr;
            };
            auto* const before = read();
            RE::TESImageSpace* other = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESImageSpace>()) {
                if (form && form != before) {
                    other = form;
                    break;
                }
            }
            if (!other) {
                return "the game has no other image space";
            }
            cell->SetImageSpace(other);
            const auto* set = read();
            cell->SetImageSpace(before);
            const auto* back = read();
            ctx.note("cell image space", std::format("{:08X} -> {:08X} -> {:08X}", before ? before->GetFormID() : 0, set ? set->GetFormID() : 0, back ? back->GetFormID() : 0));
            return set == other && back == before ? std::nullopt : std::optional<std::string>("SetImageSpace doesn't set the cell's image space");
        }

        std::optional<std::string> textureIDs(Context& ctx)
        {
            std::uint32_t compared = 0;
            std::uint32_t prefixed = 0;
            std::uint32_t empty = 0;
            for (auto* property : litProperties(player().Get3D(false))) {
                auto* material = static_cast<RE::BSLightingShaderMaterialBase*>(property->material);
                auto* set = material ? material->textureSet.get() : nullptr;
                for (std::uint32_t i = 0; set && i < 8; ++i) {
                    const auto type = static_cast<RE::BSShaderProperty::TextureTypeEnum>(i);
                    const char* name = set->GetTextureFilename(type);
                    RE::BSResource::ID id{};
                    const bool got = set->GetTextureFileID(type, id);
                    if (!name || !*name) {
                        // an empty name still gets an ID
                        if (got != (name != nullptr)) {
                            return "GetTextureFileID finds a texture the set doesn't name";
                        }
                        ++empty;
                        continue;
                    }
                    // a face texture's name starts at the game's folder
                    std::string path = name;
                    if (path.starts_with("Data\\") || path.starts_with("data\\")) {
                        path.erase(0, 5);
                    }
                    RE::BSResource::ID plain{};
                    plain.GenerateFromPath(path.c_str());
                    RE::BSResource::ID full{};
                    full.GenerateFromPath(("Textures\\" + path).c_str());
                    const bool isFull = std::memcmp(&id, &full, sizeof(id)) == 0;
                    if (!got || (!isFull && std::memcmp(&id, &plain, sizeof(id)) != 0)) {
                        return std::format("GetTextureFileID of '{}' {}", name, got ? "is another file" : "finds none");
                    }
                    ++compared;
                    prefixed += isFull;
                }
            }
            ctx.note("texture IDs that are their file's / by the name under Textures / places without a texture", std::format("{} / {} / {}", compared, prefixed, empty));
            return compared ? std::nullopt : std::optional<std::string>("the player has no lit geometry with a texture");
        }

        std::optional<std::string> blocksSight(Context& ctx, RE::TESObjectREFR& a_reference)
        {
            auto* manager = RE::BGSObjectVisibilityManager::GetSingleton();
            const auto bound = a_reference.Get3D()->worldBound;
            const RE::NiPoint3 along{ bound.fRadius * 3.0F, 0.0F, 0.0F };
            const auto count = [&] {
                return manager->CalculateVisibilityCount(bound.center - along, bound.center + along, 100);
            };
            const auto placed = count();
            manager->RemoveReference(a_reference);
            const auto without = count();
            manager->AddReference(a_reference);
            const auto with = count();
            manager->RemoveReference(a_reference);
            const auto last = count();
            ctx.note("sight blockers along a line: placed / removed / added / removed", std::format("{} / {} / {} / {}", placed, without, with, last));
            return with == without + 1 && last == without ? std::nullopt : std::optional<std::string>("AddReference and RemoveReference don't change what blocks sight");
        }

        /**
         * RemoveWater of 3D that is no water. AddWater isn't called: it writes to a water shader whatever the shader is.
         */
        std::optional<std::string> water(Context& ctx, RE::TESObjectREFR& a_reference)
        {
            auto* system = RE::TESWaterSystem::GetSingleton();
            if (!system) {
                return "no water system";
            }
            const bool removed = system->RemoveWater(a_reference.Get3D());
            ctx.note("RemoveWater of a toolbox", std::format("{}", removed));
            return removed ? std::optional<std::string>("RemoveWater took a toolbox for water") : std::nullopt;
        }

        std::optional<std::string> emittance(Context& ctx, RE::TESObjectREFR& a_reference)
        {
            using Flag = RE::BSShaderProperty::EShaderPropertyFlag;
            // outlives the call: a property reads it each frame
            static RE::NiColor own{ 0.25F, 0.5F, 0.75F };
            const auto lit = litProperties(a_reference.Get3D());
            if (lit.empty()) {
                return "the probe's object has no lit geometry";
            }
            auto* property = lit.front();
            auto* const before = property->emitColor;
            const auto flags = property->flags;
            property->flags.reset(Flag::kExternalEmittance);
            RE::BSShaderManager::SetExternalEmittanceRecurse(a_reference.Get3D(), &own);
            const bool without = property->emitColor == &own;
            property->flags.set(Flag::kExternalEmittance);
            RE::BSShaderManager::SetExternalEmittanceRecurse(a_reference.Get3D(), &own);
            const bool with = property->emitColor == &own;
            property->flags = flags;
            if (flags.any(Flag::kOwnEmit)) {
                // the call freed the color the shader owned
                property->flags.reset(Flag::kOwnEmit);
            } else {
                property->emitColor = before;
            }
            ctx.note("the color taken: without / with the flag", std::format("{} / {}", without, with));
            return with && !without ? std::nullopt : std::optional<std::string>("SetExternalEmittanceRecurse doesn't point the shaders that take one at the color");
        }

        std::optional<std::string> objectHealth(Context& ctx, RE::TESObjectREFR& a_reference, const std::uint32_t a_whole)
        {
            a_reference.DamageObject(1.0F, false);
            const auto* extra = a_reference.extraList ? a_reference.extraList->GetByType<RE::ExtraObjectHealth>() : nullptr;
            ctx.note("object health / after 1 damage", std::format("{} / {}", a_whole, extra ? extra->health : -1.0F));
            return extra && isNear(extra->health, static_cast<float>(a_whole) - 1.0F, 0.01F) ? std::nullopt
                                                                                             : std::optional<std::string>("DamageObject(1) didn't take 1 off the object's health");
        }

        /**
         * The first form of a type with a health of its own and nothing that changes a damage.
         */
        template <class T>
        RE::TESBoundObject* destructible(std::uint32_t& a_health)
        {
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<T>()) {
                const RE::BGSDestructibleObjectForm* component = form;
                const auto* data = component ? component->data : nullptr;
                if (data && data->health > 5 && data->health < 10000 && data->numStages > 0 && !data->damageTypes) {
                    a_health = data->health;
                    return form;
                }
            }
            return nullptr;
        }

        Step world(Context& ctx)
        {
            const auto why = firstOf({ imageSpace(ctx), textureIDs(ctx) });
            return why ? Step::fail(*why) : Step::pass("the cell takes an image space and gives it back, and each texture's ID is its file's");
        }

        // rest-particle: the game's own particle effect, spawned from an impact's model

        Step particle(Context& ctx)
        {
            auto& effect = ctx.state<RE::NiPointer<RE::BSTempEffectParticle>>();
            if (ctx.step() == 0) {
                // Spawn makes nothing of a path without a file
                const char* model = nullptr;
                for (const auto* impact : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSImpactData>()) {
                    const char* path = impact ? impact->GetModel() : nullptr;
                    if (path && *path) {
                        model = path;
                        break;
                    }
                }
                if (!model) {
                    return Step::skip("no impact has a model");
                }
                // without flag 4, which takes the lifetime from the model's animation
                effect.reset(RE::BSTempEffectParticle::Spawn(player().GetParentCell(), 2.0F, model, { 0.0F, 0.0F, 1.0F }, ahead(150.0F), 1.0F, 3, nullptr));
                const auto kind = className(effect.get());
                ctx.note("particle effect", std::format("{} of {}", kind, model));
                return kind == "BSTempEffectParticle" ? Step::next() : Step::fail("Spawn made no particle effect");
            }
            if (ctx.step() < 30) {
                return Step::next();
            }
            const float age = effect->age;
            const float lifetime = effect->lifetime;
            ctx.note("particle age / lifetime", std::format("{} / {}", age, lifetime));
            return age > 0.0F && isNear(lifetime, 2.0F, 0.01F) ? Step::pass("the effect ages, with the lifetime given")
                                                               : Step::fail("the particle effect doesn't age, or has another lifetime");
        }

        // rest-sight, rest-health, rest-toolbox: an object the probe places, judged once its 3D is up

        struct Placed
        {
            RE::ObjectRefHandle handle;
            std::uint32_t health = 0;
        };

        /**
         * Waits for the placed object's 3D, judges it once and deletes it.
         */
        template <class Judge>
        Step onceUp(Context& ctx, Placed& a_run, const char* a_passed, Judge a_judge)
        {
            const auto reference = refOf(a_run.handle);
            if ((!reference || !reference->Get3D() || ctx.step() < 10) && ctx.step() < 240) {
                return Step::next();
            }
            const auto why = reference && reference->Get3D() ? a_judge(*reference) : std::optional<std::string>("the placed object got no 3D");
            destroy(ctx, a_run.handle);
            return why ? Step::fail(*why) : Step::pass(a_passed);
        }

        Step sight(Context& ctx)
        {
            auto& run = ctx.state<Placed>();
            if (ctx.step() == 0) {
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectSTAT>()) {
                    // flag 2: the visibility manager's record lists it
                    if (form && (form->inGameFormFlags & 2) != 0) {
                        run.handle = place(ctx, *form, ahead(1200.0F));
                        ctx.note("sight blocker", std::format("{:08X}", form->GetFormID()));
                        return Step::next();
                    }
                }
                return Step::skip("no static object blocks sight");
            }
            return onceUp(ctx, run, "the reference blocks sight while the manager has it", [&](auto& a_reference) {
                return blocksSight(ctx, a_reference);
            });
        }

        Step health(Context& ctx)
        {
            auto& run = ctx.state<Placed>();
            if (ctx.step() == 0) {
                auto* object = destructible<RE::TESObjectMISC>(run.health);
                object = object ? object : destructible<RE::TESFurniture>(run.health);
                object = object ? object : destructible<RE::TESObjectACTI>(run.health);
                if (!object) {
                    return Step::skip("no object with a plain health");
                }
                run.handle = place(ctx, *object, ahead(250.0F));
                ctx.note("destructible object", std::format("{:08X}", object->GetFormID()));
                return Step::next();
            }
            return onceUp(ctx, run, "1 damage takes 1 off the object's health", [&](auto& a_reference) {
                return objectHealth(ctx, a_reference, run.health);
            });
        }

        Step toolbox(Context& ctx)
        {
            auto& run = ctx.state<Placed>();
            if (ctx.step() == 0) {
                // a toolbox without items or scripts
                auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x1930B);
                if (!form) {
                    return Step::skip("the game has no toolbox");
                }
                run.handle = place(ctx, *form, ahead(200.0F));
                return Step::next();
            }
            return onceUp(ctx, run, "a shader with external emittance reads the color given, and the water system has no toolbox", [&](auto& a_reference) {
                return firstOf({ emittance(ctx, a_reference), water(ctx, a_reference) });
            });
        }

        // =========================================================================================================
        // rest-scripts: prompts, the archives' write lock, the trigger events' source, the VM's forced update

        std::optional<std::string> prompts(Context& ctx)
        {
            std::uint32_t found = 0;
            std::uint32_t infos = 0;
            std::string sample;
            for (auto* topic : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESTopic>()) {
                for (std::uint32_t i = 0; topic && topic->topicInfos && i < topic->numTopicInfos && infos < 3000; ++i) {
                    auto* info = topic->topicInfos[i];
                    if (!info) {
                        continue;
                    }
                    ++infos;
                    const char* prompt = info->GetPrompt();
                    const std::string text(prompt ? prompt : "", prompt ? strnlen(prompt, 256) : 0);
                    const bool isText = std::ranges::none_of(text, [](const char a_char) {
                        const auto code = static_cast<unsigned char>(a_char);
                        return code < 0x20 && code != '\t' && code != '\r' && code != '\n';
                    });
                    if (!isText) {
                        return std::format("the prompt of {:08X} isn't text", info->GetFormID());
                    }
                    found += !text.empty();
                    sample = sample.empty() ? text : sample;
                }
            }
            ctx.note("prompts", std::format("{} of {} infos, as '{}'", found, infos, sample));
            return found >= 20 ? std::nullopt : std::optional<std::string>("GetPrompt finds almost no prompt");
        }

        std::optional<std::string> writeLock(Context& ctx)
        {
            namespace Directory = RE::BSResource::SDirectory2;
            RE::BSResource::ID file{};
            file.GenerateFromPath("Interface\\HUDMenu.swf");
            RE::BSResource::ID missing{};
            missing.GenerateFromPath("Interface\\REBenchNoSuchFile.swf");
            bool isThere = false;
            bool isMissingThere = true;
            {
                auto writer = Directory::GetWriter();
                if (!writer.cursor) {
                    return "GetWriter gives no cursor";
                }
                isThere = Directory::Exists(*writer, file);
                isMissingThere = Directory::Exists(*writer, missing);
            }
            bool isReadable = false;
            {
                // it would wait for good were the write lock still held
                auto reader = Directory::GetReader();
                isReadable = reader.cursor && Directory::Exists(*reader, file);
            }
            ctx.note("the archives' directory with the write lock", std::format("HUDMenu.swf {}, a missing file {}; read after {}", isThere, isMissingThere, isReadable));
            return isThere && !isMissingThere && isReadable ? std::nullopt : std::optional<std::string>("GetWriter's cursor doesn't find an archive's file");
        }

        std::optional<std::string> triggerSource(Context& ctx)
        {
            auto* source = RE::TESTriggerEvent::GetEventSource();
            if (!source) {
                return "TESTriggerEvent has no source";
            }
            std::string sinks;
            // the source keeps its sinks after its lock
            for (const auto* sink : *reinterpret_cast<const RE::BSTArray<const void*>*>(reinterpret_cast<const std::byte*>(source) + 8)) {
                // the bench's own sinks (R25/names-events) say nothing about the source
                if (const auto name = className(sink); !name.contains("re_bench")) {
                    sinks += name + " ";
                }
            }
            ctx.note("the trigger events' sinks", sinks.empty() ? "GetEventSource not judged: nothing listens in this session" : sinks);
            return sinks.empty() || sinks.contains("Script") || sinks.contains("GameVM") ? std::nullopt
                                                                                         : std::optional<std::string>("no sink of the scripts listens to the trigger events");
        }

        std::optional<std::string> forcedUpdate(Context& ctx)
        {
            auto* vm = RE::GameVM::GetSingleton();
            const auto clock = vm->GetCurrentVMTime();
            const auto from = std::chrono::steady_clock::now();
            vm->ForceFullUpdate(40.0F);
            const float took = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - from).count();
            ctx.note("ForceFullUpdate(40)", std::format("{} ms, the VM's clock {} -> {}", took, clock, vm->GetCurrentVMTime()));
            return took >= 35.0F && took < 1000.0F ? std::nullopt : std::optional<std::string>("ForceFullUpdate doesn't run for its time");
        }

        Step scripts(Context& ctx)
        {
            const auto why = firstOf({ prompts(ctx), writeLock(ctx), triggerSource(ctx), forcedUpdate(ctx) });
            return why ? Step::fail(*why) : Step::pass("prompts, the write lock, the trigger events' source and the forced update answer");
        }

        // =========================================================================================================
        // rest-weather: the sky's saved weather

        Step weather(Context& ctx)
        {
            using Operation = RE::Sky::WeatherStateOperation;

            struct Run
            {
                RE::TESWeather* before = nullptr;
            };

            auto& run = ctx.state<Run>();
            auto* sky = RE::Sky::GetSingleton();
            if (ctx.step() == 0) {
                run.before = sky ? sky->currentWeather : nullptr;
                RE::TESWeather* other = nullptr;
                for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWeather>()) {
                    if (candidate && candidate != run.before) {
                        other = candidate;
                        break;
                    }
                }
                if (!run.before || !other) {
                    return Step::skip("no weather here");
                }
                sky->PerformWeatherStateOp(Operation::kSave);
                sky->ForceWeather(other, false);
                const bool isForced = sky->currentWeather == other;
                ctx.note("weather", std::format("{:08X}, forced {:08X}: {}", run.before->GetFormID(), other->GetFormID(), isForced));
                sky->PerformWeatherStateOp(isForced ? Operation::kRestore : Operation::kClear);
                return isForced ? Step::next() : Step::fail("ForceWeather didn't force the weather");
            }
            if (sky->currentWeather != run.before && ctx.step() < 30) {
                return Step::next();
            }
            const auto* now = sky->currentWeather;
            sky->PerformWeatherStateOp(Operation::kClear);
            ctx.note("restored", std::format("{:08X} after {} frames", now ? now->GetFormID() : 0, ctx.step()));
            if (now != run.before) {
                sky->ForceWeather(run.before, false);
                return Step::fail("PerformWeatherStateOp(kRestore) didn't bring the saved weather back");
            }
            return Step::pass("the saved weather came back");
        }

        // =========================================================================================================
        // rest-shaders: shaders from byte code compiled here

        /**
         * Compiles a shader with d3dcompiler_47.dll (Windows' own); null when that fails.
         */
        ID3DBlob* compileShader(const std::string_view a_source, const char* a_target)
        {
            auto* module = LoadLibraryW(L"d3dcompiler_47.dll");
            auto* compile = module ? reinterpret_cast<pD3DCompile>(GetProcAddress(module, "D3DCompile")) : nullptr;
            ID3DBlob* code = nullptr;
            if (compile) {
                compile(a_source.data(), a_source.size(), "REBenchProbe", nullptr, nullptr, "main", a_target, 0, 0, &code, nullptr);
            }
            return code;
        }

        template <class Interface>
        bool isInterface(void* a_object)
        {
            Interface* found = nullptr;
            if (!a_object || FAILED(static_cast<IUnknown*>(a_object)->QueryInterface(__uuidof(Interface), reinterpret_cast<void**>(&found)))) {
                return false;
            }
            found->Release();
            return true;
        }

        Step shaders(Context& ctx)
        {
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            auto* vertexCode = compileShader("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id, 0, 0, 1); }", "vs_5_0");
            auto* pixelCode = compileShader("float4 main() : SV_Target { return float4(1, 0, 0, 1); }", "ps_5_0");
            if (!vertexCode || !pixelCode) {
                return Step::skip("d3dcompiler_47.dll didn't compile the probe's shaders");
            }
            constexpr std::array<std::uint8_t, 3> COUNTS{ 1, 2, 3 };
            std::array<std::int8_t, 32> table{};
            for (std::size_t i = 0; i < table.size(); ++i) {
                table[i] = static_cast<std::int8_t>(i);
            }
            const auto vertexSize = vertexCode->GetBufferSize();
            // the two small records stay for the session: the game frees a shader's through its shader maps only
            auto* vertex = renderer->CreateVertexShaderFromBuffer(vertexCode->GetBufferPointer(), vertexSize, 0x7E51, 0x1234, COUNTS.data(), table.data());
            auto* pixel = renderer->CreatePixelShaderFromBuffer(pixelCode->GetBufferPointer(), pixelCode->GetBufferSize(), 0x7E52, COUNTS.data(), table.data());
            vertexCode->Release();
            pixelCode->Release();
            const bool isVertex = vertex && vertex->id == 0x7E51 && vertex->shaderDesc == 0x1234 && vertex->byteCodeSize == vertexSize &&
                                  std::memcmp(vertex->constantTable, table.data(), table.size()) == 0 && isInterface<ID3D11VertexShader>(vertex->shader);
            const bool isPixel =
                pixel && pixel->id == 0x7E52 && std::memcmp(pixel->constantTable, table.data(), table.size()) == 0 && isInterface<ID3D11PixelShader>(pixel->shader);
            ctx.note("vertex / pixel shader as given", std::format("{} / {}", isVertex, isPixel));
            return isVertex && isPixel ? Step::pass("both hold a D3D11 shader and what they were given") : Step::fail("a shader made from byte code isn't what it was given");
        }

        // =========================================================================================================
        // rest-state-machine: the states of a settler's behavior

        RE::hkbStateMachine* machineOf(RE::TESObjectREFR& a_reference, RE::BSTSmartPointer<RE::BSAnimationGraphManager>& a_manager)
        {
            if (!a_reference.GetAnimationGraphManagerImpl(a_manager) || !a_manager || a_manager->graph.empty() || !a_manager->graph[0]) {
                return nullptr;
            }
            auto* behavior = a_manager->graph[0]->character.behaviorGraph.get();
            auto* map = behavior ? behavior->nodeTemplateToCloneMap : nullptr;
            for (std::int32_t i = 0; map && i <= map->map.hashMod; ++i) {
                const auto& pair = map->map.elem[i];
                if (pair.key != ~std::uint64_t{ 0 } && pair.key != 0 && className(reinterpret_cast<const void*>(pair.value)) == "hkbStateMachine") {
                    return reinterpret_cast<RE::hkbStateMachine*>(pair.value);
                }
            }
            return nullptr;
        }

        Step stateMachine(Context& ctx)
        {
            struct Run
            {
                RE::ObjectRefHandle handle;
            };

            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("no settler was placed");
            }
            const auto finish = [&](Step a_step) {
                removeSettler(ctx, run.handle);
                return a_step;
            };
            const auto reference = refOf(run.handle);
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            auto* machine = reference && reference->Get3D() ? machineOf(*reference, manager) : nullptr;
            if (!machine) {
                return ctx.step() < 240 ? Step::next() : finish(Step::fail("the settler's behavior has no state machine"));
            }
            std::vector<std::int32_t> places;
            for (std::int32_t id = 0; id < 512; ++id) {
                if (const auto place = machine->getStateIndex(id); place >= 0) {
                    places.push_back(place);
                } else if (place != -1) {
                    return finish(Step::fail(std::format("getStateIndex({}) is {}", id, place)));
                }
            }
            std::ranges::sort(places);
            bool isRow = !places.empty();
            for (std::size_t i = 0; i < places.size(); ++i) {
                isRow = isRow && places[i] == static_cast<std::int32_t>(i);
            }
            ctx.note("states with an ID under 512", std::to_string(places.size()));
            // the current state's ID, and twice its place
            const auto* bytes = reinterpret_cast<const std::byte*>(machine);
            const auto read = [&] {
                return std::pair(*reinterpret_cast<const std::int32_t*>(bytes + 0xC0), *reinterpret_cast<const std::int16_t*>(bytes + 0x144));
            };
            const auto before = read();
            for (std::int32_t id = 0; id < 512; ++id) {
                if (const auto place = machine->getStateIndex(id); place >= 0 && id != before.first) {
                    machine->setCurrentStateID(id);
                    const auto now = read();
                    machine->setCurrentStateID(before.first);
                    ctx.note("current state / after setCurrentStateID / put back", std::format("{} / {} / {}", before.first, now.first, read().first));
                    if (now.first != id || now.second != place * 2 || read().first != before.first) {
                        return finish(Step::fail("setCurrentStateID doesn't set the state and its place"));
                    }
                    break;
                }
            }
            return finish(isRow ? Step::pass("each state has its own place, 0 and on, and an ID without a state -1") : Step::fail("the states' places aren't 0, 1, 2 and on"));
        }

        // =========================================================================================================
        // rest-book: a book of the probe's own, opened and closed

        Step book(Context& ctx)
        {
            struct Run
            {
                RE::ObjectRefHandle handle;
                Phase phase;
            };

            auto& run = ctx.state<Run>();
            auto* ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::BookMenu>();
            const auto finish = [&](Step a_step) {
                destroy(ctx, run.handle);
                return a_step;
            };
            if (ctx.step() == 0) {
                if (isOpen) {
                    return Step::skip("the book menu is open already");
                }
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectBOOK>()) {
                    if (form && form->GetModel() && *form->GetModel()) {
                        run.handle = place(ctx, *form, ahead(100.0F, 60.0F));
                        ctx.note("book", std::format("{:08X}", form->GetFormID()));
                        break;
                    }
                }
                return run.handle ? Step::next() : Step::fail("no book was placed");
            }
            const auto reference = refOf(run.handle);
            const auto waited = ctx.step() - run.phase.since;
            switch (run.phase.at) {
            case 0: {
                if (!reference || !reference->Get3D()) {
                    return waited < 240 ? Step::next() : finish(Step::fail("the book has no 3D"));
                }
                const auto& at = reference->Get3D()->world;
                auto* form = reference->GetObjectReference()->As<RE::TESObjectBOOK>();
                RE::BSStringT<char> text;
                text.Set("RE Bench", 0);
                RE::BookMenu::OpenBookMenu(text, nullptr, reference.get(), form, at.translate, at.rotate, at.scale, true);
                return run.phase.to(ctx, 1);
            }
            case 1:
                if (isOpen && waited > 60) {
                    ctx.note("menu", className(ui->GetMenu<RE::BookMenu>().get()));
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    return run.phase.to(ctx, 2);
                }
                return waited < 400 ? Step::next() : finish(Step::fail("OpenBookMenu opened no book menu"));
            default:
                if (!isOpen) {
                    return finish(Step::pass("the book menu opened on the probe's book and closed"));
                }
                return waited < 400 ? Step::next() : finish(Step::fail("the book menu didn't close"));
            }
        }
    }

    REBENCH_PROBE("R21", "rest-actor", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 900,
            .description = "On a settler of the probe's own: SetSwimming, SetFactionRank, CalcCombatWeaponDPS, bhkCharacterController's SetCollisionGroup and SetPosition, "
                           "QueueHead, ClearRunOncePackage, SetEssentialDown, PerformAction by default object",
        },
        actor);

    REBENCH_PROBE("R21", "rest-npc", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESNPC::AddHeadPart, SetTintingData and SetFacialBoneRegionTransform on the player's record, read back and put back",
        },
        npc);

    REBENCH_PROBE("R21", "rest-placed-light", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "a light the probe places: SwitchLight off and on, TESObjectREFR::RemoveLight, ShadowSceneNode::RemoveLight by its NiLight, seen in the scene's lists",
        },
        placedLight);

    REBENCH_PROBE("R21", "rest-world", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 5, .description = "TESObjectCELL::SetImageSpace, BSTextureSet::GetTextureFileID" }, world);

    REBENCH_PROBE("R21", "rest-particle", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 60, .description = "BSTempEffectParticle::Spawn: the effect's class, age and lifetime" }, particle);

    REBENCH_PROBE("R21", "rest-sight", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "BGSObjectVisibilityManager's AddReference and RemoveReference on an object the probe places, against CalculateVisibilityCount" },
        sight);

    REBENCH_PROBE("R21", "rest-health", Safety::Mutating,
        { .kind = Kind::Call, .needs = { "world" }, .frameBudget = 300, .description = "TESObjectREFR::DamageObject on an object the probe places" }, health);

    REBENCH_PROBE("R21", "rest-toolbox", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "BSShaderManager::SetExternalEmittanceRecurse and TESWaterSystem::RemoveWater on a toolbox the probe places" },
        toolbox);

    REBENCH_PROBE("R21", "rest-scripts", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESTopicInfo::GetPrompt, SDirectory2::GetWriter, TESTriggerEvent::GetEventSource, GameVM::ForceFullUpdate",
        },
        scripts);

    REBENCH_PROBE("R21", "rest-weather", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "Sky::PerformWeatherStateOp saves the weather, brings it back after another was forced, and clears it",
        },
        weather);

    REBENCH_PROBE("R21", "rest-shaders", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "CreateVertexShaderFromBuffer and CreatePixelShaderFromBuffer on byte code compiled here, read back",
        },
        shaders);

    REBENCH_PROBE("R21", "rest-state-machine", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 300,
            .description = "hkbStateMachine::getStateIndex and setCurrentStateID on a state machine of a settler of the probe's own",
        },
        stateMachine);

    REBENCH_PROBE("R21", "rest-book", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "BookMenu::OpenBookMenu on a book the probe places; closed again",
        },
        book);
}
