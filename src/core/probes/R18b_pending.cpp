// Round 18b (R18b), part pending: the bindings drafted for pending rows whose blocker a later round removed. Each is
// judged through something its own code doesn't read: the object's RTTI, the name the engine's constructor gave a
// default object, TESForm::GetFormByID (tested), NiNode's children (tested), a cell's interior flag and StartWorkshop (tested).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <cstdint>
#include <cstring>
#include <format>
#include <string>
#include <string_view>

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r18b_pending
{
    namespace
    {
        std::string classOf(const void* a_object)
        {
            if (!a_object) {
                return "null";
            }
            const auto name = re::rttiName(a_object);
            return name ? name->name : "no RTTI";
        }

        struct Checks
        {
            std::string failed;

            void check(const bool a_ok, const std::string& a_what)
            {
                if (!a_ok) {
                    failed += (failed.empty() ? "" : "; ") + a_what;
                }
            }
        };

        /**
         * The three default objects are static BGSDefaultObject instances: each must be one by its RTTI and carry the
         * name its constructor was given (the strings next to its constructor call).
         */
        void defaultObjects(Context& a_ctx, Checks& a_checks)
        {
            struct Entry
            {
                const char* binding;
                RE::BGSDefaultObject* object;
                std::string_view name;
            };

            const Entry entries[] = {
                { "Workshop::WorkshopAlwaysShowIcon", RE::Workshop::WorkshopAlwaysShowIcon.get(), "WorkshopAlwaysShowIcon" },
                { "Workshop::WorkshopMenuRootFormList", RE::Workshop::WorkshopMenuRootFormList.get(), "WorkshopMenuRootFormList_DO" },
                { "Workshop::WorkshopSplineObject", RE::Workshop::WorkshopSplineObject.get(), "WorkshopSplineObject" },
            };
            for (const auto& entry : entries) {
                const auto cls = classOf(entry.object);
                const char* name = entry.object && cls == "BGSDefaultObject" ? entry.object->formEditorID.c_str() : "";
                const std::string_view got = name ? name : "";
                a_ctx.note(entry.binding, std::format("{}, name '{}', form {}", cls, got, classOf(entry.object && cls == "BGSDefaultObject" ? entry.object->form : nullptr)));
                a_checks.check(cls == "BGSDefaultObject" && got == entry.name, std::format("{} isn't the default object {}", entry.binding, entry.name));
            }
            // the spline default object holds the bendable spline wires are made of
            if (auto* spline = RE::Workshop::WorkshopSplineObject.get(); spline && classOf(spline) == "BGSDefaultObject" && spline->form) {
                a_checks.check(classOf(spline->form) == "BGSBendableSpline", "WorkshopSplineObject's form isn't a BGSBendableSpline");
            }
        }

        /**
         * GetMasterParticleSystem against the manager's child slots: each index gives the slot's child, null at a free
         * one, and the first index past the slots gives null. The array is sparse (each master system goes to its own
         * index), so the walk is over the capacity. Judged only when a slot is set.
         */
        void masterSystems(Context& a_ctx, Checks& a_checks, RE::BSParticleSystemManager& a_manager)
        {
            auto& children = a_manager.GetRuntimeData().children;
            const std::uint32_t slots = children.capacity();
            bool same = true;
            std::uint32_t live = 0;
            for (std::uint32_t i = 0; i < slots; ++i) {
                auto* got = a_manager.GetMasterParticleSystem(i);
                same = same && got == children.data()[i].get();
                live += got ? 1 : 0;
            }
            auto* past = a_manager.GetMasterParticleSystem(slots);
            a_ctx.note("BSParticleSystemManager::GetMasterParticleSystem",
                std::format("{} slots, {} of them set ({} children); each the child at its index: {}; past the last: {}{}",
                    slots,
                    live,
                    children.size(),
                    same,
                    past ? "an object" : "null",
                    live == 0 ? "; not judged, no master system in this scene" : ""));
            a_checks.check(same && live == children.size() && !past, "GetMasterParticleSystem isn't the manager's child at the index, or not null past the last slot");
        }

        Step statics(Context& ctx)
        {
            Checks checks;
            defaultObjects(ctx, checks);

            // the static the data handler looks up as form 0xC2
            auto* marker = *RE::Workshop::SplineEndpointMarker;
            auto* byID = RE::TESForm::GetFormByID(0xC2);
            ctx.note("Workshop::SplineEndpointMarker", std::format("{} ({:08X}); GetFormByID(0xC2) {}", classOf(marker), marker ? marker->GetFormID() : 0, classOf(byID)));
            checks.check(marker && marker == byID && classOf(marker) == "TESObjectSTAT", "SplineEndpointMarker isn't the static GetFormByID(0xC2) gives");

            // the particle system manager: a BSParticleSystemManager by RTTI, its master systems its children
            auto* manager = RE::BSParticleSystemManager::GetSingleton();
            const auto cls = classOf(manager);
            ctx.note("BSParticleSystemManager::GetSingleton", cls);
            checks.check(cls == "BSParticleSystemManager", "GetSingleton isn't a BSParticleSystemManager");
            if (cls == "BSParticleSystemManager") {
                masterSystems(ctx, checks, *manager);
            }
            // TESObjectREFR::GetInterior against the parent cell's own interior flag, for the player and its cell's references
            auto* player = RE::PlayerCharacter::GetSingleton();
            std::uint32_t judged = 0;
            std::uint32_t wrong = 0;
            bool playerInterior = false;
            if (auto* cell = player->GetParentCell()) {
                playerInterior = cell->IsInterior();
                const auto judge = [&](const RE::TESObjectREFR& a_ref) {
                    const auto* parent = a_ref.GetParentCell();
                    if (!parent) {
                        return;
                    }
                    ++judged;
                    wrong += a_ref.GetInterior() != parent->IsInterior() ? 1 : 0;
                };
                judge(*player);
                for (const auto& ref : cell->references) {
                    if (ref && judged < 400) {
                        judge(*ref);
                    }
                }
            }
            ctx.note("TESObjectREFR::GetInterior",
                std::format("{} references judged against their parent cell's IsInterior ({} wrong); the player's cell is {}",
                    judged,
                    wrong,
                    playerInterior ? "an interior" : "an exterior"));
            checks.check(judged > 0 && wrong == 0, "GetInterior isn't the parent cell's IsInterior");
            return checks.failed.empty() ? Step::pass("the default objects, the 0xC2 static, the particle manager and GetInterior are what their RTTI and the engine say")
                                         : Step::fail(checks.failed);
        }

        void hideMessageBox()
        {
            if (RE::UI::GetSingleton()->GetMenuOpen<RE::MessageBoxMenu>()) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        /**
         * Answers the open message box with its first button (the first workshop mode of a session raises a tutorial box
         * that pauses the game); answers whether one was open.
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

        struct State
        {
            int phase = 0;
            std::uint32_t since = 0;
            RE::ObjectRefHandle workshop;
            std::string failed;
            std::string verdict;
            bool done = false;
        };

        /**
         * In workshop mode at the nearest workshop: CurrentWorkshop and LastWorkshop hold the workbench StartWorkshop
         * was given; the menu's root node has children that name it their parent; the wire node's form is a bendable
         * spline, the one WorkshopSplineObject holds.
         */
        void judgeMode(Context& a_ctx, State& a_state, RE::TESObjectREFR& a_workshop)
        {
            Checks checks;
            const auto current = RE::Workshop::CurrentWorkshop->get();
            const auto last = RE::Workshop::LastWorkshop->get();
            a_ctx.note("Workshop::CurrentWorkshop", std::format("{:08X} (StartWorkshop's {:08X})", current ? current->GetFormID() : 0, a_workshop.GetFormID()));
            a_ctx.note("Workshop::LastWorkshop", std::format("{:08X}", last ? last->GetFormID() : 0));
            checks.check(current.get() == &a_workshop, "CurrentWorkshop isn't the workbench StartWorkshop was given");
            checks.check(last.get() == &a_workshop, "LastWorkshop isn't the workbench StartWorkshop was given");

            auto* root = RE::Workshop::MenuRootNode.get();
            bool parents = root && root->parent == nullptr && !root->children.empty();
            if (root) {
                for (const auto& child : root->children) {
                    parents = parents && child && child->parent == root;
                }
            }
            a_ctx.note("Workshop::MenuRootNode", std::format("{} children, each with the root as its parent: {}", root ? root->children.size() : 0, parents));
            checks.check(parents, "MenuRootNode has no children, or one doesn't name it its parent");

            auto* wire = RE::Workshop::WireNode.get();
            auto* marker = RE::TESForm::GetFormByID(0xC2);
            auto* recipe = wire ? wire->recipe : nullptr;
            auto* made = classOf(recipe) == "BGSConstructibleObject" ? recipe->GetCreatedItem() : nullptr;
            a_ctx.note("Workshop::WireNode",
                std::format("form {} {:08X}; recipe {} {:08X} makes {:08X}",
                    classOf(wire ? wire->form : nullptr),
                    wire && wire->form ? wire->form->GetFormID() : 0,
                    classOf(recipe),
                    recipe ? recipe->GetFormID() : 0,
                    made ? made->GetFormID() : 0));
            checks.check(marker && wire && wire->form == marker && made == marker, "WireNode isn't the node of a recipe that makes the 0xC2 static, with that static as its form");
            a_state.failed = checks.failed;
        }

        Step workshopGlobals(Context& ctx)
        {
            auto& state = ctx.state<State>();
            const auto waited = ctx.frame() - state.since;
            switch (state.phase) {
            case 0: {
                if (workshopMenuOpen()) {
                    return Step::fail("WorkshopMenu is open already: leave workshop mode first");
                }
                auto* workshop = RE::Workshop::FindNearestValidWorkshop(*RE::PlayerCharacter::GetSingleton());
                if (!workshop || !workshop->Get3D()) {
                    return Step::skip("the player isn't in a workshop's buildable area (coc SanctuaryExt)");
                }
                state.workshop = RE::ObjectRefHandle(workshop);
                RE::Workshop::StartWorkshop(workshop);
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1: {
                answerMessageBox();
                if (!workshopMenuOpen() || waited < 60) {
                    if (waited < 500) {
                        return Step::next();
                    }
                    return Step::fail("WorkshopMenu didn't open");
                }
                const auto workshop = state.workshop.get();
                if (!workshop) {
                    state.failed = "the workshop is gone";
                } else {
                    judgeMode(ctx, state, *workshop);
                }
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                if (workshopMenuOpen()) {
                    if (waited % 60 == 0) {
                        hideMessageBox();
                        RE::Workshop::RequestExitWorkshop(false);
                    }
                    if (waited < 600) {
                        return Step::next();
                    }
                    return Step::fail("WorkshopMenu didn't close; the checks said: " + (state.failed.empty() ? std::string("all held") : state.failed));
                }
                answerMessageBox();
                return state.failed.empty() ? Step::pass("CurrentWorkshop, LastWorkshop, MenuRootNode and WireNode are what workshop mode at the workbench sets")
                                            : Step::fail(state.failed);
            }
            default:
                return Step::fail("unknown phase");
            }
        }
    }

    REBENCH_PROBE("R18b", "pending-statics", Safety::Safe,
        { .kind = Kind::Call,
            .needs = { "world" },
            .description = "Workshop::WorkshopAlwaysShowIcon / WorkshopMenuRootFormList / WorkshopSplineObject by RTTI and the name the constructor gave; "
                           "Workshop::SplineEndpointMarker against GetFormByID(0xC2) and RTTI; BSParticleSystemManager::GetSingleton by RTTI, "
                           "GetMasterParticleSystem against the manager's child slots; TESObjectREFR::GetInterior against the parent cell's IsInterior "
                           "for the player and its cell's references" },
        statics);

    REBENCH_PROBE("R18b", "pending-workshop-globals", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 1400,
            .description =
                "in a settlement's buildable area (coc SanctuaryExt): StartWorkshop at the nearest workshop, then Workshop::CurrentWorkshop / "
                "LastWorkshop against that workbench, MenuRootNode's children against their parent, WireNode's recipe and form against the 0xC2 static; leaves workshop mode" },
        workshopGlobals);
}
