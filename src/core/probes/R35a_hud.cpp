// Round 35 (R35a), both games: the parts of the HUD's quick container and rollover models, by the RTTI of each part's own vtable
// at the place FO4-CommonLib's members have it.

#include <cctype>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/HUDComponents.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r35a_hud
{
    namespace
    {
        /**
         * Checks parts by their class: a sink's or a source's name has the event's in it.
         */
        class Parts
        {
        public:
            Parts(Context& ctx, std::string a_model)
                : _ctx(ctx),
                  _model(std::move(a_model))
            {}

            void part(const void* a_part, const std::string_view a_template, const std::string_view a_event)
            {
                const auto name = d_common::className(a_part);
                ++_count;
                if (name.contains(a_template) && has(name, a_event)) {
                    ++_right;
                } else {
                    _wrong += std::format("{}{}: {} is not there but '{}'", _wrong.empty() ? "" : "; ", _model, a_event, name);
                }
            }

            template <class T>
            void sink(const T& a_part, const std::string_view a_event)
            {
                part(&a_part, "Sink", a_event);
            }

            template <class T>
            void source(const T& a_part, const std::string_view a_event)
            {
                // a source is made of the sink that hears requests for its value
                part(&a_part, "BSTValue", a_event);
            }

            [[nodiscard]] std::string finish()
            {
                _ctx.note(_model, std::format("{} of {} parts by RTTI", _right, _count));
                return _wrong;
            }

        private:
            /**
             * Whether a name holds a word on its own: ViewCasterUpdateEvent isn't in PrimaryWandViewCasterUpdateEvent.
             */
            static bool has(const std::string_view a_name, const std::string_view a_word)
            {
                const auto isWord = [](const char a_letter) {
                    return std::isalnum(static_cast<unsigned char>(a_letter)) != 0 || a_letter == '_';
                };
                for (auto at = a_name.find(a_word); at != std::string_view::npos; at = a_name.find(a_word, at + 1)) {
                    const auto end = at + a_word.size();
                    if ((at == 0 || !isWord(a_name[at - 1])) && (end == a_name.size() || !isWord(a_name[end]))) {
                        return true;
                    }
                }
                return false;
            }

            Context& _ctx;
            std::string _model;
            std::string _wrong;
            int _count = 0;
            int _right = 0;
        };

        std::string quickContainer(Context& ctx, RE::HUDQuickContainerDataModel& a_model)
        {
            Parts parts(ctx, "HUDQuickContainerDataModel");
            parts.part(static_cast<RE::BSTEventSink<RE::MenuOpenCloseEvent>*>(&a_model), "HUDQuickContainerDataModel", "HUDQuickContainerDataModel");
            parts.part(static_cast<RE::BSTEventSink<RE::HUDModeEvent>*>(&a_model), "HUDQuickContainerDataModel", "HUDQuickContainerDataModel");
            parts.part(static_cast<RE::BSTEventSink<RE::TESContainerChangedEvent>*>(&a_model), "HUDQuickContainerDataModel", "HUDQuickContainerDataModel");
            parts.part(static_cast<RE::BSTEventSink<RE::MenuModeChangeEvent>*>(&a_model), "HUDQuickContainerDataModel", "HUDQuickContainerDataModel");
            parts.part(a_model.unk40, "BSTValue", "QuickContainerStateEvent");
            parts.source(a_model.rolloverSuppressed, "RolloverSuppressedEvent");
            parts.source(a_model.blockPipboyOpening, "BlockPipboyOpeningEvent");
            parts.sink(a_model.viewCasterUpdate, "ViewCasterUpdateEvent");
            parts.sink(a_model.pipboyActive, "IsPipboyActiveEvent");
#ifdef ENABLE_FALLOUT_VR
            parts.sink(a_model.primaryWandUpdate, "PrimaryWandViewCasterUpdateEvent");
            parts.sink(a_model.secondaryWandUpdate, "SecondaryWandViewCasterUpdateEvent");
#endif
            auto wrong = parts.finish();
            // the state's own reference is the member that lies in it
            if (const auto& state = a_model.GetState(); state.has_value() && state->containerRef != a_model.container) {
                wrong += "the state's container isn't the member";
            }
            const auto& hiding = a_model.hidingMenus;
            std::string menus;
            for (const auto& menu : hiding) {
                menus += std::format("{}{}", menus.empty() ? "" : ", ", menu.c_str());
                // each is a menu the UI knows
                if (!RE::UI::GetSingleton()->menuMap.contains(menu)) {
                    wrong += std::format("{}'{}' of the menus that hide it is no menu", wrong.empty() ? "" : "; ", menu.c_str());
                }
            }
            ctx.note("menus that hide it", menus.empty() ? "none" : menus);
            if (hiding.empty()) {
                wrong += wrong.empty() ? "it has no menus that hide it" : "";
            }
            return wrong;
        }

        /**
         * The parts every rollover model has.
         */
        void common(Parts& a_parts, RE::HUDRolloverModel& a_model)
        {
            a_parts.sink(a_model.pickRefStateChanged, "PickRefStateChangedEvent");
            a_parts.sink(a_model.quickContainerState, "QuickContainerStateEvent");
            a_parts.sink(a_model.hudReinitialized, "HUDReinitializedEvent");
            a_parts.sink(a_model.autoLoadDoorRollover, "AutoLoadDoorRolloverEvent");
            a_parts.sink(a_model.playerCommandType, "PlayerCommandTypeEvent");
            a_parts.sink(a_model.companionMenuEnabled, "CompanionMenuEnabled");
            a_parts.sink(a_model.inventoryUpdate, "InventoryUpdateEvent");
            a_parts.sink(a_model.quickContainerRequiresUpdate, "QuickContainerStateRequiresUpdate");
            a_parts.sink(a_model.rolloverSuppressed, "RolloverSuppressedEvent");
            a_parts.sink(a_model.pipboyActive, "IsPipboyActiveEvent");
            a_parts.source(a_model.crosshairMode, "PlayerCrosshairModeEvent");
        }

        std::string rollovers(Context& ctx, RE::HUDDataModel& a_data)
        {
#ifdef ENABLE_FALLOUT_VR
            Parts first(ctx, "HUDRolloverModelPrimary");
            auto& primary = *a_data.GetPrimaryRolloverModel();
            common(first, primary);
            first.sink(primary.viewCasterUpdate, "PrimaryWandViewCasterUpdateEvent");
            first.sink(primary.multiActivateUseRollover, "PrimaryMultiActivateUseRolloverEvent");
            first.source(primary.rolloverState, "PrimaryHUDRolloverStateEvent");
            first.source(primary.rolloverIsCrime, "PrimaryHUDRolloverIsCrime");
            first.source(primary.activatePickRef, "PrimaryPlayerActivatePickRefEvent");
            first.source(primary.commandMode, "HUDCommmandModeEvent");
            Parts second(ctx, "HUDRolloverModelSecondary");
            auto& secondary = *a_data.GetSecondaryRolloverModel();
            common(second, secondary);
            second.sink(secondary.viewCasterUpdate, "SecondaryWandViewCasterUpdateEvent");
            second.sink(secondary.multiActivateUseRollover, "SecondaryMultiActivateUseRolloverEvent");
            second.source(secondary.rolloverState, "SecondaryHUDRolloverStateEvent");
            second.source(secondary.rolloverIsCrime, "SecondaryHUDRolloverIsCrime");
            second.source(secondary.activatePickRef, "SecondaryPlayerActivatePickRefEvent");
            Parts third(ctx, "HUDRolloverModelSeated");
            auto& seated = *a_data.GetSeatedRolloverModel();
            common(third, seated);
            third.sink(seated.viewCasterUpdate, "ViewCasterUpdateEvent");
            third.sink(seated.multiActivateUseRollover, "MultiActivateUseRolloverEvent");
            third.source(seated.rolloverState, "HUDRolloverStateEvent");
            third.source(seated.rolloverIsCrime, "HUDRolloverIsCrime");
            third.source(seated.activatePickRef, "PlayerActivatePickRefEvent");
            third.source(seated.commandMode, "HUDCommmandModeEvent");
            return first.finish() + second.finish() + third.finish();
#else
            Parts parts(ctx, "HUDRolloverModel");
            auto& model = *a_data.GetRolloverModel();
            common(parts, model);
            parts.sink(model.viewCasterUpdate, "ViewCasterUpdateEvent");
            parts.sink(model.multiActivateUseRollover, "MultiActivateUseRolloverEvent");
            parts.source(model.commandMode, "HUDCommmandModeEvent");
            parts.source(model.rolloverState, "HUDRolloverStateEvent");
            parts.source(model.rolloverIsCrime, "HUDRolloverIsCrime");
            parts.source(model.activatePickRef, "PlayerActivatePickRefEvent");
            return parts.finish();
#endif
        }

        Step hudModels(Context& ctx)
        {
            auto* data = RE::HUDDataModel::GetSingleton();
            if (!data) {
                return Step::fail("the HUD has no models");
            }
            auto wrong = quickContainer(ctx, *data->GetQuickContainerModel());
            wrong += rollovers(ctx, *data);
            Parts condition(ctx, "HUDDataModel's condition boy");
            condition.source(*data->GetConditionBoySource(), "ConditionBoyEvent");
            wrong += condition.finish();
            return wrong.empty() ? Step::pass("every part's class is the one its member says") : Step::fail(wrong);
        }

        REBENCH_PROBE("R35a", "hud-models", Safety::Safe,
            { .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 10,
                .description =
                    "the value event sinks and sources of the HUD's quick container and rollover models, each by the RTTI of its own vtable, and the menus that hide the "
                    "quick container by the UI's own list" },
            hudModels);

        /**
         * What the look or a wand points at goes the same way everywhere: the caster, the model's sink, and on VR the model's own handle.
         */
        Step pickedReferences(Context& ctx)
        {
            auto& model = *RE::HUDDataModel::GetSingleton()->GetQuickContainerModel();
            const auto valueOf = [](auto& a_sink) {
                const RE::BSAutoLock lock{ a_sink.dataLock };
                const auto& value = a_sink.eventDataStruct.optionalValue;
                return value.has_value() ? value->data.activatePickRef : RE::ObjectRefHandle{};
            };

            struct State
            {
                int frames = 0;
                int same = 0;
                int pointing = 0;
            };

            auto& state = ctx.state<State>();
            bool isSame = true;
            const auto compare = [&](auto& a_sink, RE::ViewCasterBase& a_caster) {
                const auto heard = valueOf(a_sink);
                const auto picked = a_caster.QActivatePickRef();
                state.pointing += static_cast<bool>(picked);
                isSame = isSame && heard == picked;
                return heard;
            };
#ifdef ENABLE_FALLOUT_VR
            const auto primary = compare(model.primaryWandUpdate, *RE::ViewCasterPrimaryWand::GetSingleton());
            const auto secondary = compare(model.secondaryWandUpdate, *RE::ViewCasterSecondaryWand::GetSingleton());
            // the model takes a wand's reference or none, never another
            const auto isOwn = [](const RE::ObjectRefHandle& a_kept, const RE::ObjectRefHandle& a_heard) {
                return !a_kept || a_kept == a_heard;
            };
            isSame = isSame && isOwn(model.primaryPickRef, primary) && isOwn(model.secondaryPickRef, secondary);
            ctx.note("primary, secondary", std::format("{:08X} {:08X}", model.primaryPickRef.native_handle(), model.secondaryPickRef.native_handle()));
#else
            compare(model.viewCasterUpdate, *RE::ViewCaster::GetSingleton());
#endif
            ++state.frames;
            state.same += isSame;
            if (state.frames < 60) {
                return Step::next();
            }
            ctx.note("frames", std::format("{} of {} the same, {} picks", state.same, state.frames, state.pointing));
            if (state.pointing == 0) {
                return Step::skip("nothing is pointed at: point a wand or the look at a container");
            }
            // an update between the two reads makes them differ for a frame
            return state.same >= 50 ? Step::pass("the model has what the casters point at") : Step::fail("the model's references aren't the casters'");
        }

        REBENCH_PROBE("R35a", "hud-picks", Safety::Safe,
            { .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 90,
                .description =
                    "the quick container's view caster sinks hold what the casters point at, and on VR the model's two references are the wands': with a container pointed at" },
            pickedReferences);
    }
}
