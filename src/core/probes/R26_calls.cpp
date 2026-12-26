// Round 26 (R26), called: actors' answers, a reference's own data and events, critical charge, the interface's texts, the map,
// and the shapes and maths of rendering.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <mutex>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSHeadPart.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSGraphicsUtility.h"
#include "RE/Bethesda/BSScaleformManager.h"
#include "RE/Bethesda/BSShaderUtil.h"
#include "RE/Bethesda/ImageSpaceData.h"
#include "RE/Bethesda/PipboyDataManager.h"
#include "RE/Bethesda/SendHUDMessage.h"
#include "RE/Havok/hclBuffer.h"
#include "RE/Havok/hknpAllHitsCollector.h"
#include "RE/NetImmerse/NiBound.h"
#include "RE/NetImmerse/NiExtraData.h"

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r26_calls
{
    namespace
    {
        using namespace d_common;

        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t GUN = 0x4822;
        using r26_common::Listener;

        bool isNear(const float a_left, const float a_right, const float a_within)
        {
            return std::abs(a_left - a_right) <= a_within;
        }

        Step actorAnswers(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player->GetNPC();
            auto* process = player->currentProcess;
            if (!npc || !process || !process->middleHigh) {
                return Step::skip("the player has no process");
            }

            const auto sex = player->GetAnimationSex();
            const auto* attacks = player->GetAttackDataMap();
            const auto attacksOf = attacks ? className(attacks->get()) : "no map";
            const auto target = player->GetCurrentPackageTarget();
            const auto held = player->GetInteractionHandle();
            ctx.note("player",
                std::format("animation sex {}, attacks {}, package target {}, interaction {}, blood {}, deferred kill {}",
                    std::to_underlying(sex),
                    attacksOf,
                    target ? "some" : "none",
                    held ? "some" : "none",
                    player->HasBlood(),
                    player->IsDeferredKill()));
            if ((sex != RE::SEX::kMale && sex != RE::SEX::kFemale) || attacksOf != "BGSAttackDataMap") {
                return Step::fail("GetAnimationSex or GetAttackDataMap gives no such value");
            }
            if (player->IsDeferredKill() || player->IsBeingRiddenBy(player)) {
                return Step::fail("the player is in a deferred kill, or rides himself");
            }

            std::vector<std::pair<std::uint32_t, const RE::TESForm*>> worn;
            {
                const RE::BSAutoLock lock{ process->middleHigh->equippedItemsLock };
                for (const auto& item : process->middleHigh->equippedItems) {
                    worn.emplace_back(item.equipIndex.index, item.item.object);
                }
            }
            for (const auto& [index, object] : worn) {
                RE::EquippedItem item{ .item = RE::BGSObjectInstance(nullptr, nullptr) };
                const auto first = std::ranges::find(worn, index, &std::pair<std::uint32_t, const RE::TESForm*>::first);
                if (!process->GetEquippedItem(RE::BGSEquipIndex{ index }, item) || item.item.object != first->second) {
                    return Step::fail(std::format("GetEquippedItem doesn't give what is equipped at {}", index));
                }
            }
            RE::EquippedItem none{ .item = RE::BGSObjectInstance(nullptr, nullptr) };
            if (process->GetEquippedItem(RE::BGSEquipIndex{ 77 }, none)) {
                return Step::fail("GetEquippedItem gives an item at an index nothing uses");
            }
            ctx.note("equipped", std::to_string(worn.size()));

            // the answer is what the player has one of: he gets a stimpak first
            f4cf::game::addToInventory(*player, *RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK), 1);
            const auto* before = RE::ActorUtils::GetHealObjectForTarget(*player, false);
            {
                const r26_common::LentStimpakKeyword keyword(*npc);
                const auto* stimpak = RE::ActorUtils::GetHealObjectForTarget(*player, false);
                ctx.note("heals the player",
                    std::format("{} at first, {} with the keyword (lent {})",
                        before ? std::format("{:08X}", before->GetFormID()) : "nothing",
                        stimpak ? std::format("{:08X}", stimpak->GetFormID()) : "nothing",
                        keyword.isLent()));
                if (!keyword.isThere() || !stimpak || stimpak->GetFormID() != STIMPAK || (keyword.isLent() && before)) {
                    return Step::fail("what heals a target isn't the stimpak for one with PlayerCanStimpak and nothing for another");
                }
                if (RE::ActorUtils::HasHealObject(*player) != (player->GetInventoryObjectCount(stimpak) > 0)) {
                    return Step::fail("HasHealObject doesn't agree with the inventory's stimpaks");
                }
            }

            if (player->GetPipboyObject() != player->race->data.pipboyObject.get()) {
                return Step::fail("GetPipboyObject isn't the race's slot");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-actor-answers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the player's animation sex, attacks, equipped items by index, what heals him against his inventory, and his Pip-Boy slot against his race",
            },
            [](Context& ctx) -> Step {
                return actorAnswers(ctx);
            });

        Step combatMaths(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();

            // On level ground the two solutions of a throw add up to a right angle.
            const RE::NiPoint3 level{ 600.0F, 800.0F, 0.0F };
            const float low = RE::CombatUtilities::FindAngleOfProjectile(level, 3000.0F, 1.0F, false);
            const float high = RE::CombatUtilities::FindAngleOfProjectile(level, 3000.0F, 1.0F, true);
            ctx.note("angles", std::format("{} and {}", low, high));
            if (!isNear(std::abs(low) + std::abs(high), std::numbers::pi_v<float> / 2.0F, 0.01F) || std::abs(low) >= std::abs(high)) {
                return Step::fail("the low and the high angle to a level point aren't a right angle together");
            }

            // The bodies are the same in both, so the straight part of the distance grows with the target's position alone.
            const RE::NiPoint3 here{ 0.0F, 0.0F, 0.0F };
            const float close = RE::CombatUtilities::CalculateMeleeDistanceSquared(player, here, player, { 1000.0F, 0.0F, 0.0F });
            const float distant = RE::CombatUtilities::CalculateMeleeDistanceSquared(player, here, player, { 2000.0F, 0.0F, 0.0F });
            const float grown = std::sqrt((std::max)(distant, 0.0F)) - std::sqrt((std::max)(close, 0.0F));
            ctx.note("melee", std::format("{} and {}, {} more", close, distant, grown));
            if (!isNear(grown, 1000.0F, 5.0F) || close > 1000.0F * 1000.0F + 1.0F) {
                return Step::fail("the melee distance doesn't follow the positions");
            }

            // An interior has no borders: he is inside, and what the pointer names is left alone.
            const auto* cell = player->GetParentCell();
            bool notReturning = false;
            const bool isInside = player->CheckInBorderRegion(&notReturning);
            ctx.note("borders", std::format("inside {}, not returning {}", isInside, notReturning));
            if (!isInside || (cell && !cell->IsExterior() && notReturning)) {
                return Step::fail("the player isn't inside the world's borders");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-combat-maths", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description =
                    "the two throw angles to a level point against the right angle they must make, the melee distance of two positions, and the player inside the world's borders",
            },
            [](Context& ctx) -> Step {
                return combatMaths(ctx);
            });

        struct Placed
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * Everything of the probe's reference that is asked at once: why it is wrong, or nothing.
         */
        std::string checkReference(Context& ctx, RE::TESObjectREFR& a_reference)
        {
            const auto extra = a_reference.extraList;
            if (!extra) {
                return "";
            }
            constexpr std::uint32_t FLAG = 1U << 30;
            const bool before = extra->GetExtraFlag(FLAG);
            extra->SetExtraFlag(FLAG, true);
            const bool set = extra->GetExtraFlag(FLAG) && extra->HasType(RE::EXTRA_DATA_TYPE::kFlags);
            extra->SetExtraFlag(FLAG, false);
            const bool cleared = !extra->GetExtraFlag(FLAG);
            if (before || !set || !cleared) {
                return std::format("SetExtraFlag and GetExtraFlag don't agree: {} {} {}", before, set, cleared);
            }
            if (a_reference.HasUsersOtherThan(RE::PlayerCharacter::GetSingleton(), false) || a_reference.SetReceiverFrequency(88.0F)) {
                return "a bobby pin has a user, or is a radio";
            }
            if (extra->GetMaterialSwap() || a_reference.GetQuestObject()) {
                return "a fresh bobby pin has a material swap or is a quest object";
            }

            auto* player = RE::PlayerCharacter::GetSingleton();
            const RE::NiPointer<RE::TESObjectREFR> ours{ &a_reference };
            const RE::NiPointer<RE::TESObjectREFR> who{ player };
            const Listener<RE::TESActivateEvent> activated(RE::TESActivateEvent::GetEventSource(), [&](const RE::TESActivateEvent& a_event) {
                return a_event.objectActivated == ours && a_event.actionRef == who;
            });
            const Listener<RE::TESOpenCloseEvent> opened(RE::TESOpenCloseEvent::GetEventSource(), [&](const RE::TESOpenCloseEvent& a_event) {
                return a_event.ref == ours && a_event.activeRef == who && a_event.opened;
            });
            std::uint32_t projectile = 0;
            for (const auto* form : RE::TESDataHandler::GetSingleton()->formArrays[std::to_underlying(RE::ENUM_FORM_ID::kPROJ)]) {
                if (form) {
                    projectile = form->GetFormID();
                    break;
                }
            }
            const Listener<RE::TESHitEvent> hit(RE::TESHitEvent::GetEventSource(), [&](const RE::TESHitEvent& a_event) {
                return a_event.target == ours && a_event.cause == who && a_event.sourceFormID == GUN && a_event.projectileFormID == projectile && !a_event.usesHitData;
            });
            const Listener<RE::TESBookReadEvent> read(RE::TESBookReadEvent::GetEventSource(), [&](const RE::TESBookReadEvent& a_event) {
                return a_event.ref == ours && a_event.uniqueID == 7 && a_event.ownerID == BOBBY_PIN;
            });
            RE::TESObjectREFR_Events::SendActivate(ours, who);
            RE::TESObjectREFR_Events::SendOpenCloseEvent(ours, who, true);
            RE::TESObjectREFR_Events::SendHit(ours, who, GUN, projectile, RE::BSFixedString(""));
            RE::TESObjectREFR_Events::SendBookRead(ours, 7, BOBBY_PIN);
            ctx.note("events", std::format("{} activate, {} open, {} hit, {} book", activated.seen(), opened.seen(), hit.seen(), read.seen()));
            return activated.seen() == 1 && opened.seen() == 1 && hit.seen() == 1 && read.seen() == 1 ? "" : "a sent event didn't reach its sink with what it was sent with";
        }

        Step reference(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            if (!placed.handle) {
                auto& player = *RE::PlayerCharacter::GetSingleton();
                auto* pin = RE::TESForm::GetFormByID<RE::TESObject>(BOBBY_PIN);
                if (!pin) {
                    return Step::skip("no bobby pin form");
                }
                auto position = player.data.location;
                position.z += 50.0F;
                RE::NiPoint3 angle{};
                placed.handle = RE::ScriptUtil::PlaceAtMeFunctionBase(&player, pin, 1, position, angle, 1.0F, false, false);
                const auto made = placed.handle.get();
                if (!made) {
                    return Step::fail("nothing was placed");
                }
                ctx.ownRef(made->GetFormID());
                if (const auto wrong = checkReference(ctx, *made); !wrong.empty()) {
                    return Step::fail(wrong);
                }
                RE::TaskQueueInterface::GetSingleton()->QueueDisableReference(made.get());
                return Step::next();
            }
            const auto made = placed.handle.get();
            if (made && !made->IsDisabled() && ++placed.waited < 120) {
                return Step::next();
            }
            const bool isDisabled = made && made->IsDisabled();
            ctx.note("disabled after", std::format("{} frames", placed.waited));
            if (made) {
                ctx.destroyRef(made->GetFormID(), [&] {
                    made->SetWantsDelete(true);
                });
            }
            return isDisabled ? Step::pass() : Step::fail("QueueDisableReference didn't disable the reference");
        }

        REBENCH_PROBE("R26", "calls-reference", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "a bobby pin of its own: an extra flag set and cleared, no swap and no quest, an activate, an open, a hit and a book event at sinks of the probe's, "
                               "and the task "
                               "queue's disable",
            },
            [](Context& ctx) -> Step {
                return reference(ctx);
            });

        Step criticals(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const float charge = player->vatsCriticalCharge;
            const auto count = player->vatsCriticalCount;
            const auto most = player->maxVATSCriticalCount;
            player->maxVATSCriticalCount = (std::max)(most, decltype(most){ 1 });
            player->vatsCriticalCharge = 0.0F;
            RE::VATSUtils::IncreaseCriticalCharge(1.5F, false);
            const float raised = player->vatsCriticalCharge;
            const auto kept = player->vatsCriticalCount;
            player->SetVATSCriticalCount(1);
            const auto one = player->vatsCriticalCount;
            RE::VATSUtils::SpendCriticalCharge();
            const auto spent = player->vatsCriticalCount;
            const float left = player->vatsCriticalCharge;
            player->SetVATSCriticalCount(count);
            player->vatsCriticalCharge = charge;
            player->maxVATSCriticalCount = most;
            ctx.note("charge", std::format("{} and {} criticals, then {}; {} to {} with {} left", raised, kept, count, one, spent, left));
            if (!common::fEqual(raised, 1.5F) || kept != count) {
                return Step::fail("IncreaseCriticalCharge didn't add its amount");
            }
            // The Four Leaf Clover kind of perk may give the critical back at once.
            if (one == 1 && spent != 0) {
                return Step::skip("the critical came back at once: a perk");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-criticals", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "VATSUtils' critical charge raised by an amount and one critical spent, read in the player's own fields, which it puts back",
            },
            [](Context& ctx) -> Step {
                return criticals(ctx);
            });

        Step texts(Context& ctx)
        {
            const auto translator = RE::BSScaleformManager::GetSingleton()->GetTranslator();
            if (!translator) {
                return Step::skip("the loader has no translator");
            }
            auto& map = translator->translator.translationMap;
            const RE::BSFixedStringWCS key(L"$REBenchR26");
            const RE::BSFixedStringWCS text(L"RE Bench R26 text");
            translator->translator.AddTranslation(key, text);
            const auto found = map.find(key);
            const bool isThere = found != map.end() && found->second == text;
            map.erase(key);
            if (!isThere) {
                return Step::fail("AddTranslation's line isn't in the translations");
            }

            RE::TESQuest* quest = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                const std::string_view name = form && form->GetFullName() ? form->GetFullName() : "";
                if (!name.empty()) {
                    quest = form;
                    break;
                }
            }
            if (!quest) {
                return Step::skip("no quest has a name");
            }
            RE::XPChangeData change{ 3, 10.0F, 20.0F, false };
            const Listener<RE::HUDNotificationEvent> shown(RE::HUDNotificationEvent::GetEventSource(), [&](const RE::HUDNotificationEvent& a_event) {
                return a_event.quest == quest && a_event.xpChange.has_value() && a_event.xpChange->playerLevel == 3 &&
                       common::fEqual(a_event.xpChange->experiencePointsAdded, 20.0F);
            });
            RE::SendHUDMessage::DisplayQuestComplete(*quest, change);
            ctx.note("quest message", std::format("{} for {:08X}", shown.seen(), quest->GetFormID()));
            return shown.seen() == 1 ? Step::pass() : Step::fail("the quest's message didn't come with its quest and its experience");
        }

        REBENCH_PROBE("R26", "calls-texts", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "a line added to the movies' translations, and a quest completed message with its experience at a sink of the probe's",
            },
            [](Context& ctx) -> Step {
                return texts(ctx);
            });

        Step maps(Context& ctx)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* world = RE::WorldCameraMode::DetermineMapWorld();
            ctx.note("map world", world ? std::format("{:08X} {}", world->GetFormID(), className(world)) : "none");
            if (!world || className(world) != "TESWorldSpace") {
                return Step::fail("DetermineMapWorld gives no worldspace");
            }

            if (!RE::UI::GetSingleton()->GetMenuOpen("PipboyMenu")) {
                RE::NiPoint3 leftTop{ 1.0F, 2.0F, 3.0F };
                RE::NiPoint3 rightTop{ 4.0F, 5.0F, 6.0F };
                RE::NiPoint3 leftBottom{ 7.0F, 8.0F, 9.0F };
                RE::nsPipboy_LocalMap::GetLocalMapCameraExtents(leftTop, rightTop, leftBottom);
                ctx.note("local map", std::format("{} {} {}, {} {} {}", leftTop.x, leftTop.y, leftTop.z, rightTop.x, leftBottom.x, leftBottom.y));
            }

            RE::NiPoint3 low{};
            RE::NiPoint3 high{};
            RE::nsPipboy_LocalMap::GetLoadedAreaExtents(low, high, false);
            ctx.note("loaded area", std::format("{} {} to {} {}", low.x, low.y, high.x, high.y));

            const auto* cell = player->GetParentCell();
            if (cell && cell->IsExterior()) {
                auto* land = const_cast<RE::TESObjectCELL*>(cell)->GetLand();
                float byLand = 0.0F;
                float byWorld = 0.0F;
                if (land && RE::TES::GetSingleton()->GetLandHeight(player->data.location, byWorld)) {
                    const bool has = land->GetLandHeight(player->data.location, byLand);
                    ctx.note("land", std::format("{} {} and {}", has, byLand, byWorld));
                    if (!has || !isNear(byLand, byWorld, 1.0F)) {
                        return Step::fail("the landscape's height isn't the world's");
                    }
                }
            }
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-maps", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the world map's worldspace, the local map's area, and in an exterior the landscape's height against TES'",
            },
            [](Context& ctx) -> Step {
                return maps(ctx);
            });

        Step values(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            using Part = RE::BGSHeadPart::HeadPartType;
            if (!RE::BGSHeadPart::GetMustHeadPartBeUnique(Part::kFace) || RE::BGSHeadPart::GetMustHeadPartBeUnique(Part::kMisc) ||
                RE::BGSHeadPart::GetMustHeadPartBeUnique(Part::kScar)) {
                return Step::fail("the head part types that may repeat aren't misc and scar");
            }

            const auto* flesh = player->GetBloodImpactMaterial(RE::BGSBodyPartDefs::LIMB_ENUM::kTorso);
            const auto* none = player->GetBloodImpactMaterial(RE::BGSBodyPartDefs::LIMB_ENUM::kNone);
            const auto* blood = player->race->bloodImpactMaterial;
            ctx.note("limb material", std::format("{} the race's, {} for no limb", flesh == blood, none == blood));
            if (className(blood) != "BGSMaterialType" || none != blood || className(flesh) != "BGSMaterialType") {
                return Step::fail("the torso has no material, or no limb hasn't the race's own");
            }

            std::uint32_t lists = 0;
            for (auto* list : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSListForm>()) {
                if (!list || ++lists > 200) {
                    continue;
                }
                const auto size = static_cast<std::uint32_t>(list->arrayOfForms.size());
                if (list->GetItemAtFormListIndex(size) || (size && list->GetItemAtFormListIndex(size - 1) != list->arrayOfForms[size - 1])) {
                    return Step::fail(std::format("GetItemAtFormListIndex doesn't give the forms of {:08X}", list->GetFormID()));
                }
            }

            auto* npc = player->GetNPC();
            const auto* destruction = RE::BGSDestructibleObjectForm::GetDestructionForm(npc);
            if (destruction != static_cast<const RE::BGSDestructibleObjectForm*>(npc)) {
                return Step::fail("GetDestructionForm isn't the base's own component");
            }

            const float duration = RE::AnimationSystemUtils::GetAnimationMaxDuration(*player);
            const char* project = RE::BGSAnimationSystemUtils::GetProjectForActor(*player);
            ctx.note("animations", std::format("{} s, {}", duration, project ? project : "null"));
            if (!std::isfinite(duration) || duration < 0.0F || !project || !std::string_view(project).contains(".hkx")) {
                return Step::fail("the player's animations have no length or no project file");
            }

            if (auto* object = player->Get3D()) {
                RE::NiBound bound{};
                RE::Inventory3DManager::CalcWorldBound(object, bound);
                ctx.note("bound", std::format("{} around {} {} {}", bound.fRadius, bound.center.x, bound.center.y, bound.center.z));
                if (!(bound.fRadius >= 0.0F && bound.fRadius < 1000.0F)) {
                    return Step::fail("the bound of the player's 3D is no size");
                }
            }
            ctx.note("can be greeted, busy at a door", std::format("{} {}", player->GetCanForceGreet(), player->QIsBusyActivatingTeleportDoor()));
            ctx.note("lists", std::to_string((std::min)(lists, 200U)));
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-values", Safety::Safe,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description =
                    "head part types, limb materials, the forms of 200 lists against their arrays, the base's destruction component, and the player's animations and bound",
            },
            [](Context& ctx) -> Step {
                return values(ctx);
            });

        struct Light
        {
            bool wasOn = false;
            std::uint32_t phase = 0;
            std::uint32_t waited = 0;
        };

        Step pipboyLight(Context& ctx)
        {
            auto& light = ctx.state<Light>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* tasks = RE::TaskQueueInterface::GetSingleton();
            if (light.phase == 0) {
                light.wasOn = player->IsPipboyLightOn();
                tasks->QueueTogglePipboyLight();
                light.phase = 1;
                return Step::next();
            }
            const bool isOn = player->IsPipboyLightOn();
            const bool isReached = isOn == (light.phase == 1 ? !light.wasOn : light.wasOn);
            if (!isReached && ++light.waited < 200) {
                return Step::next();
            }
            if (!isReached) {
                return light.phase == 1 ? Step::skip("the light didn't change: no Pip-Boy, or its toggle is off") : Step::fail("the second toggle didn't put the light back");
            }
            if (light.phase == 1) {
                light.phase = 2;
                light.waited = 0;
                tasks->QueueTogglePipboyLight();
                return Step::next();
            }
            return Step::pass();
        }

        REBENCH_PROBE("R26", "calls-pipboy-light", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 450,
                .description = "the task queue's Pip-Boy light toggle, twice, against IsPipboyLightOn",
            },
            [](Context& ctx) -> Step {
                return pipboyLight(ctx);
            });

        Step renderMaths()
        {
            RE::NiTransform transform;
            transform.MakeIdentity();
            transform.translate = { 10.0F, 20.0F, 30.0F };
            transform.scale = 2.0F;
            RE::NiBound bound;
            bound.center = { 1.0F, 2.0F, 3.0F };
            bound.fRadius = 5.0F;
            RE::NiBound moved;
            moved.Update(bound, transform);
            if (!isNear(moved.center.x, 12.0F, 0.01F) || !isNear(moved.center.y, 24.0F, 0.01F) || !isNear(moved.center.z, 36.0F, 0.01F) || !isNear(moved.fRadius, 10.0F, 0.01F)) {
                return Step::fail(std::format("NiBound::Update gives {} {} {}, {}", moved.center.x, moved.center.y, moved.center.z, moved.fRadius));
            }

            constexpr std::size_t FLOATS = sizeof(RE::ImageSpaceBaseData) / sizeof(float);
            // a number above three flag bits
            constexpr std::size_t WHOLE = (offsetof(RE::ImageSpaceBaseData, dofData) + offsetof(RE::ImageSpaceBaseData::DepthOfField, mode)) / sizeof(float);
            std::array<float, FLOATS> values{};
            for (std::size_t i = 0; i < FLOATS; ++i) {
                values[i] = static_cast<float>(i + 1);
            }
            RE::ImageSpaceBaseData sum;
            RE::ImageSpaceBaseData data;
            std::memcpy(&data, values.data(), sizeof(data));
            std::memcpy(&sum, values.data(), sizeof(sum));
            RE::ImageSpaceBaseData::WeightedAdd(sum, data, 0.5F);
            std::array<float, FLOATS> got{};
            std::memcpy(got.data(), &sum, sizeof(sum));
            for (std::size_t i = 0; i < FLOATS; ++i) {
                if (i == WHOLE) {
                    const auto whole = static_cast<int>(values[i]);
                    const auto want = (static_cast<int>(static_cast<float>(whole >> 3) * 1.5F) << 3) | (whole & 7);
                    if (static_cast<int>(got[i]) != want) {
                        return Step::fail(std::format("WeightedAdd gives {} for the whole number {}, not {}", got[i], whole, want));
                    }
                } else if (!isNear(got[i], values[i] * 1.5F, 0.001F)) {
                    return Step::fail(std::format("WeightedAdd gives {} for field {}, not {}", got[i], i, values[i] * 1.5F));
                }
            }

            RE::hknpAllHitsCollector collector;
            constexpr std::array FRACTIONS{ 0.75F, 0.25F, 0.5F };
            for (std::size_t i = 0; i < FRACTIONS.size(); ++i) {
                std::memset(static_cast<void*>(&collector.hits._data[i]), 0, sizeof(RE::hknpCollisionResult));
                std::memcpy(static_cast<void*>(&collector.hits._data[i].fraction), &FRACTIONS[i], sizeof(float));
            }
            collector.hits._size = static_cast<std::int32_t>(FRACTIONS.size());
            collector.sortHits();
            std::array<float, FRACTIONS.size()> sorted{};
            for (std::size_t i = 0; i < sorted.size(); ++i) {
                std::memcpy(&sorted[i], static_cast<const void*>(&collector.hits._data[i].fraction), sizeof(float));
            }
            return std::ranges::is_sorted(sorted) ? Step::pass() : Step::fail(std::format("sortHits leaves {} {} {}", sorted[0], sorted[1], sorted[2]));
        }

        REBENCH_PROBE("R26", "calls-render-maths", Safety::Safe,
            {
                .kind = Kind::Call,
                .frameBudget = 5,
                .description = "a bound moved and scaled, image space data added by weight in all its fields, and three hits sorted by their fraction",
            },
            [](Context&) -> Step {
                return renderMaths();
            });

        Step shapes(Context& ctx)
        {
            std::array<std::uint16_t, 3> indices{ 0, 1, 2 };
            std::array<RE::NiPoint3, 3> positions{ RE::NiPoint3{ -10.0F, 0.0F, 0.0F }, RE::NiPoint3{ 10.0F, 0.0F, 0.0F }, RE::NiPoint3{ 0.0F, 0.0F, 10.0F } };
            const RE::NiPointer<RE::BSTriShape> shape{
                RE::BSGraphics::Utility::
                    CreateTriShape(1, indices.data(), 3, positions.data(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, true)
            };
            if (!shape || className(shape.get()) != "BSTriShape") {
                return Step::fail("CreateTriShape gives no shape");
            }
            const auto& counts = shape->GetTriShapeRuntimeData();
            const auto& own = static_cast<const RE::BSGeometry&>(*shape).GetRuntimeData();
            ctx.note("shape",
                std::format("{} triangles, {} vertices, radius {}, {} extra data", counts.numTriangles, counts.numVertices, own.modelBound.fRadius, shape->GetExtraDataSize()));
            if (counts.numTriangles != 1 || counts.numVertices != 3 || own.modelBound.fRadius < 9.9F || own.modelBound.fRadius > 15.0F || shape->GetExtraDataSize() != 1) {
                return Step::fail("the shape hasn't the counts, the bound or the positions it was given");
            }

            const RE::NiColorA red{ 1.0F, 0.0F, 0.0F, 1.0F };
            const RE::NiPointer<RE::NiNode> sphere{ RE::BSShaderUtil::GenerateSphere(50.0F, red, red, 8, 6) };
            if (!sphere) {
                return Step::fail("GenerateSphere gives no node");
            }
            std::uint32_t sides = 0;
            for (const auto& child : sphere->GetRuntimeData().children) {
                auto* side = child ? child->IsTriShape() : nullptr;
                if (side && side->GetTriShapeRuntimeData().numTriangles == 2 * (6 - 1) * 8 &&
                    isNear(static_cast<const RE::BSGeometry&>(*side).GetRuntimeData().modelBound.fRadius, 50.0F, 5.0F)) {
                    ++sides;
                }
            }
            if (sides != 2) {
                return Step::fail(std::format("the sphere has {} sides of 80 triangles and radius 50, not two", sides));
            }

            const RE::NiPointer<RE::BSFadeNode> node{ RE::BSFadeNode::Create() };
            node->name = "REBenchR26";
            node->worldBound.fRadius = 100.0F;
            RE::ConfigureFadeNodeRange(*node, 1.0F, true);
            const float one = node->farDistSqr;
            RE::ConfigureFadeNodeRange(*node, 2.0F, true);
            const float two = node->farDistSqr;
            ctx.note("fade", std::format("{} and {} at twice the range", one, two));
            if (!(two > one)) {
                return Step::fail("twice the range doesn't fade later");
            }

            RE::BSClothUtils::CacheCurrentAVObjectName(*node);
            return node->GetExtraDataSize() == 1 ? Step::pass() : Step::fail("the node's name isn't in an extra data");
        }

        REBENCH_PROBE("R26", "calls-shapes", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description =
                    "a triangle and a sphere made on the graphics card by their counts and bounds, a fade node's range at two factors, and its cached name; nothing is attached",
            },
            [](Context& ctx) -> Step {
                return shapes(ctx);
            });
    }
}
