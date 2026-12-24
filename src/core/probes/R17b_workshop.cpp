// Round 17b (R17b), part workshop: the Workshop, PowerUtils and SplineUtils functions the 1.11.221 PDB names that
// FO4-CommonLib lacked. One probe in the settlement around the player: each query is judged through something its own
// code doesn't read: the recipes' data, the keywords' arrays, FindNearestValidWorkshop and SetSelectedEditItem (tested),
// ItemIsPowerReceiver (tested), the links the probe sets and the settings by name.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

namespace re_bench::probe::r17b_workshop
{
    namespace
    {
        namespace game = f4cf::game;

        constexpr std::uint32_t kSanctuaryWorkbench = 0x000250FE;

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        RE::NiPoint3 ahead(const float a_forward, const float a_right)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * a_forward + std::cos(heading) * a_right;
            position.y += std::cos(heading) * a_forward - std::sin(heading) * a_right;
            return position;
        }

        RE::BGSKeyword* keywordByEditorID(const char* a_editorID)
        {
            for (auto* keyword : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (keyword && _stricmp(keyword->GetFormEditorID(), a_editorID) == 0) {
                    return keyword;
                }
            }
            return nullptr;
        }

        /**
         * Whether a_form's own keyword array (BGSKeywordForm, data only) holds a_keyword.
         */
        bool baseHasKeyword(const RE::TESForm* a_form, const RE::BGSKeyword* a_keyword)
        {
            const auto* keywords = a_form ? a_form->As<RE::BGSKeywordForm>() : nullptr;
            bool found = false;
            if (keywords && a_keyword) {
                keywords->ForEachKeyword([&](RE::BGSKeyword* a_each) {
                    found = a_each == a_keyword;
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        float gameSettingFloat(const char* a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting->GetFloat() : std::numeric_limits<float>::quiet_NaN();
        }

        float iniFloat(const char* a_name)
        {
            const auto* setting = RE::GetINISetting(a_name);
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting->GetFloat() : std::numeric_limits<float>::quiet_NaN();
        }

        std::string gameSettingString(const char* a_name)
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kString ? std::string(setting->GetString()) : std::string();
        }

        void hideMessageBox()
        {
            if (RE::UI::GetSingleton()->GetMenuOpen<RE::MessageBoxMenu>()) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        /**
         * Answers the open message box with its first button (the first workshop mode of a session raises a tutorial
         * box that pauses the game); answers whether one was open.
         */
        bool answerMessageBox()
        {
            const auto ui = RE::UI::GetSingleton();
            if (!ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return false;
            }
            const auto box = ui->GetMenu<RE::MessageBoxMenu>();
            if (auto* menu = static_cast<RE::MessageBoxMenu*>(box.get()); menu && menu->GetCurrentMessage()) {
                menu->OnButtonPress(0);
            } else {
                hideMessageBox();
            }
            return true;
        }

        bool workshopMenuOpen()
        {
            return RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>();
        }

        /**
         * The workshop item the probe places: the first object a workshop recipe makes (a recipe of a bench keyword
         * named Workshop*) that is furniture, a static or an activator, which only workshop recipes make.
         */
        RE::TESBoundObject* recipeObject()
        {
            for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                auto* created = recipe ? recipe->GetCreatedItem() : nullptr;
                auto* object = created ? created->As<RE::TESBoundObject>() : nullptr;
                const auto type = object ? object->GetFormType() : RE::ENUM_FORM_ID::kNONE;
                if (!object || (type != RE::ENUM_FORM_ID::kFURN && type != RE::ENUM_FORM_ID::kSTAT && type != RE::ENUM_FORM_ID::kACTI)) {
                    continue;
                }
                const char* bench = recipe->benchKeyword ? recipe->benchKeyword->GetFormEditorID() : "";
                if (bench && std::string_view(bench).starts_with("Workshop")) {
                    return object;
                }
            }
            return nullptr;
        }

        struct State
        {
            int phase = 0;
            std::uint32_t since = 0;
            RE::ObjectRefHandle workshop;
            RE::BGSKeyword* itemKeyword = nullptr;
            RE::TESBoundObject* recipeBase = nullptr;
            RE::TESBoundObject* plainBase = nullptr;
            std::set<const RE::TESForm*> created;
            RE::ObjectRefHandle linked;
            RE::ObjectRefHandle plain;
            std::optional<RE::NiPoint3> movedFrom;
            bool inAreaStart = false;
            bool withinStart = false;
            bool entered = false;
            std::uint32_t boxSeen = 0;
            std::vector<std::string> bad;
            std::optional<Step> outcome;
        };

        void check(State& a_state, const bool a_ok, std::string a_what)
        {
            if (!a_ok) {
                a_state.bad.push_back(std::move(a_what));
            }
        }

        /**
         * Whether a_recipe makes a_base: its created item is the base, or a form list holding it (a recipe that offers
         * the list's variants, which the engine's recipe map files under each member).
         */
        bool makes(const RE::BGSConstructibleObject* a_recipe, const RE::TESForm* a_base)
        {
            auto* created = a_recipe ? const_cast<RE::BGSConstructibleObject*>(a_recipe)->GetCreatedItem() : nullptr;
            if (created == a_base) {
                return true;
            }
            auto* list = created ? created->As<RE::BGSListForm>() : nullptr;
            return list && list->ContainsItem(a_base);
        }

        /**
         * Whether a_base is a member of a form list some recipe makes.
         */
        bool inCreatedList(const State& a_state, const RE::TESForm* a_base)
        {
            for (const auto* created : a_state.created) {
                auto* list = const_cast<RE::TESForm*>(created)->As<RE::BGSListForm>();
                if (list && list->ContainsItem(a_base)) {
                    return true;
                }
            }
            return false;
        }

        /**
         * The checks that need no workshop mode: links, recipes, keywords, power and the wire's slack.
         */
        void queries(Context& a_ctx, State& a_state, RE::TESObjectREFR& a_workshop, RE::TESObjectREFR& a_linked, RE::TESObjectREFR& a_plain)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();

            // GetWorkshop: the probe's own link by WorkshopItemKeyword, and none on its unlinked item
            check(a_state, RE::Workshop::GetWorkshop(a_linked) == &a_workshop, "GetWorkshop didn't give the workshop the probe linked its item to");
            check(a_state, RE::Workshop::GetWorkshop(a_plain) == nullptr, "GetWorkshop gave a workshop for an unlinked item");

            // IsReferenceWithinBuildableArea against FindNearestValidWorkshop (tested), which takes only a workbench
            // whose buildable area holds the player
            const bool inArea = RE::Workshop::FindNearestValidWorkshop(*player) == &a_workshop;
            const bool within = RE::Workshop::IsReferenceWithinBuildableArea(a_workshop, *player);
            a_ctx.note("buildable area",
                std::format("player: at the start {} (FindNearestValidWorkshop {}), now {} (FindNearestValidWorkshop {})",
                    a_state.withinStart,
                    a_state.inAreaStart,
                    within,
                    inArea));
            check(a_state, within == inArea && a_state.withinStart == a_state.inAreaStart, "IsReferenceWithinBuildableArea disagrees with FindNearestValidWorkshop on the player");

            // the recipes: every form a recipe makes, from the recipes' own data
            check(a_state, RE::Workshop::HasRecipe(a_linked), "HasRecipe false for an object a workshop recipe makes");
            check(a_state, !RE::Workshop::HasRecipe(a_plain), "HasRecipe true for an object no recipe makes");
            auto* recipe = RE::Workshop::GetRecipe(a_linked);
            check(a_state, recipe && recipe->GetCreatedItem() == a_state.recipeBase, "GetRecipe(ref) didn't give a recipe that makes the item's base");
            check(a_state, RE::Workshop::GetRecipe(a_state.recipeBase->GetFormID()) == recipe, "GetRecipe(form ID) gave another recipe than GetRecipe(ref)");
            check(a_state, RE::Workshop::GetRecipe(a_plain) == nullptr, "GetRecipe gave a recipe for an object no recipe makes");
            a_ctx.note("recipe", std::format("{} makes {} (HasRecipe {})", formText(recipe), formText(a_state.recipeBase), RE::Workshop::HasRecipe(a_linked)));

            // the loaded references around: a flag or recipe only on forms a recipe makes; IsScrappingBlocked by the
            // base's own keyword array; ItemInterruptsPower never on a receiver (ItemIsPowerReceiver)
            static const REL::Relocation<RE::BGSKeyword**> scrapBlocked{ REL::RelocationID(835104, 2689924, 835104, 4797212) };
            auto* blockKeyword = *scrapBlocked;
            int seen = 0, flagged = 0, recipes = 0, blocked = 0, baseBlocked = 0, receivers = 0, interrupts = 0, powered = 0;
            std::string sweepBad;
            RE::TES::GetSingleton()->ForEachReferenceInRange(player, 4000.0F, [&](RE::TESObjectREFR* a_ref) {
                if (!a_ref || a_ref->IsDeleted() || !a_ref->GetObjectReference()) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                ++seen;
                const auto* base = a_ref->GetObjectReference();
                const bool has = RE::Workshop::HasRecipe(*a_ref);
                const auto* found = RE::Workshop::GetRecipe(*a_ref);
                flagged += has;
                recipes += found != nullptr;
                const bool actor = a_ref->GetFormType() == RE::ENUM_FORM_ID::kACHR;
                if (!actor && has && !a_state.created.contains(base) && !inCreatedList(a_state, base)) {
                    sweepBad += std::format("HasRecipe {} (base {}) ", formText(a_ref), formText(base));
                }
                if (!actor && found && !makes(found, base)) {
                    sweepBad += std::format("GetRecipe {} (base {}, recipe {} makes {}) ", formText(a_ref), formText(base), formText(found), formText(found->GetCreatedItem()));
                }
                const bool isBlocked = RE::Workshop::IsScrappingBlocked(*a_ref);
                const bool byBase = baseHasKeyword(base, blockKeyword);
                blocked += isBlocked;
                baseBlocked += byBase;
                if (byBase && !isBlocked) {
                    sweepBad += std::format("IsScrappingBlocked {} ", formText(a_ref));
                }
                const bool receiver = RE::PowerUtils::ItemIsPowerReceiver(*a_ref);
                const bool interrupt = RE::PowerUtils::ItemInterruptsPower(*a_ref);
                receivers += receiver;
                interrupts += interrupt;
                if (receiver && interrupt) {
                    sweepBad += std::format("ItemInterruptsPower {} ", formText(a_ref));
                }
                // IsPowered: an item linked to no workshop is never powered
                const bool isPowered = RE::Workshop::IsPowered(*a_ref);
                powered += isPowered;
                if (isPowered && !RE::Workshop::GetWorkshop(*a_ref)) {
                    sweepBad += std::format("IsPowered {} ", formText(a_ref));
                }
                return sweepBad.size() > 300 ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
            });
            a_ctx.note("references around",
                std::format(
                    "{} seen: HasRecipe {}, GetRecipe {}; IsScrappingBlocked {} ({} by the base's keywords, keyword {}); receivers {}, ItemInterruptsPower {}; IsPowered {}",
                    seen,
                    flagged,
                    recipes,
                    blocked,
                    baseBlocked,
                    formText(blockKeyword),
                    receivers,
                    interrupts,
                    powered));
            check(a_state, sweepBad.empty(), "around the player: " + sweepBad);
            check(a_state, seen > 20 && blockKeyword, "too few references around the player, or no scrap-blocking keyword");
            check(a_state,
                !RE::Workshop::IsScrappingBlocked(a_plain) || baseHasKeyword(a_state.plainBase, blockKeyword),
                "IsScrappingBlocked true on the probe's item whose base lacks the keyword");
            check(a_state, !RE::Workshop::IsPowered(a_linked) && !RE::Workshop::IsPowered(a_plain), "IsPowered true on an item of the probe's own with no wire");

            // GetRecipeDisplayName: the created item's full name, or sWireDisplayName (the wire's recipe)
            const auto wireName = gameSettingString("sWireDisplayName");
            int names = 0, wires = 0;
            std::string nameBad;
            for (auto* each : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                auto* made = each ? each->GetCreatedItem() : nullptr;
                if (!made) {
                    continue;
                }
                const char* got = RE::Workshop::GetRecipeDisplayName(*each);
                const std::string_view text = got ? got : "";
                const auto full = RE::TESFullName::GetFullName(*made);
                ++names;
                if (text == full) {
                    continue;
                }
                if (!wireName.empty() && text == wireName) {
                    ++wires;
                    continue;
                }
                if (nameBad.size() < 200) {
                    nameBad += std::format("{} '{}' ", formText(each), text);
                }
            }
            a_ctx.note("GetRecipeDisplayName", std::format("{} recipes, {} named sWireDisplayName ('{}')", names, wires, wireName));
            check(a_state, nameBad.empty() && names > 0 && wires <= 2, "GetRecipeDisplayName: " + nameBad);

            // GetSplineSlack: min slack rising linearly to max slack at the squared max wire length
            const float maxLength = gameSettingFloat("fWorkshopWireMaxLength");
            const float minSlack = iniFloat("fWorkshopSplineMinSlack:Workshop");
            const float maxSlack = iniFloat("fWorkshopSplineMaxSlack:Workshop");
            const float l2 = maxLength * maxLength;
            std::string slackText;
            bool slackOk = !std::isnan(l2) && !std::isnan(minSlack) && !std::isnan(maxSlack) && l2 > 0.0F;
            for (const float x : { 0.0F, 0.25F * l2, 0.5F * l2, l2, 4.0F * l2 }) {
                const float got = RE::SplineUtils::GetSplineSlack(x);
                const float t = (std::min)(x, l2) / l2;
                const float want = minSlack + (maxSlack - minSlack) * t;
                slackText += std::format("{} ", got);
                slackOk = slackOk && std::fabs(got - want) <= 1e-3F * (std::max)(1.0F, std::fabs(want));
            }
            a_ctx.note("GetSplineSlack", std::format("{}(min {}, max {}, max length {})", slackText, minSlack, maxSlack, maxLength));
            check(a_state, slackOk, "GetSplineSlack isn't the settings' linear slack");
        }

        Step finish(Context& a_ctx, State& a_state)
        {
            if (workshopMenuOpen()) {
                if ((a_ctx.frame() - a_state.since) % 60 == 0) {
                    hideMessageBox();
                    RE::Workshop::RequestExitWorkshop(false);
                }
                if (a_ctx.frame() - a_state.since < 600) {
                    return Step::next();
                }
                return Step::fail("WorkshopMenu didn't close; the checks said: " + a_state.outcome->message);
            }
            if (answerMessageBox()) {
                a_state.boxSeen = a_ctx.frame();
            }
            if (a_state.entered && a_ctx.frame() - a_state.boxSeen < 60 && a_ctx.frame() - a_state.since < 900) {
                return Step::next();
            }
            for (auto* handle : { &a_state.linked, &a_state.plain }) {
                if (const auto reference = *handle ? handle->get() : RE::NiPointer<RE::TESObjectREFR>(); reference && !reference->IsDeleted()) {
                    a_ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
                *handle = {};
            }
            if (a_state.movedFrom) {
                // the same worldspace: SetPos per axis puts the player back
                for (const auto& [axis, value] : { std::pair{ 'x', a_state.movedFrom->x }, std::pair{ 'y', a_state.movedFrom->y }, std::pair{ 'z', a_state.movedFrom->z } }) {
                    RE::Console::ExecuteCommand(std::format("player.setpos {} {:.1f}", axis, value).c_str());
                }
                a_state.movedFrom.reset();
            }
            return *a_state.outcome;
        }

        void conclude(Context& a_ctx, State& a_state, std::optional<std::string> a_skip = std::nullopt)
        {
            if (a_skip) {
                a_state.outcome = Step::skip(*a_skip);
            } else if (!a_state.bad.empty()) {
                std::string text;
                for (const auto& each : a_state.bad) {
                    text += each + "; ";
                }
                a_state.outcome = Step::fail(text);
            } else {
                a_state.outcome = Step::pass(
                    "GetWorkshop by the probe's link; IsReferenceWithinBuildableArea as FindNearestValidWorkshop; HasRecipe / GetRecipe x2 by the "
                    "recipes' data; GetRecipeDisplayName as the full names; IsScrappingBlocked by the keyword arrays; ItemInterruptsPower never on a "
                    "receiver; IsPowered never unlinked; GetSplineSlack from its settings; GetWorkshopPickRef / IsSelectedWorkshopItem as "
                    "SetSelectedEditItem left them");
            }
            a_state.since = a_ctx.frame();
        }

        Step workshopQueries(Context& ctx)
        {
            auto& state = ctx.state<State>();
            if (state.outcome) {
                return finish(ctx, state);
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            switch (state.phase) {
            case 0: {
                if (workshopMenuOpen()) {
                    return Step::fail("WorkshopMenu is open already: leave workshop mode first");
                }
                auto* workshop = RE::Workshop::FindNearestValidWorkshop(*player);
                if (!workshop) {
                    workshop = RE::TESForm::GetFormByID<RE::TESObjectREFR>(kSanctuaryWorkbench);
                }
                state.itemKeyword = keywordByEditorID("WorkshopItemKeyword");
                state.recipeBase = recipeObject();
                for (auto* each : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                    if (each && each->GetCreatedItem()) {
                        state.created.insert(each->GetCreatedItem());
                    }
                }
                for (auto* each : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectSTAT>()) {
                    if (each && !state.created.contains(each)) {
                        state.plainBase = each;
                        break;
                    }
                }
                if (!workshop || !workshop->Get3D() || !state.itemKeyword || !state.recipeBase || !state.plainBase) {
                    conclude(ctx, state, "no loaded workshop around the player (coc SanctuaryExt), no WorkshopItemKeyword or no recipe / plain static base");
                    return Step::next();
                }
                state.workshop = RE::ObjectRefHandle(workshop);
                state.inAreaStart = RE::Workshop::FindNearestValidWorkshop(*player) == workshop;
                state.withinStart = RE::Workshop::IsReferenceWithinBuildableArea(*workshop, *player);
                ctx.note("workshop", std::format("{}; recipe base {}, plain base {}", formText(workshop), formText(state.recipeBase), formText(state.plainBase)));
                if (!state.inAreaStart) {
                    state.movedFrom = player->data.location;
                    RE::Console::ExecuteCommand(std::format("player.moveto {:08X}", workshop->GetFormID()).c_str());
                    ctx.note("moved", "the player moved to the workbench and back after");
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1: {
                if (state.movedFrom && waited < 120) {
                    return Step::next();
                }
                const auto linked = game::placeInWorld(*state.recipeBase, ahead(250.0F, 0.0F), player->data.angle.z);
                const auto plain = game::placeInWorld(*state.plainBase, ahead(250.0F, 200.0F), player->data.angle.z);
                for (const auto& handle : { linked, plain }) {
                    if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        ctx.ownRef(reference->GetFormID());
                    }
                }
                state.linked = linked;
                state.plain = plain;
                const auto linkedRef = linked ? linked.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!linkedRef || !plain || !plain.get()) {
                    check(state, false, "the probe's items weren't placed");
                    conclude(ctx, state);
                    return Step::next();
                }
                linkedRef->SetLinkedRef(state.workshop.get().get(), state.itemKeyword);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                const auto workshop = state.workshop.get();
                const auto linked = state.linked.get();
                const auto plain = state.plain.get();
                if (!workshop || !linked || !plain) {
                    check(state, false, "the workshop or the probe's items are gone");
                    conclude(ctx, state);
                    return Step::next();
                }
                if ((!linked->Get3D() || !plain->Get3D()) && waited < 300) {
                    return Step::next();
                }
                queries(ctx, state, *workshop, *linked, *plain);
                // unlinked before workshop mode, so the mode's start takes no item of the probe's into the workshop
                linked->SetLinkedRef(nullptr, state.itemKeyword);
                if (RE::Workshop::FindNearestValidWorkshop(*player) != workshop.get()) {
                    ctx.note("selection", "not judged: the player isn't in the buildable area, so workshop mode can't start");
                    conclude(ctx, state);
                    return Step::next();
                }
                RE::Workshop::StartWorkshop(workshop.get());
                state.entered = true;
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            }
            case 3: {
                answerMessageBox();
                if (!workshopMenuOpen() || waited < 60) {
                    if (waited < 500) {
                        return Step::next();
                    }
                    check(state, false, "WorkshopMenu didn't open");
                    conclude(ctx, state);
                    return Step::next();
                }
                // GetWorkshopPickRef and IsSelectedWorkshopItem read what SetSelectedEditItem (tested) keeps
                const auto plain = state.plain.get();
                const auto linked = state.linked.get();
                if (!plain || !linked) {
                    check(state, false, "the probe's items are gone");
                    conclude(ctx, state);
                    return Step::next();
                }
                const RE::ObjectRefHandle before = *RE::Workshop::PlacementItem;
                const RE::ObjectRefHandle ours(plain.get());
                RE::Workshop::SetSelectedEditItem(ours);
                const auto picked = RE::Workshop::GetWorkshopPickRef();
                const bool selected = RE::Workshop::IsSelectedWorkshopItem(*plain);
                const bool other = RE::Workshop::IsSelectedWorkshopItem(*linked);
                RE::Workshop::SetSelectedEditItem(before);
                const bool after = RE::Workshop::IsSelectedWorkshopItem(*plain);
                ctx.note("selection",
                    std::format("selected {:08X}: GetWorkshopPickRef {:08X}, IsSelectedWorkshopItem {} (the other item {}); back to {:08X}: {}",
                        ours.native_handle(),
                        picked.native_handle(),
                        selected,
                        other,
                        before.native_handle(),
                        after));
                check(state, picked == ours && selected && !other, "GetWorkshopPickRef / IsSelectedWorkshopItem don't give the item SetSelectedEditItem selected");
                check(state, before == ours || !after, "IsSelectedWorkshopItem still true after the selection went back");
                conclude(ctx, state);
                return Step::next();
            }
            default:
                return Step::fail("unknown phase");
            }
        }
    }

    REBENCH_PROBE("R17b", "workshop-queries", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 2400,
            .description = "in a settlement (coc SanctuaryExt): GetWorkshop, HasRecipe, GetRecipe x2, IsPowered on two items of the probe's own (one linked); "
                           "IsReferenceWithinBuildableArea against FindNearestValidWorkshop; HasRecipe / GetRecipe / IsScrappingBlocked / ItemInterruptsPower / IsPowered "
                           "over the references around against the recipes, keyword arrays and ItemIsPowerReceiver; GetRecipeDisplayName on every recipe; GetSplineSlack "
                           "against its settings; GetWorkshopPickRef / IsSelectedWorkshopItem against SetSelectedEditItem in workshop mode. Moves the player to the "
                           "workbench (and back) when outside the buildable area; items deleted after" },
        workshopQueries);
}
