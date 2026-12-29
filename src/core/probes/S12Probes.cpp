// Slice S12: Actor and form helpers. What changes an actor works on a settler of the probe's own, which it deletes again.

#include <cmath>
#include <numbers>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    namespace
    {
        // WorkshopNPC, the game's settler: no faction of it fights the player
        constexpr std::uint32_t SETTLER = 0x20593;
        constexpr std::uint32_t PISTOL = 0x4822;
        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t FRAME_BUDGET = 1500;
        constexpr std::uint32_t FIRST_STACK = static_cast<std::uint32_t>(-1);
        const RE::BGSEquipIndex MAIN_HAND{ 0 };

        std::string className(const void* object)
        {
            const auto rtti = re::rttiName(object);
            return rtti ? rtti->name : object ? "no object" : "null";
        }

        bool isClose(const float left, const float right, const float tolerance)
        {
            return std::abs(left - right) <= tolerance;
        }

        /**
         * What the game's own condition function answers, by its name in the script function table. NaN without one.
         */
        float askCondition(const std::string_view name, RE::TESObjectREFR* subject)
        {
            for (const auto& function : RE::SCRIPT_FUNCTION::GetScriptFunctions()) {
                if (function.functionName && name == function.functionName && function.conditionFunction) {
                    RE::ConditionCheckParams params;
                    params.actionRef = subject;
                    float answer = std::numeric_limits<float>::quiet_NaN();
                    function.conditionFunction(params, nullptr, nullptr, answer);
                    return answer;
                }
            }
            return std::numeric_limits<float>::quiet_NaN();
        }

        /**
         * The settler a probe placed, once its AI runs in full.
         */
        struct PlacedActor
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t since = 0; // the frames since its AI runs
            RE::NiPointer<RE::TESObjectREFR> reference;
            RE::Actor* actor = nullptr;
        };

        /**
         * Places the settler in front of the player on the first call, then waits for its 3D, biped and high process data.
         * Nothing while it waits; an error text, or an empty one once it is ready.
         */
        std::optional<std::string> findActor(Context& ctx, PlacedActor& placed)
        {
            if (ctx.step() == 0) {
                constexpr float DISTANCE = 250.0f;
                auto* base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
                if (!base) {
                    return "there is no settler";
                }
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * DISTANCE;
                position.y += std::cos(player.data.angle.z) * DISTANCE;
                placed.handle = game::placeInWorld(*base, position, player.data.angle.z + std::numbers::pi_v<float>);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return "the settler wasn't placed";
                }
                ctx.ownRef(reference->GetFormID());
                return std::nullopt;
            }
            placed.reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            placed.actor = placed.reference ? placed.reference->As<RE::Actor>() : nullptr;
            const auto* process = placed.actor ? placed.actor->currentProcess : nullptr;
            if (process && process->high && process->middleHigh && placed.actor->Get3D() && placed.actor->biped) {
                ++placed.since;
                return "";
            }
            if (++placed.waited > PLACING_FRAMES) {
                return std::format("no AI after {} frames: actor {}, process {}", PLACING_FRAMES, placed.actor != nullptr, process != nullptr);
            }
            return std::nullopt;
        }

        /**
         * Deletes the settler and answers with the probe's outcome.
         */
        Step finish(Context& ctx, PlacedActor& placed, Step outcome)
        {
            if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            placed = {};
            return outcome;
        }

        /**
         * A probe on a placed settler: check runs each frame from the one its AI runs, and answers when it is done.
         */
        template <class Check>
        Step withActor(Context& ctx, PlacedActor& placed, Check check)
        {
            const auto found = findActor(ctx, placed);
            if (!found) {
                return Step::next();
            }
            if (!found->empty()) {
                return finish(ctx, placed, Step::fail(*found));
            }
            Step answer = check();
            return answer.outcome == Step::Outcome::Next ? answer : finish(ctx, placed, std::move(answer));
        }

        Step outcome(const std::string& error)
        {
            return error.empty() ? Step::pass() : Step::fail(error);
        }

        std::string_view view(const char* text)
        {
            return text ? text : "";
        }

        /**
         * The Laser Musket, whose graph has the variable the engine sets on weapon graphs (iWeaponCharge); without it the
         * pistol, whose graph has none of the names the weapon probe tries.
         */
        RE::TESObjectWEAP* chargedWeapon()
        {
            for (auto* weapon : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectWEAP>()) {
                if (weapon && view(weapon->GetFullName()) == "Laser Musket") {
                    return weapon;
                }
            }
            return RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
        }

        /**
         * TESForm's and BGSNumericIDIndex's functions against GetFormByID and the records. Empty when they fit.
         */
        std::string checkForms(Context& ctx)
        {
            for (const std::uint32_t id : { 0x14u, 0x7u, SETTLER, PISTOL, 0x00FFFFFEu }) {
                if (RE::TESForm::GetFormByNumericID(id) != RE::TESForm::GetFormByID(id)) {
                    return std::format("GetFormByNumericID finds another form for {:X}", id);
                }
                // the index has 22 bits for a form of the base game
                if (id < 0x400000) {
                    RE::BGSNumericIDIndex index;
                    index.SetNumericID(id);
                    if (index.GetNumericID() != id || !index.IsDefault()) {
                        return std::format("the index keeps {:X} as {:X}", id, index.GetNumericID());
                    }
                }
            }
            RE::BGSNumericIDIndex created;
            created.SetNumericID(0xFF000812);
            if (created.GetNumericID() != 0xFF000812 || !created.IsCreated() || created.IsDefault()) {
                return "the index loses a created form's ID";
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto* settler = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER);
            if (!settler || !player->IsActor() || settler->IsActor()) {
                return "IsActor is wrong for the player or a base";
            }
            const auto code = settler->GetFormCode();
            char letters[5]{};
            std::memcpy(letters, &code, sizeof(code));
            ctx.note("form code", letters);
            if (view(letters) != "NPC_" || view(settler->GetFormTypeString()) != "NPC_") {
                return "GetFormCode isn't the record's";
            }
            if (!RE::TESForm::IsDefaultForm(0x14) || !RE::TESForm::IsDefaultForm(0x7FF) || RE::TESForm::IsDefaultForm(0x800) || RE::TESForm::IsDefaultForm(0)) {
                return "IsDefaultForm has another range";
            }
            return {};
        }

        /**
         * The getters of every NPC record against its own fields. Empty when they fit.
         */
        std::string checkNpcs(Context& ctx)
        {
            std::uint32_t named = 0;
            std::uint32_t templated = 0;
            std::uint32_t files = 0;
            for (auto* npc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESNPC>()) {
                if (!npc) {
                    continue;
                }
                const auto own = view(npc->shortName.c_str());
                const auto wantedName = own.empty() ? view(npc->GetFullName()) : own;
                if (view(npc->GetShortName()) != wantedName) {
                    return std::format("{:08X}'s short name is {}", npc->GetFormID(), view(npc->GetShortName()));
                }
                named += !own.empty();

                if (npc->formRace) {
                    const auto wanted = static_cast<std::int16_t>(npc->formRace->data.xpValue + npc->actorData.xpValueOffset);
                    if (npc->GetXPValue(nullptr) != wanted) {
                        return std::format("{:08X} gives {} XP, its records {}", npc->GetFormID(), npc->GetXPValue(nullptr), wanted);
                    }
                }

                for (std::uint32_t place = 0; place < 13; ++place) {
                    const auto flag = static_cast<RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG>(1u << place);
                    auto* special = npc->templateForms ? npc->templateForms[place] : nullptr;
                    auto* wanted = npc->actorData.templateUseFlags.any(flag) ? (special ? special : npc->baseTemplateForm) : nullptr;
                    if (npc->GetTemplateForm(flag) != wanted) {
                        return std::format("{:08X} has another template for {}", npc->GetFormID(), place);
                    }
                    templated += wanted != nullptr;
                }

                char name[260]{};
                if (files < 200 && npc->GetFaceGenGeomFileName(name)) {
                    const auto id = std::format("{:08X}.", npc->GetRootFaceNPC()->GetFormID() & 0xFFFFFF);
                    if (!view(name).contains(id)) {
                        return std::format("{:08X}'s head is {}", npc->GetFormID(), name);
                    }
                    ++files;
                }
            }
            ctx.note("short names, templates, heads", std::format("{}, {}, {}", named, templated, files));
            return named > 0 && templated > 0 && files > 0 ? "" : "nothing to compare";
        }

        /**
         * Relationships, their types and the idles against their records. Empty when they fit.
         */
        std::string checkRecords(Context& ctx)
        {
            auto& data = *RE::TESDataHandler::GetSingleton();
            std::set<int> levels;
            for (const auto* relationship : data.GetFormArray<RE::BGSRelationship>()) {
                const auto level = relationship->GetRelationshipLevel();
                if (level < RE::BGSRelationship::RELATIONSHIP_LEVEL::kLover || level >= RE::BGSRelationship::RELATIONSHIP_LEVEL::kCount) {
                    return std::format("{:08X} has level {}", relationship->GetFormID(), std::to_underlying(level));
                }
                levels.insert(std::to_underlying(level));
            }
            std::uint32_t families = 0;
            for (const auto* type : data.GetFormArray<RE::BGSAssociationType>()) {
                families += (type->flags & std::to_underlying(RE::BGSAssociationType::Flags::kFamily)) != 0;
            }
            ctx.note("relationship levels, family types", std::format("{}, {}", levels.size(), families));
            if (levels.size() < 2) {
                return "the relationships don't read right";
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t holding = 0;
            std::uint32_t playing = 0;
            // TESDataHandler keeps no array of idles: they are in the form map only
            std::vector<RE::TESIdleForm*> idles;
            {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock locker(lock.get());
                if (forms) {
                    for (const auto& [id, form] : *forms) {
                        if (form && form->GetFormType() == RE::ENUM_FORM_ID::kIDLE) {
                            idles.push_back(static_cast<RE::TESIdleForm*>(form));
                        }
                    }
                }
            }
            ctx.note("idles", std::to_string(idles.size()));
            std::uint32_t random = 0;
            for (auto* idle : idles) {
                // an idle that rolls a die (GetRandomPercent), or answers otherwise from one call to the next, is left out
                bool isRandom = false;
                for (const auto* item = idle->conditions.head; item; item = item->next) {
                    isRandom |= (std::to_underlying(item->data.functionData.function.get()) & 0xFFF) == 0x4D;
                }
                const bool alone = idle->CheckConditions(player, nullptr, false);
                if (isRandom || alone != idle->conditions.IsTrue(player, nullptr)) {
                    ++random;
                    continue;
                }
                if (idle->CheckConditions(player, nullptr, true) && !alone) {
                    return std::format("{:08X}'s conditions are another answer", idle->GetFormID());
                }
                RE::ConditionCheckParams params;
                params.actionRef = player;
                const auto* plays = idle->GetIdleToPlay(params, nullptr);
                if (plays && (!alone || plays->GetFormType() != RE::ENUM_FORM_ID::kIDLE)) {
                    return std::format("{:08X} leads to an idle though its conditions fail", idle->GetFormID());
                }
                holding += alone;
                playing += plays != nullptr;
            }
            ctx.note("idles that hold, that play, left out", std::format("{}, {}, {}", holding, playing, random));
            return holding > 0 && playing > 0 ? "" : "no idle's conditions hold";
        }

        /**
         * The prices and the pickpocket chance move the way their inputs say. Empty when they do.
         */
        std::string checkFormulas(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const float poorBuy = RE::AiFormulas::GetBarterValue(100.0f, 1.0f, false, player);
            const float richBuy = RE::AiFormulas::GetBarterValue(100.0f, 10.0f, false, player);
            const float poorSell = RE::AiFormulas::GetBarterValue(100.0f, 1.0f, true, player);
            const float richSell = RE::AiFormulas::GetBarterValue(100.0f, 10.0f, true, player);
            ctx.note("price of 100", std::format("buy {:.1f}, {:.1f}; sell {:.1f}, {:.1f}", poorBuy, richBuy, poorSell, richSell));
            if (poorBuy < richBuy || richBuy < 100.0f || poorSell > richSell || richSell > 100.0f || poorSell <= 0.0f) {
                return "GetBarterValue doesn't move with charisma";
            }
            auto* item = RE::TESForm::GetFormByID(PISTOL);
            const auto light = RE::AiFormulas::ComputePickpocketSuccess(5.0f, 1.0f, 1, 0.0f, player, player, item, false);
            const auto heavy = RE::AiFormulas::ComputePickpocketSuccess(5.0f, 1.0f, 5000, 50.0f, player, player, item, false);
            ctx.note("pickpocket", std::format("{}, {}", light, heavy));
            return light >= heavy && heavy >= 0 && light <= 100 ? "" : "ComputePickpocketSuccess doesn't fall with the value";
        }

        /**
         * The limbs of the settler's 3D there and back, and nothing for no node. Empty when they fit.
         */
        std::string checkLimbs(RE::Actor& actor)
        {
            using enum RE::BGSBodyPartDefs::LIMB_ENUM;
            std::uint32_t limbs = 0;
            for (const auto limb : { kHead1, kLeftArm1, kRightArm1, kLeftLeg1, kRightLeg1 }) {
                if (auto* node = actor.GetNodeFromBodyPart(limb)) {
                    const auto found = actor.GetDamageLocation(node);
                    if (found < kTorso || found >= kTotal || actor.GetNodeFromBodyPart(found) != node) {
                        return std::format("limb {}'s node is limb {}'s", std::to_underlying(limb), std::to_underlying(found));
                    }
                    ++limbs;
                }
            }
            return limbs > 0 && actor.GetDamageLocation(nullptr) == kNone ? "" : "GetDamageLocation finds no limb, or one for nothing";
        }

        /**
         * A fresh settler's getters against its records, its process and its place. Empty when they fit.
         */
        std::string checkGetters(Context& ctx, const PlacedActor& placed)
        {
            auto& actor = *placed.actor;
            auto* npc = actor.GetNPC();
            const auto sex = actor.GetSex();
            ctx.note("sex, transform from graph", std::format("{}, {}", std::to_underlying(sex), actor.GetTransformFromGraph()));
            if (sex != npc->GetSex() || (sex == RE::SEX::kFemale) != npc->IsFemale()) {
                return "GetSex isn't the base's";
            }

            const bool wasGhost = actor.GetGhost();
            const bool hadFlag = npc->actorData.actorBaseFlags.any(RE::ACTOR_BASE_DATA::Flag::kIsGhost);
            npc->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kIsGhost);
            const bool isGhost = actor.GetGhost();
            if (!hadFlag) {
                npc->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kIsGhost);
            }
            if (wasGhost != hadFlag || !isGhost) {
                return std::format("GetGhost is {} without the base's flag and {} with it", wasGhost, isGhost);
            }

            const auto* controller = actor.GetCharController();
            if (!controller || controller != actor.currentProcess->GetCharController()) {
                return "GetCharController isn't the process's";
            }
            if (actor.GetCurrentWeaponPoison(MAIN_HAND) || actor.GetCurrentWeaponEnchantment(MAIN_HAND)) {
                return "a fresh settler has a poison or an enchantment";
            }
            const auto* fireNode = actor.GetFireNode(MAIN_HAND);
            ctx.note("fire node", fireNode ? fireNode->name.c_str() : "none");
            if (fireNode && !re::rttiName(fireNode)) {
                return "GetFireNode gives no object";
            }
            ctx.note("aim model", actor.GetAimModel(MAIN_HAND) ? "there" : "none");
            if (auto error = checkLimbs(actor); !error.empty()) {
                return error;
            }
            if (static_cast<const RE::ActorState&>(actor).IsSwimming() != actor.IsSwimming()) {
                return "the animation swims and the actor doesn't";
            }
            RE::NiPointer<RE::Actor> closest;
            const bool isFound = RE::ProcessLists::GetSingleton()->GetClosestActorWithinRangeOfPoint(actor.data.location, 20.0f, closest);
            return isFound && closest.get() == &actor ? "" : "GetClosestActorWithinRangeOfPoint doesn't find the settler where it stands";
        }

        /**
         * Sets one part's template of the settler's base and puts it back. Empty when GetTemplateForm follows.
         */
        std::string checkTemplate(const PlacedActor& placed)
        {
            constexpr auto FLAG = RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG::kScript;
            auto* npc = placed.actor->GetNPC();
            const auto place = static_cast<std::size_t>(RE::TESActorBaseData::TemplateIndex(FLAG));
            auto* before = npc->templateForms ? npc->templateForms[place] : nullptr;
            const bool hadFlag = npc->actorData.templateUseFlags.any(FLAG);
            auto* other = RE::TESForm::GetFormByID(SETTLER);
            npc->actorData.templateUseFlags.set(FLAG);
            npc->SetTemplateForm(other, FLAG);
            const bool isSet = npc->GetTemplateForm(FLAG) == other && npc->templateForms && npc->templateForms[place] == other;
            npc->SetTemplateForm(before, FLAG);
            if (!hadFlag) {
                npc->actorData.templateUseFlags.reset(FLAG);
            }
            return isSet ? "" : "SetTemplateForm sets another place";
        }

        /**
         * HasObjects for a settler that carries so many of an armor. Empty when it fits.
         */
        std::string checkCarried(Context& ctx, RE::Actor& actor, RE::TESObjectARMO& armor, const std::int32_t count)
        {
            auto type = RE::PACKAGE_OBJECT_TYPE::kNone;
            const bool hasOne = actor.HasObjects(&armor, RE::PACKAGE_OBJECT_TYPE::kNone, 1, 0, type);
            type = RE::PACKAGE_OBJECT_TYPE::kNone;
            const bool hasMore = actor.HasObjects(&armor, RE::PACKAGE_OBJECT_TYPE::kNone, count + 1, 0, type);
            ctx.note(std::format("HasObjects with {}", count), std::format("{}, one more {}", hasOne, hasMore));
            return hasOne == (count > 0) && !hasMore ? "" : std::format("HasObjects is wrong for a settler with {}", count);
        }

        /**
         * The armor rating of the actor and of one item, through the visitor and the two functions. Empty when they agree.
         */
        std::string checkArmor(Context& ctx, RE::Actor& actor, const RE::TESObjectARMO& armor)
        {
            // a negative rating is the engine's mark for one to work out again
            actor.armorRating = -1.0f;
            const float rating = actor.CalcArmorRating();
            RE::ActorUtils::ArmorRatingVisitorBase worn(actor, true);
            float item = -1.0f;
            {
                const RE::BSAutoReadLock lock(actor.inventoryList->rwLock);
                for (const auto& entry : actor.inventoryList->data) {
                    // as TESObjectREFR::ForEachEquippedItem, which CalcArmorRating goes through
                    if (entry.IsEquipped(0)) {
                        worn(entry, FIRST_STACK);
                    }
                    if (entry.object == &armor) {
                        item = actor.CalcArmorRating(entry, 0);
                    }
                }
            }
            // the rating over one limb, asked for with that limb's condition: any other value gives 0
            const float overArm = RE::ActorUtils::GetEquippedArmorDamageResistance(actor, RE::ActorValue::GetSingleton()->leftAttackCondition);
            ctx.note("rating, visited, item, over the left arm", std::format("{:.1f}, {:.1f}, {:.1f}, {:.1f}", rating, worn.rating, item, overArm));
            if (worn.actor != &actor || !worn.checkEquipped || worn.armorPerks <= 0.0f) {
                return "the visitor's members don't read right";
            }
            if (!isClose(rating, actor.armorRating, 0.01f) || !isClose(rating, worn.rating, 0.01f)) {
                return "CalcArmorRating isn't what the visitor adds up";
            }
            return item >= 1.0f && overArm >= 0.0f ? "" : "the armor has no rating";
        }

        /**
         * Damage and healing through the settler's functions against its actor values. Empty when they fit.
         */
        std::string checkValues(Context& ctx, RE::Actor& actor)
        {
            const auto& values = *RE::ActorValue::GetSingleton();
            const auto& health = *values.health;
            const float full = actor.GetActorValue(health);
            actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, health, -3.0f, &actor);
            const float hurt = actor.GetActorValue(health);
            actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, health, 3.0f, &actor);
            if (!isClose(full - hurt, 3.0f, 0.01f) || !isClose(actor.GetActorValue(health), full, 0.01f)) {
                return std::format("ModActorValue took {} of {}", full - hurt, full);
            }

            const auto difficulty = RE::PlayerCharacter::GetSingleton()->GetDifficultyLevel();
            const float factor = RE::GamePlayFormulas::GetDifficultyMultiplier(difficulty, health, false);
            const float adjusted = actor.DifficultyLevelAdjustHealthModifier(10.0f);
            ctx.note("difficulty's factor, 10 adjusted", std::format("{:.3f}, {:.3f}", factor, adjusted));
            if (!isClose(adjusted, 10.0f * factor, 0.01f)) {
                return "DifficultyLevelAdjustHealthModifier has another factor";
            }

            // only damage the player takes or deals is scaled
            const bool isDead = actor.DoDamage(5.0f, &actor);
            const float lost = full - actor.GetActorValue(health);
            actor.RestoreFullHealthAndConditions();
            if (isDead || !isClose(lost, 5.0f, 0.01f)) {
                return std::format("DoDamage took {}, dead {}", lost, isDead);
            }

            if (actor.GetMobilityCrippled() != 0) {
                return "a fresh settler limps";
            }
            auto& leg = *values.rightMobilityCondition;
            actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, leg, -actor.GetActorValue(leg) - 1.0f, &actor);
            const auto crippled = actor.GetMobilityCrippled();
            actor.RestoreFullHealthAndConditions();
            return crippled == 1 && actor.GetMobilityCrippled() == 0 ? "" : std::format("{} legs are crippled for one", crippled);
        }

        struct BipedState
        {
            PlacedActor placed;
            RE::NiPointer<RE::NiAVObject> detached;
        };

        /**
         * The settler's biped: its getters, then the 3D of one slot detached and another's removed. Empty when they fit.
         */
        std::string checkBiped(Context& ctx, BipedState& state)
        {
            auto& actor = *state.placed.actor;
            auto& biped = *actor.biped;
            if (!(biped.GetRequester() == state.placed.handle) || !biped.GetRoot()) {
                return "the biped isn't the settler's";
            }
            const auto slot = RE::BipedAnim::GetBipedObject(&actor, RE::TESForm::GetFormByID(PISTOL), MAIN_HAND);
            ctx.note("the pistol's slot", std::to_string(std::to_underlying(slot)));
            if (slot != RE::BIPED_OBJECT::kWeaponGun) {
                return "a pistol goes in another slot";
            }
            if (RE::PlayerCharacter::GetSingleton()->Is1stPersonBiped(actor.biped)) {
                return "the settler's biped is the player's first-person one";
            }

            std::vector<RE::BIPED_OBJECT> filled;
            for (std::int32_t i = 0; i < std::to_underlying(RE::BIPED_OBJECT::kTotal); ++i) {
                const auto object = static_cast<RE::BIPED_OBJECT>(i);
                const auto* part = biped.GetBipObject(object);
                if (!part->objectGraphManager && biped.SetObjectGraphVariableInt(object, "iState", 0)) {
                    return "SetObjectGraphVariableInt sets a variable of no graph";
                }
                if (part->partClone && part->partClone->parent) {
                    filled.push_back(object);
                }
            }
            ctx.note("slots with 3D", std::to_string(filled.size()));
            if (filled.empty()) {
                return "the settler wears nothing";
            }
            auto* part = biped.GetBipObject(filled.back());
            const auto removed = part->partClone;
            biped.RemovePart(part, false);
            if (part->partClone || removed->parent) {
                return "RemovePart leaves the slot's 3D";
            }
            // put back in the scene by hand, so one slot is enough for both
            auto* root = biped.GetRoot();
            root->AttachChild(removed.get(), false);
            if (!removed->parent) {
                return "the 3D doesn't go back in the scene";
            }
            RE::BipedAnim::RunBiped3DDetach(state.placed.handle, removed.get(), false);
            return removed->parent ? "RunBiped3DDetach leaves the 3D in the scene" : "";
        }

        struct MovingState
        {
            PlacedActor placed;
            std::uint32_t phase = 0;
            std::uint32_t frames = 0;
            float height = 0.0f;
            std::uint32_t jumps = 0;
            std::uint32_t stoodUp = 0;
        };

        /**
         * What Actor::Jump (VR 0xDC4050) reads before it jumps, and the player's place: the jump needs uncrippled legs and
         * the jump action taken by the actor's graph (refused in furniture, a scene or a knock-down) unless the actor is
         * in combat or in the air already.
         */
        std::string jumpState(RE::Actor& a_actor)
        {
            auto* process = a_actor.currentProcess;
            const bool inFurniture = process && static_cast<bool>(process->GetOccupiedFurniture());
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto* cell = player.parentCell;
            return std::format(
                "legs crippled {}, sit state {}, in furniture {}, in a scene {}, life state {}, in combat {}, controller {}, z {:.1f}; "
                "the player's sit state {}, cell {}",
                a_actor.GetMobilityCrippled(),
                std::to_underlying(a_actor.DoGetSitSleepState()),
                inFurniture,
                a_actor.GetCurrentScene() != nullptr,
                std::to_underlying(a_actor.GetLifeState()),
                a_actor.IsInActiveCombat(),
                process && process->GetCharController() ? "yes" : "none",
                a_actor.data.location.z,
                std::to_underlying(player.DoGetSitSleepState()),
                cell && cell->GetFormEditorID() ? cell->GetFormEditorID() : "none");
        }

        /**
         * The settler jumps and gets a goal, each seen in its place or its mover; StopMoving is only called. The jump is
         * asked again every 45 frames while the settler stays down (its graph refuses it in some states), and a settler
         * its package sat down is taken out of the furniture first.
         */
        Step checkMoving(Context& ctx, MovingState& state)
        {
            constexpr std::uint32_t SETTLING_FRAMES = 90;
            constexpr std::uint32_t MOST_FRAMES = 200;
            constexpr std::uint32_t JUMP_AGAIN = 45;
            auto& actor = *state.placed.actor;
            ++state.frames;
            switch (state.phase) {
            case 0:
                if (state.placed.since < SETTLING_FRAMES) {
                    return Step::next();
                }
                if (actor.currentProcess && actor.currentProcess->GetOccupiedFurniture() && state.stoodUp < 3) {
                    ++state.stoodUp;
                    actor.StopInteractingQuick(true, true, true);
                    state.placed.since = SETTLING_FRAMES - 30;
                    return Step::next();
                }
                if (state.stoodUp != 0) {
                    ctx.note("stood up from furniture", std::to_string(state.stoodUp));
                }
                state.height = actor.data.location.z;
                actor.ForceUpdateCachedMovementType();
                actor.Jump(100.0f);
                state.jumps = 1;
                break;
            case 1:
                if (actor.data.location.z < state.height + 15.0f) {
                    if (state.frames > MOST_FRAMES) {
                        ctx.note("the settler after the jumps", jumpState(actor));
                        return Step::fail(std::format("Jump leaves the settler on the ground ({} jumps asked)", state.jumps));
                    }
                    if (state.frames % JUMP_AGAIN == 0) {
                        ++state.jumps;
                        actor.Jump(100.0f);
                    }
                    return Step::next();
                }
                ctx.note("jumps asked", std::to_string(state.jumps));
                if (state.jumps > 1) {
                    ctx.note("the settler once it left the ground", jumpState(actor));
                }
                break;
            case 2:
                if (state.frames < SETTLING_FRAMES) {
                    return Step::next();
                }
                if (!actor.SetPathfindingGoal(RE::PlayerCharacter::GetSingleton()->data.location, actor.parentCell, nullptr, 50.0f, nullptr)) {
                    return Step::fail("SetPathfindingGoal is false: the movement controller didn't take the request");
                }
                break;
            case 3:
                if (!actor.IsPathing()) {
                    return state.frames > MOST_FRAMES ? Step::fail("SetPathfindingGoal starts no path") : Step::next();
                }
                ctx.note("pathing after", std::to_string(state.frames));
                // Only called: the settler goes on walking after it, as its own package paths again, and IsPathing stays
                // true while the mover holds the stop request (PathingRequestStopMoving).
                actor.StopMoving(0.0f);
                return Step::pass();
            default:
                return Step::fail("no such phase");
            }
            ++state.phase;
            state.frames = 0;
            return Step::next();
        }

        /**
         * An action made by the engine's constructor: its members, what it resolves to, and the reference it gives back.
         */
        std::string checkAction(Context& ctx, RE::Actor& actor)
        {
            auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionLook);
            if (!action) {
                return "there is no look action";
            }
            const auto before = actor.QRefCount();
            {
                RE::ScopedActionData data(RE::ActionInput::ACTIONPRIORITY::kTry, &actor, action);
                if (className(data.get()) != "TESActionData" || data->ref.get() != &actor || data->targetRef || data->action != action ||
                    data->priority != RE::ActionInput::ACTIONPRIORITY::kTry || data->idle) {
                    return "the constructor makes another action";
                }
                if (actor.QRefCount() != before + 1) {
                    return "the action holds no reference";
                }
                const bool isDone = data->DoIt();
                ctx.note("look", std::format("{}, event {}, {}", isDone, view(data->animEvent.c_str()), className(data->idle)));
                if (data->idle && data->idle->GetFormType() != RE::ENUM_FORM_ID::kIDLE) {
                    return "the action's idle is no idle";
                }
                if (isDone && !data->idle) {
                    return "the action went through without an idle";
                }
            }
            return actor.QRefCount() == before ? "" : "the destructor keeps a reference";
        }

        struct StaggerState
        {
            PlacedActor placed;
            bool isSent = false;
            std::uint32_t frames = 0;
        };

        /**
         * The attack state set and cleared, then a stagger, seen in the settler's state bits.
         */
        Step checkStagger(Context& ctx, StaggerState& state)
        {
            constexpr std::uint32_t SETTLING_FRAMES = 60;
            constexpr std::uint32_t MOST_FRAMES = 120;
            auto& actor = *state.placed.actor;
            if (state.placed.since < SETTLING_FRAMES) {
                return Step::next();
            }
            if (!state.isSent) {
                actor.SetAttackState(MAIN_HAND, RE::ATTACK_STATE_ENUM::kSwing);
                const std::uint32_t swing = actor.meleeAttackState;
                actor.SetAttackState(MAIN_HAND, RE::ATTACK_STATE_ENUM::kNone);
                const std::uint32_t rest = actor.meleeAttackState;
                if (swing != static_cast<std::uint32_t>(RE::ATTACK_STATE_ENUM::kSwing) || rest != 0) {
                    return Step::fail(std::format("SetAttackState sets {}, then {}", swing, rest));
                }
                auto* action = RE::BGSDefaultObjectManager::GetSingleton()->GetDefaultObject<RE::BGSAction>(RE::DEFAULT_OBJECT::kActionStaggerStart);
                if (!action || actor.staggered) {
                    return Step::fail("there is no stagger action, or the settler staggers already");
                }
                actor.Stagger(3, action, nullptr);
                state.isSent = true;
                return Step::next();
            }
            if (actor.staggered) {
                ctx.note("staggered after", std::to_string(state.frames));
                return Step::pass();
            }
            return ++state.frames > MOST_FRAMES ? Step::fail("the settler doesn't stagger") : Step::next();
        }

        /**
         * The player's own switches, each back as it was. Empty when they read back.
         */
        std::string checkPlayer(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const bool wasDriven = player.aiControlledPackage;
            player.SetAIControlledPackage(true);
            const bool isDriven = player.aiControlledPackage;
            player.SetAIControlledPackage(false);
            if (wasDriven || !isDriven || player.aiControlledPackage) {
                return "SetAIControlledPackage sets another bit";
            }

            const bool hadRadio = RE::RadioManager::QPlayerRadioEnabled();
            player.EnableRadio(false);
            const bool isOff = !RE::RadioManager::QPlayerRadioEnabled() && static_cast<bool>(player.disabledRadio) == hadRadio;
            player.EnableRadio(true);
            ctx.note("radio", hadRadio ? "on" : "off");
            if (!isOff || RE::RadioManager::QPlayerRadioEnabled() != hadRadio || player.disabledRadio) {
                return "EnableRadio doesn't turn the radio off and on again";
            }

            if (player.GetActorDoingPlayerCommand()) {
                return "a companion is commanded";
            }
            if (player.HandlePositionPlayerRequest()) {
                return "a move was queued";
            }
            player.StopHolotape(nullptr);
            player.ClearLastOneHandItems();
            return player.lastOneHandItems.empty() ? "" : "ClearLastOneHandItems keeps items";
        }

        struct LockState
        {
            RE::ObjectRefHandle handle;
            std::int32_t tries = 0;
        };

        /**
         * Tries an easy lock on a container of the probe's own once a frame, with the bobby pins it gives the player and
         * takes back.
         */
        Step checkUnlock(Context& ctx, LockState& state)
        {
            constexpr std::int32_t PINS = 60;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* pin = RE::TESForm::GetFormByID<RE::TESObjectMISC>(BOBBY_PIN);
            if (ctx.step() == 0) {
                for (auto* container : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectCONT>()) {
                    if (container && !view(container->GetModel()).empty()) {
                        state.handle = game::placeInWorld(*container, player.data.location, 0.0f);
                        break;
                    }
                }
                const auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the container wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                if (auto* lock = pin ? reference->AddLock() : nullptr) {
                    lock->baseLevel = 1;
                    lock->numTries = 0;
                    lock->SetLocked(true);
                    player.AddObjectToContainer(pin, nullptr, PINS, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                }
                return Step::next();
            }
            const auto reference = state.handle.get();
            const auto* lock = reference ? reference->GetLock() : nullptr;
            const bool isOpened = lock && player.TryUnlockObject(reference.get(), true);
            const bool isLocked = lock && (lock->flags & std::to_underlying(RE::REFR_LOCK::Flags::kLocked)) != 0;
            ++state.tries;
            if (isLocked && !isOpened && state.tries < PINS) {
                return Step::next();
            }
            // a failed try took one pin
            const auto left = PINS - state.tries + (isOpened ? 1 : 0);
            if (pin && left > 0) {
                RE::TESObjectREFR::RemoveItemData removal(static_cast<RE::TESBoundObject*>(pin), left);
                player.RemoveItem(removal);
            }
            if (reference) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            ctx.note("tries", std::to_string(state.tries));
            return isOpened && !isLocked ? Step::pass() : Step::fail("the lock stays shut");
        }
    }

    REBENCH_PROBE("S12", "forms", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "numeric IDs, form codes, every NPC's short name, XP, templates and head file, the relationships and the idles' conditions are their records'",
        },
        [](Context& ctx) -> Step {
            for (const auto check : { checkForms, checkNpcs, checkRecords, checkFormulas }) {
                if (const auto error = check(ctx); !error.empty()) {
                    return Step::fail(error);
                }
            }
            return Step::pass();
        });

    REBENCH_PROBE("S12", "actor-getters", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler's sex, ghost flag, controller, limbs, place and template are its records', its process's and its 3D's",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                const auto error = checkGetters(ctx, placed);
                return outcome(error.empty() ? checkTemplate(placed) : error);
            });
        });

    REBENCH_PROBE("S12", "inventory", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler given an armor has it by HasObjects; its armor rating is what the visitor adds up; ShouldUseAmmo is the weapon's flag",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                auto& actor = *placed.actor;
                RE::TESObjectARMO* armor = nullptr;
                for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
                    if (form && form->armorData.rating >= 10 && form->GetPlayable(nullptr) && !view(form->GetFullName()).empty()) {
                        armor = form;
                        break;
                    }
                }
                if (!armor) {
                    return Step::fail("there is no armor");
                }
                ctx.note("armor", std::format("{:08X} {}", armor->GetFormID(), view(armor->GetFullName())));
                auto error = checkCarried(ctx, actor, *armor, 0);
                if (error.empty()) {
                    actor.AddObjectToContainer(armor, nullptr, 2, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                    error = checkCarried(ctx, actor, *armor, 2);
                }
                if (error.empty()) {
                    error = checkArmor(ctx, actor, *armor);
                }
                auto* pistol = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
                if (error.empty() && pistol) {
                    const RE::BGSObjectInstanceT<RE::TESObjectWEAP> instance{ pistol, nullptr };
                    if (pistol->weaponData.flags.any(RE::WEAPON_FLAGS::kNPCsUseAmmo) != actor.ShouldUseAmmo(instance)) {
                        error = "ShouldUseAmmo isn't the weapon's flag";
                    }
                }
                if (error.empty() && RE::ActorUtils::PlayerCanStimpak(actor)) {
                    error = "a healthy settler needs a stimpak";
                }
                return outcome(error);
            });
        });

    REBENCH_PROBE("S12", "actor-values", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "ModActorValue with a source, DoDamage, the difficulty's factor and a crippled leg show in a settler's actor values",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                return outcome(checkValues(ctx, *placed.actor));
            });
        });

    REBENCH_PROBE("S12", "biped", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler's biped is its own, a pistol goes in the gun slot, and a slot's 3D leaves the scene by RemovePart and by RunBiped3DDetach",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<BipedState>();
            return withActor(ctx, state.placed, [&] {
                return outcome(checkBiped(ctx, state));
            });
        });

    REBENCH_PROBE("S12", "action", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "ScopedActionData is a TESActionData of the settler, holds and releases it, and DoIt resolves its idle",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                return outcome(checkAction(ctx, *placed.actor));
            });
        });

    REBENCH_PROBE("S12", "moving", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET + 600,
            .description = "a settler leaves the ground by Jump and paths by SetPathfindingGoal; StopMoving is only called",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<MovingState>();
            return withActor(ctx, state.placed, [&] {
                return checkMoving(ctx, state);
            });
        });

    REBENCH_PROBE("S12", "stagger", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "SetAttackState sets a settler's meleeAttackState and Stagger its staggered bit",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<StaggerState>();
            return withActor(ctx, state.placed, [&] {
                return checkStagger(ctx, state);
            });
        });

    REBENCH_PROBE("S12", "teammate", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "SetPlayerTeammate shows in the GetPlayerTeammate condition, and EvaluatePackage leaves the settler with a package",
        },
        [](Context& ctx) -> Step {
            auto& placed = ctx.state<PlacedActor>();
            return withActor(ctx, placed, [&] {
                auto& actor = *placed.actor;
                const float before = askCondition("GetPlayerTeammate", &actor);
                actor.SetPlayerTeammate(true, true, false);
                const float during = askCondition("GetPlayerTeammate", &actor);
                actor.SetPlayerTeammate(false, false, false);
                const float after = askCondition("GetPlayerTeammate", &actor);
                ctx.note("teammate", std::format("{}, {}, {}", before, during, after));
                if (!(before < 0.5f) || !(during > 0.5f) || !(after < 0.5f)) {
                    return Step::fail("the condition doesn't follow SetPlayerTeammate");
                }
                actor.EvaluatePackage(true, false);
                const auto* package = actor.currentProcess->GetPackageThatIsRunning();
                ctx.note("package", className(package));
                return package ? Step::pass() : Step::fail("EvaluatePackage leaves no package");
            });
        });

    struct HitState
    {
        PlacedActor placed;
        float before = -1.0f;
        std::uint32_t frames = 0;
    };

    // CombatHit queues the hit (TaskQueueInterface::QueueActorHitMe): the health falls on a later frame
    REBENCH_PROBE("S12", "combat-hit", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the player's CombatHit takes health from a settler",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t MOST_FRAMES = 60;
            auto& state = ctx.state<HitState>();
            return withActor(ctx, state.placed, [&] {
                const auto& health = *RE::ActorValue::GetSingleton()->health;
                if (state.before < 0.0f) {
                    state.before = state.placed.actor->GetActorValue(health);
                    RE::PlayerCharacter::GetSingleton()->CombatHit(state.placed.actor, MAIN_HAND, nullptr);
                    return Step::next();
                }
                const float lost = state.before - state.placed.actor->GetActorValue(health);
                if (lost <= 0.0f && ++state.frames < MOST_FRAMES) {
                    return Step::next();
                }
                ctx.note("health", std::format("{:.2f}, {:.2f} lost after {} frames", state.before, lost, state.frames));
                return lost > 0.0f ? Step::pass() : Step::fail("the hit takes nothing");
            });
        });

    REBENCH_PROBE("S12", "player", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "SetAIControlledPackage and EnableRadio set the player's bits; no companion is commanded, no move is queued, no one-handed items are kept",
        },
        [](Context& ctx) -> Step {
            return outcome(checkPlayer(ctx));
        });

    REBENCH_PROBE("S12", "unlock", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 200,
            .description = "TryUnlockObject opens an easy lock on the probe's own container, with the bobby pins the probe gives the player",
        },
        [](Context& ctx) -> Step {
            return checkUnlock(ctx, ctx.state<LockState>());
        });

    // The probes below set up a state that lasts: a bounty, a hostile or sitting settler, a grabbed object. The session is
    // thrown away, never saved.
    namespace
    {
        /**
         * A faction that charges the player for assault and pickpocketing, or null.
         */
        RE::TESFaction* findCrimeFaction()
        {
            for (auto* faction : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFaction>()) {
                const auto& values = faction ? faction->crimeData.crimevalues : RE::FACTION_CRIME_DATA_VALUES{};
                if (faction && values.assaultCrimeGold > 0 && values.pickpocketCrimeGold > 0) {
                    return faction;
                }
            }
            return nullptr;
        }

        struct CrimeState
        {
            PlacedActor placed;
            RE::TESFaction* faction = nullptr;
            std::uint32_t goldBefore = 0;
            std::uint32_t frames = 0;
            bool isDone = false;
        };

        /**
         * Gives the settler's base a crime faction, makes it a member and turns the player's crime reporting on, so a crime
         * against it counts. A bounty the player has with the faction is cleared first.
         * The bounty it leaves is the player's.
         */
        std::string prepareCrime(Context& ctx, CrimeState& state)
        {
            state.faction = findCrimeFaction();
            if (!state.faction) {
                return "no faction charges for a crime";
            }
            state.placed.actor->GetNPC()->crimeFaction = state.faction;
            // GetCrimeTrackingFaction takes only a faction the actor is a member of
            state.placed.actor->SetFactionRank(state.faction, 0);
            auto& player = *RE::PlayerCharacter::GetSingleton();
            player.crimeReporting = true;
            // an earlier run's crime leaves a bounty and the player the faction's enemy, so a member would turn hostile
            // without charging the new crime: both are cleared
            player.SetCrimeGoldValue(state.faction, true, 0);
            player.SetCrimeGoldValue(state.faction, false, 0);
            if (state.faction->GetPCAnEnemy()) {
                state.faction->SetPCAnEnemy(false, true);
                ctx.note("enemy", "cleared from an earlier run");
            }
            if (state.placed.actor->GetCrimeTrackingFaction() != state.faction) {
                return "the settler doesn't track crimes for its base's faction";
            }
            state.goldBefore = player.GetCrimeGoldValue(state.faction);
            ctx.note("faction, gold before", std::format("{:08X}, {}", state.faction->GetFormID(), state.goldBefore));
            return {};
        }

        /**
         * Waits for the bounty to rise, or for the settler to turn on the player: either is the crime counted.
         */
        Step checkCrime(Context& ctx, CrimeState& state)
        {
            constexpr std::uint32_t MOST_FRAMES = 600;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto gold = player.GetCrimeGoldValue(state.faction);
            const bool isHostile = state.placed.actor->GetHostileToActor(&player);
            if (gold > state.goldBefore || isHostile) {
                ctx.note("gold after, hostile", std::format("{}, {}", gold, isHostile));
                return gold > state.goldBefore ? Step::pass() : Step::fail("the settler turned hostile, but the bounty didn't rise");
            }
            if (++state.frames <= MOST_FRAMES) {
                return Step::next();
            }
            ctx.note("in combat", state.placed.actor->IsInActiveCombat() ? "yes" : "no");
            return Step::fail("no bounty and no hostility");
        }

        struct SprintState
        {
            std::uint32_t frames = 0;
            float before = 0.0f;
            std::uint32_t moveMode = 0;
        };

        /**
         * The player sprints by its move bits, and UpdateSprinting takes action points for it.
         */
        Step checkSprint(Context& ctx, SprintState& state)
        {
            constexpr std::uint32_t SPRINT_BIT = 0x100; // what IMovementState::DoGetSprinting reads
            constexpr std::uint32_t FRAMES = 30;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto& points = *RE::ActorValue::GetSingleton()->actionPoints;
            auto& stateBits = static_cast<RE::ActorState&>(player);
            if (ctx.step() == 0) {
                state.moveMode = stateBits.moveMode;
                state.before = player.GetActorValue(points);
            }
            stateBits.moveMode = stateBits.moveMode | SPRINT_BIT;
            player.UpdateSprinting();
            stateBits.moveMode = state.moveMode;
            if (++state.frames < FRAMES) {
                return Step::next();
            }
            const float after = player.GetActorValue(points);
            player.RestoreActorValue(points, state.before - after);
            ctx.note("action points", std::format("{:.2f} to {:.2f}", state.before, after));
            return after < state.before ? Step::pass() : Step::fail("sprinting took no action points");
        }

        struct FurnitureState
        {
            RE::ObjectRefHandle chair;
            std::uint32_t phase = 0;
            std::uint32_t frames = 0;
        };

        /**
         * A chair of the game's, placed in front of the player.
         */
        std::string placeChair(Context& ctx, FurnitureState& state)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            for (auto* furniture : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                if (furniture && view(furniture->GetFullName()).contains("Chair") && !view(furniture->GetModel()).empty()) {
                    auto position = player.data.location;
                    position.x += std::sin(player.data.angle.z) * 100.0f;
                    position.y += std::cos(player.data.angle.z) * 100.0f;
                    state.chair = game::placeInWorld(*furniture, position, player.data.angle.z);
                    break;
                }
            }
            const auto chair = state.chair ? state.chair.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!chair) {
                return "no chair was placed";
            }
            ctx.ownRef(chair->GetFormID());
            return {};
        }

        /**
         * The player sits in the chair by activating it, SetSitSleepState has it want to stand, and StopInteractingQuick
         * takes it out at once. An NPC doesn't sit by ActivateRef: its packages lead it to furniture.
         */
        Step checkFurniture(Context& ctx, FurnitureState& state)
        {
            constexpr std::uint32_t MOST_FRAMES = 600;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const auto chair = state.chair ? state.chair.get() : RE::NiPointer<RE::TESObjectREFR>();
            ++state.frames;
            switch (state.phase) {
            case 0:
                if (auto error = placeChair(ctx, state); !error.empty()) {
                    return Step::fail(error);
                }
                break;
            case 1:
                if (!chair || !chair->Get3D()) {
                    return state.frames > MOST_FRAMES ? Step::fail("the chair has no 3D") : Step::next();
                }
                chair->ActivateRef(&player, nullptr, 1, false, false, false);
                break;
            case 2:
                if (!(player.currentProcess->GetOccupiedFurniture() == state.chair)) {
                    if (state.frames <= MOST_FRAMES) {
                        return Step::next();
                    }
                    ctx.note("chair, sit state", std::format("{:08X}, {}", chair ? chair->GetObjectReference()->GetFormID() : 0u, std::to_underlying(player.DoGetSitSleepState())));
                    return Step::fail("the player doesn't sit down, so StopInteractingQuick can't be tried");
                }
                {
                    // the actor's own state, read through its ActorState virtual
                    const auto sitting = player.DoGetSitSleepState();
                    player.currentProcess->SetSitSleepState(&player, RE::SIT_SLEEP_STATE::kWantToStand);
                    const auto standing = player.DoGetSitSleepState();
                    ctx.note("sitting after, sit state, then", std::format("{}, {}, {}", state.frames, std::to_underlying(sitting), std::to_underlying(standing)));
                    if (standing != RE::SIT_SLEEP_STATE::kWantToStand) {
                        return Step::fail("SetSitSleepState doesn't set the actor's state");
                    }
                    player.StopInteractingQuick(true, true, true);
                    return player.currentProcess->GetOccupiedFurniture() ? Step::fail("the player keeps the chair") : Step::pass();
                }
            default:
                return Step::fail("no such phase");
            }
            ++state.phase;
            state.frames = 0;
            return Step::next();
        }

        struct CommandState
        {
            PlacedActor placed;
            std::uint32_t frames = 0;
        };

        /**
         * The settler as a companion: a favor and a travel command, each seen in the process's command type.
         */
        Step checkCommands(Context& ctx, CommandState& state)
        {
            constexpr std::uint32_t SETTLING_FRAMES = 60;
            auto& actor = *state.placed.actor;
            auto& process = *actor.currentProcess;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (++state.frames < SETTLING_FRAMES) {
                return Step::next();
            }
            actor.SetPlayerTeammate(true, true, false);
            actor.InitiateFavorPackage(player, RE::COMMAND_TYPE::kCall);
            const auto favor = process.GetCommandType();
            actor.InitiateCommandModeTravelPackage(player, RE::COMMAND_TYPE::kMove);
            const auto travel = process.GetCommandType();
            ctx.note("command types", std::format("{}, {}", std::to_underlying(favor), std::to_underlying(travel)));
            if (favor != RE::COMMAND_TYPE::kCall || travel != RE::COMMAND_TYPE::kMove) {
                return Step::fail("the command types aren't the ones asked for");
            }
            return Step::pass();
        }

        struct GrabState
        {
            RE::ObjectRefHandle handle;
            std::uint32_t tries = 0;
            std::uint32_t frames = 0;
        };

        /**
         * Places a loose object in front of the player, which the player grabs once it has collision, and lets go again.
         */
        Step checkGrab(Context& ctx, GrabState& state)
        {
            constexpr std::uint32_t MOST_FRAMES = 300;
            constexpr std::uint32_t MOST_TRIES = 8;
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                auto& objects = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>();
                for (std::uint32_t i = state.tries; i < objects.size() && !state.handle; ++i) {
                    if (objects[i] && !view(objects[i]->GetModel()).empty() && objects[i]->GetPlayable(nullptr)) {
                        auto position = player.data.location;
                        position.x += std::sin(player.data.angle.z) * 80.0f;
                        position.y += std::cos(player.data.angle.z) * 80.0f;
                        position.z += 90.0f;
                        state.handle = game::placeInWorld(*objects[i], position, 0.0f);
                        state.tries = i + 1;
                    }
                }
                reference = state.handle ? state.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no object was placed");
                }
                ctx.ownRef(reference->GetFormID());
                state.frames = 0;
                return Step::next();
            }
            auto* root = reference->Get3D();
            if (!root || !root->collisionObject) {
                if (++state.frames < MOST_FRAMES / MOST_TRIES) {
                    return Step::next();
                }
                // an object without collision can't be grabbed: try the next one
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
                state.handle = {};
                return state.tries < MOST_TRIES * 50 ? Step::next() : Step::fail("no object got collision");
            }
            const bool isGrabbed = player.CreateMouseSpring(reference.get(), RE::PlayerCharacter::GrabbingType::kNormal, 80.0f, root, reference->data.location);
            const auto springs = player.grabSprings.size();
            const bool isHeld = player.grabbedObject == state.handle;
            player.DestroyMouseSprings();
            ctx.note("grab",
                std::format("{:08X}: {}, {} springs, held {}; after letting go {}",
                    reference->GetObjectReference()->GetFormID(),
                    isGrabbed,
                    springs,
                    isHeld,
                    player.grabSprings.size()));
            ctx.destroyRef(reference->GetFormID(), [&] {
                game::deleteReference(*reference);
            });
            if (!isGrabbed || springs == 0 || !isHeld) {
                return Step::fail("CreateMouseSpring holds nothing");
            }
            return player.grabSprings.empty() ? Step::pass() : Step::fail("DestroyMouseSprings keeps a spring");
        }

        struct WeaponState
        {
            PlacedActor placed;
            bool isEquipped = false;
            std::uint32_t frames = 0;
        };

        /**
         * The settler's equipped stack of a weapon, or null.
         */
        RE::BGSInventoryItem::Stack* equippedStack(RE::Actor& actor, const RE::TESForm* weapon)
        {
            const RE::BSAutoReadLock lock(actor.inventoryList->rwLock);
            for (auto& item : actor.inventoryList->data) {
                for (auto* stack = item.object == weapon ? item.stackData.get() : nullptr; stack; stack = stack->nextStack.get()) {
                    if (stack->IsEquipped()) {
                        return stack;
                    }
                }
            }
            return nullptr;
        }

        /**
         * Puts a poison on a stack, as the engine's own extra data: the vtable, the type, the dose and the poison.
         */
        RE::ExtraPoison* addPoison(RE::ExtraDataList& extra, RE::AlchemyItem* poison)
        {
            auto* memory = static_cast<std::byte*>(RE::malloc(sizeof(RE::ExtraPoison)));
            std::memset(memory, 0, sizeof(RE::ExtraPoison));
            static REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE::ExtraPoison[0] };
            *reinterpret_cast<std::uintptr_t*>(memory) = vtable.address();
            memory[0x12] = static_cast<std::byte>(RE::EXTRA_DATA_TYPE::kPoison);
            auto* added = reinterpret_cast<RE::ExtraPoison*>(memory);
            added->count = 1;
            added->poison = poison;
            extra.AddExtra(added);
            return added;
        }

        /**
         * With the pistol equipped: its graph variable read back, its aim model, an enchantment of its form and a poison on
         * its stack, each found by the getters. Empty when they are.
         */
        std::string checkWeapon(Context& ctx, RE::Actor& actor)
        {
            auto* pistol = chargedWeapon();
            if (actor.GetCurrentWeapon(MAIN_HAND).object != pistol) {
                return "the settler doesn't hold the weapon";
            }
            // AimModel has no vtable: the one of the main hand's EquippedWeaponData, by RTTI
            const RE::AimModel* wanted = nullptr;
            {
                auto& middleHigh = *actor.currentProcess->middleHigh;
                const RE::BSAutoLock lock{ middleHigh.equippedItemsLock };
                for (const auto& item : middleHigh.equippedItems) {
                    if (item.equipIndex.index == MAIN_HAND.index && className(item.data.get()) == "EquippedWeaponData") {
                        wanted = static_cast<const RE::EquippedWeaponData*>(item.data.get())->aimModel;
                    }
                }
            }
            auto* model = actor.GetAimModel(MAIN_HAND);
            ctx.note("aim model", wanted ? "there" : "none");
            if (!model || model != wanted) {
                return "GetAimModel isn't the equipped weapon data's aim model";
            }

            // The graph's own getter (IAnimationGraphManagerHolder::GetGraphVariableImplInt) finds only a variable the
            // graph has; the setter answers true for any. Each of these the pistol's graph has is set and read back.
            std::uint32_t graphs = 0;
            std::string variables;
            for (std::int32_t i = 0; i < std::to_underlying(RE::BIPED_OBJECT::kTotal); ++i) {
                const auto slot = static_cast<RE::BIPED_OBJECT>(i);
                auto* graph = actor.biped->GetBipObject(slot)->objectGraphManager.get();
                if (!graph) {
                    continue;
                }
                ++graphs;
                for (const auto* name : { "iWeaponCharge",
                         "iReloadState",
                         "iState",
                         "iSyncIdleLocomotion",
                         "iSyncSprintState",
                         "iSyncTurnState",
                         "iAmmoCount",
                         "iShotsFired",
                         "iWeaponState",
                         "iGunGripState",
                         "iMagazineCount",
                         "iReloadType",
                         "iRightHandType",
                         "iLeftHandType",
                         "iWantBlock",
                         "iChargeLevel",
                         "iFireMode",
                         "iLoadedAmmo" }) {
                    const RE::BSFixedString variable(name);
                    std::int32_t original = 0;
                    if (!graph->GetGraphVariableImplInt(variable, original)) {
                        continue;
                    }
                    std::int32_t read = -1;
                    const bool isSet = actor.biped->SetObjectGraphVariableInt(slot, variable, original + 7);
                    graph->GetGraphVariableImplInt(variable, read);
                    actor.biped->SetObjectGraphVariableInt(slot, variable, original);
                    if (!isSet || read != original + 7) {
                        return std::format("slot {}'s {} reads {} after {} was set", i, name, read, original + 7);
                    }
                    variables += std::format("{}{} {}", variables.empty() ? "" : ", ", i, name);
                }
            }
            ctx.note("weapon graphs, variables set", std::format("{}; {}", graphs, variables));
            if (graphs == 0 || variables.empty()) {
                return "the pistol has no graph, or none of the variables";
            }

            auto& enchantable = static_cast<RE::TESEnchantableForm&>(*pistol);
            auto* before = enchantable.GetBaseEnchanting();
            auto& enchantments = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::EnchantmentItem>();
            auto* enchantment = enchantments.empty() ? nullptr : enchantments.front();
            enchantable.SetBaseEnchanting(enchantment);
            const auto* found = actor.GetCurrentWeaponEnchantment(MAIN_HAND);
            enchantable.SetBaseEnchanting(before);
            if (!enchantment || found != enchantment) {
                return "GetCurrentWeaponEnchantment isn't the weapon's enchantment";
            }

            auto* stack = equippedStack(actor, pistol);
            auto& potions = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::AlchemyItem>();
            if (!stack || !stack->extra || potions.empty()) {
                return "the equipped stack has no extra data, or there are no potions";
            }
            if (actor.GetCurrentWeaponPoison(MAIN_HAND)) {
                return "the stack has a poison already";
            }
            addPoison(*stack->extra, potions.front());
            return actor.GetCurrentWeaponPoison(MAIN_HAND) == potions.front() ? "" : "GetCurrentWeaponPoison isn't the stack's poison";
        }

        /**
         * GetTransformFromGraph against the two flags it is made of, set by hand and put back in the same frame.
         */
        std::string checkGraphDriven(Context& ctx, RE::Actor& actor)
        {
            constexpr auto UPDATE = RE::Actor::BOOL_FLAGS::kShouldAnimGraphUpdate;
            auto& high = *actor.currentProcess->high;
            const bool hadFlag = actor.boolFlags.any(UPDATE);
            const bool wasDriven = high.lastGraphDriven;
            actor.boolFlags.reset(UPDATE);
            high.lastGraphDriven = true;
            const bool withoutUpdate = actor.GetTransformFromGraph();
            actor.boolFlags.set(UPDATE);
            const bool driven = actor.GetTransformFromGraph();
            if (!hadFlag) {
                actor.boolFlags.reset(UPDATE);
            }
            high.lastGraphDriven = wasDriven;
            ctx.note("from graph without the update flag, with it", std::format("{}, {}", withoutUpdate, driven));
            return !withoutUpdate && driven ? "" : "GetTransformFromGraph doesn't follow lastGraphDriven and the update flag";
        }

        struct HolotapeState
        {
            RE::BGSNote* note = nullptr;
            std::uint32_t next = 0;
            std::uint32_t tried = 0;
            std::uint32_t frames = 0;
        };
    }

    REBENCH_PROBE("S12", "attack-alarm", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "AttackAlarm for the player's assault on a settler with a crime faction raises the player's bounty with it, or turns the settler hostile",
        },
        [](Context& ctx) -> Step {
            // The victim charges the assault only once it detects the attacker (Actor::RequestDetectionLevel), which takes
            // the fresh settler some frames: the alarm is sent again every second until the bounty rises.
            constexpr std::uint32_t SETTLING_FRAMES = 60;
            auto& state = ctx.state<CrimeState>();
            return withActor(ctx, state.placed, [&] {
                if (state.placed.since < SETTLING_FRAMES) {
                    return Step::next();
                }
                if (!state.isDone) {
                    if (auto error = prepareCrime(ctx, state); !error.empty()) {
                        return Step::fail(error);
                    }
                    state.isDone = true;
                }
                if (state.frames % SETTLING_FRAMES == 0) {
                    state.placed.actor->AttackAlarm(RE::PlayerCharacter::GetSingleton(), false);
                    ctx.note("alarms", std::to_string(state.frames / SETTLING_FRAMES + 1));
                }
                return checkCrime(ctx, state);
            });
        });

    REBENCH_PROBE("S12", "pickpocket-alarm", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "the player's PickpocketAlarm on a settler with a crime faction raises the player's bounty with it, or turns the settler hostile",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<CrimeState>();
            return withActor(ctx, state.placed, [&] {
                if (!state.isDone) {
                    if (auto error = prepareCrime(ctx, state); !error.empty()) {
                        return Step::fail(error);
                    }
                    RE::BGSObjectInstance item(RE::TESForm::GetFormByID(PISTOL), nullptr);
                    RE::PlayerCharacter::GetSingleton()->PickpocketAlarm(state.placed.actor, &item, 1);
                    state.isDone = true;
                }
                return checkCrime(ctx, state);
            });
        });

    REBENCH_PROBE("S12", "sprint", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description = "UpdateSprinting takes the player's action points while its sprint bit is set, and they are given back",
        },
        [](Context& ctx) -> Step {
            return checkSprint(ctx, ctx.state<SprintState>());
        });

    REBENCH_PROBE("S12", "furniture", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET + 900,
            .description = "the player sits in a chair the probe placed, SetSitSleepState has it want to stand, and StopInteractingQuick takes it out at once",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<FurnitureState>();
            const auto answer = checkFurniture(ctx, state);
            if (answer.outcome != Step::Outcome::Next) {
                if (const auto chair = state.chair ? state.chair.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(chair->GetFormID(), [&] {
                        game::deleteReference(*chair);
                    });
                }
            }
            return answer;
        });

    REBENCH_PROBE("S12", "commands", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler made a teammate takes a favor and a travel command: the process's command type is the one asked for",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<CommandState>();
            return withActor(ctx, state.placed, [&] {
                return checkCommands(ctx, state);
            });
        });

    REBENCH_PROBE("S12", "grab", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 600,
            .description = "CreateMouseSpring holds an object the probe placed by a spring, and DestroyMouseSprings lets it go",
        },
        [](Context& ctx) -> Step {
            return checkGrab(ctx, ctx.state<GrabState>());
        });

    REBENCH_PROBE("S12", "weapon", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = FRAME_BUDGET,
            .description = "a settler with the pistol: its graph variable reads back, it has an aim model, and an enchantment and a poison put on it are found",
        },
        [](Context& ctx) -> Step {
            auto& state = ctx.state<WeaponState>();
            return withActor(ctx, state.placed, [&] {
                constexpr std::uint32_t MOST_FRAMES = 300;
                auto& actor = *state.placed.actor;
                auto* pistol = chargedWeapon();
                ctx.note("weapon", std::string(view(pistol->GetFullName())));
                if (!state.isEquipped) {
                    actor.AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                    const RE::BGSObjectInstance instance(pistol, nullptr);
                    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, instance, 0, 1, nullptr, false, true, false, true, false);
                    state.isEquipped = true;
                    return Step::next();
                }
                const bool isHeld = actor.GetCurrentWeapon(MAIN_HAND).object == pistol && actor.biped->GetBipObject(RE::BIPED_OBJECT::kWeaponGun)->partClone;
                if (!isHeld) {
                    return ++state.frames > MOST_FRAMES ? Step::fail("the settler doesn't take the pistol") : Step::next();
                }
                const auto error = checkWeapon(ctx, actor);
                return outcome(error.empty() ? checkGraphDriven(ctx, actor) : error);
            });
        });

    REBENCH_PROBE("S12", "holotape", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 400,
            .description = "a scene holotape the player plays is the playing one, and StopHolotape stops it",
        },
        [](Context& ctx) -> Step {
            constexpr std::uint32_t MOST_FRAMES = 30;
            constexpr std::uint32_t MOST_TAPES = 8;
            auto& state = ctx.state<HolotapeState>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            if (!state.note) {
                // PlayHolotape plays the scene of a scene holotape (BGSNote::GetNoteScene), nothing else
                auto& notes = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>();
                for (; state.next < notes.size() && !state.note; ++state.next) {
                    if (notes[state.next] && notes[state.next]->GetNoteScene()) {
                        state.note = notes[state.next];
                    }
                }
                if (!state.note || ++state.tried > MOST_TAPES) {
                    return Step::fail(std::format("none of {} scene holotapes plays", state.tried - 1));
                }
                player.PlayHolotape(state.note);
                state.frames = 0;
                return Step::next();
            }
            if (!player.IsHolotapePlaying(state.note)) {
                if (++state.frames > MOST_FRAMES) {
                    player.StopHolotape(state.note);
                    state.note = nullptr;
                }
                return Step::next();
            }
            // null stops currHolotape, which PlayHolotape doesn't set
            player.StopHolotape(state.note);
            ctx.note("holotape, tries", std::format("{:08X}, {}", state.note->GetFormID(), state.tried));
            // StopHolotape marks the scene stopped and keeps currHolotape
            return !player.IsHolotapePlaying(state.note) ? Step::pass() : Step::fail("StopHolotape leaves it playing");
        });
}
