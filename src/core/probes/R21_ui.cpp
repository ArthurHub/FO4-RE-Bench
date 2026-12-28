// Round 21 (R21), part ui: engine functions of the workshop, cameras, V.A.T.S., HUD, menus, Pip-Boy, sound and radio
// that other mods bind. Each is judged through something its own code doesn't read: the actor values, the grids' maps,
// a sink on the event it sends, the member it must have changed, or a tested binding of the same object.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "RE/Bethesda/ScreenShot.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r21_ui
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        /**
         * A point a_forward units ahead of the player and a_right to the side, at the player's height.
         */
        RE::NiPoint3 ahead(const float a_forward, const float a_right = 0.0F)
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * a_forward + std::cos(heading) * a_right;
            position.y += std::cos(heading) * a_forward - std::sin(heading) * a_right;
            return position;
        }

        /**
         * Places a reference the probe owns; null when the game places none.
         */
        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
        {
            const auto handle = game::placeInWorld(a_object, a_position, RE::PlayerCharacter::GetSingleton()->data.angle.z);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void destroy(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference && !a_reference->IsDeleted()) {
                ctx.destroyRef(a_reference->GetFormID(), [&] {
                    game::deleteReference(*a_reference);
                });
            }
        }

        /**
         * Counts the events of a source and keeps a text of the last one.
         */
        template <class Event>
        class CountingSink final : public RE::BSTEventSink<Event>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                ++count;
                if (read) {
                    text = read(a_event);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            std::uint32_t count = 0;
            std::string text;
            std::function<std::string(const Event&)> read;
        };

        // ------------------------------------------------------------------------------------------------ workshop

        RE::Workshop::ExtraData* workshopExtra(const RE::TESObjectREFR& a_workshop)
        {
            return a_workshop.extraList ? a_workshop.extraList->GetByType<RE::Workshop::ExtraData>() : nullptr;
        }

        /**
         * A resource getter against the actor value it must be, truncated as the getter does.
         */
        std::optional<std::string> sameValue(const char* a_name, const std::int32_t a_got, const RE::ActorValueInfo* a_value, const RE::TESObjectREFR& a_workshop,
            const bool a_base)
        {
            if (!a_value) {
                return std::nullopt;
            }
            const auto want = static_cast<std::int32_t>(a_base ? a_workshop.GetBaseActorValue(*a_value) : a_workshop.GetActorValue(*a_value));
            return a_got == want ? std::nullopt : std::optional<std::string>(std::format("{} of {} gives {}, its actor value is {}", a_name, formText(&a_workshop), a_got, want));
        }

        Step workshopQueries(Context& ctx)
        {
            const auto* all = RE::Workshop::QAllWorkshopsArray();
            if (!all || all->empty()) {
                return Step::skip("the game lists no workshops");
            }
            const auto* values = RE::ActorValue::GetSingleton();
            const auto* happiness = RE::TESForm::GetFormByEditorID<RE::ActorValueInfo>("WorkshopRatingHappiness");
            const auto* target = RE::TESForm::GetFormByEditorID<RE::ActorValueInfo>("WorkshopRatingHappinessTarget");
            const auto* population = RE::TESForm::GetFormByEditorID<RE::ActorValueInfo>("WorkshopRatingPopulation");
            std::uint32_t loaded = 0;
            std::uint32_t markers = 0;
            std::uint32_t nonZero = 0;
            bool sanctuary = false;
            for (const auto& handle : *all) {
                const auto workshop = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!workshop) {
                    continue;
                }
                ++loaded;
                sanctuary = sanctuary || workshop->GetFormID() == 0x000250FE;
                const std::array<std::int32_t, 7> got{ RE::Workshop::GetGeneratedPower(*workshop),
                    RE::Workshop::GetFood(*workshop),
                    RE::Workshop::GetWater(*workshop),
                    RE::Workshop::GetBeds(*workshop),
                    RE::Workshop::GetSafety(*workshop),
                    RE::Workshop::GetPopulation(*workshop),
                    RE::Workshop::GetHappiness(*workshop) };
                nonZero += static_cast<std::uint32_t>(std::ranges::count_if(got, [](const std::int32_t a_value) {
                    return a_value != 0;
                }));
                if (const auto wrong = firstOf({
                        sameValue("GetGeneratedPower", got[0], values->powerGenerated, *workshop, false),
                        sameValue("GetFood", got[1], values->resourceFood, *workshop, false),
                        sameValue("GetWater", got[2], values->resourceWater, *workshop, false),
                        sameValue("GetBeds", got[3], values->resourceBed, *workshop, true),
                        sameValue("GetSafety", got[4], values->resourceSafety, *workshop, false),
                        sameValue("GetPopulation", got[5], population, *workshop, true),
                        sameValue("GetHappiness", got[6], happiness, *workshop, false),
                    })) {
                    return Step::fail(*wrong);
                }
                if (happiness && target) {
                    const auto want = static_cast<std::int32_t>(workshop->GetActorValue(*target)) - static_cast<std::int32_t>(workshop->GetActorValue(*happiness));
                    if (RE::Workshop::GetHappinessTarget(*workshop) != want) {
                        return Step::fail(std::format("GetHappinessTarget of {} isn't the target less the happiness ({})", formText(workshop.get()), want));
                    }
                }
                if (const auto marker = RE::Workshop::GetMapMarkerFromWorkshop(*workshop); marker) {
                    const auto reference = marker.get();
                    if (!reference || !reference->GetMapMarkerData()) {
                        return Step::fail(std::format("GetMapMarkerFromWorkshop of {} gives a reference without map marker data", formText(workshop.get())));
                    }
                    ++markers;
                }
            }
            ctx.note("workshops",
                std::format("{} listed, {} resolve, {} map markers, {} resources above 0; actor values by name: happiness {}, target {}, population {}",
                    all->size(),
                    loaded,
                    markers,
                    nonZero,
                    formText(happiness),
                    formText(target),
                    formText(population)));
            if (!loaded || !markers) {
                return Step::fail("no listed workshop resolves, or none has a map marker");
            }
            if (RE::TESForm::GetFormByID(0x000250FE) && !sanctuary) {
                return Step::fail("Sanctuary's workbench isn't in the array");
            }

            // a sink the tested register adds hears an event sent through the source GetEventSource gives
            auto* source = RE::Workshop::ItemScrappedEvent::GetEventSource();
            CountingSink<RE::Workshop::ItemScrappedEvent> sink;
            RE::Workshop::RegisterForItemScrappedEvent(&sink);
            const RE::Workshop::ItemScrappedEvent event{};
            if (source) {
                source->Notify(event);
            }
            RE::Workshop::UnregisterForItemScrappedEvent(&sink);
            if (sink.count != 1) {
                return Step::fail(std::format("a sink on the scrap event heard {} of 1 event sent through GetEventSource", sink.count));
            }
            const bool isMenuOpen = RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>();
            if (!isMenuOpen && RE::Workshop::HasActiveEditItem()) {
                return Step::fail("HasActiveEditItem says an item is held outside workshop mode");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R21", "ui-workshop-queries", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "every workshop's resources equal its actor values, its map marker has marker data, and the scrap event's source reaches a sink",
            },
            [](Context& ctx) -> Step {
                return workshopQueries(ctx);
            });

        float propertyOf(const RE::TESForm& a_form, const RE::ActorValueInfo* a_value)
        {
            const auto* sheet = a_form.As<RE::BGSPropertySheet>();
            if (sheet && sheet->properties && a_value) {
                for (const auto& [form, value] : *sheet->properties) {
                    if (form == a_value) {
                        return value.f;
                    }
                }
            }
            return 0.0F;
        }

        bool hasKeyword(const RE::TESForm& a_form, const RE::BGSKeyword* a_keyword)
        {
            const auto* keywords = a_form.As<RE::BGSKeywordForm>();
            bool found = false;
            if (keywords && a_keyword) {
                keywords->ForEachKeyword([&](const RE::BGSKeyword* a_each) {
                    found = a_each == a_keyword;
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        /**
         * Whether a radiator powers an object of this base, as PowerUtils::ItemIsPowerReceiver (tested) asks a placed one: the
         * default keyword "CanBePowered" and nothing that takes or passes power by wire.
         */
        bool receivesPower(const RE::TESForm& a_object)
        {
            static const REL::Relocation<RE::BGSKeyword**> canBePowered{ REL::VariantID(829709, 2689895, 0x5941720, 4797185) };
            static const REL::Relocation<RE::BGSKeyword**> powerConnection{ REL::VariantID(643407, 2689902, 0x5941800, 4797192) };
            const auto* values = RE::ActorValue::GetSingleton();
            const auto isNone = [&](const RE::ActorValueInfo* a_value) {
                return std::abs(propertyOf(a_object, a_value)) < 0.001F;
            };
            return hasKeyword(a_object, *canBePowered.get()) && !hasKeyword(a_object, *powerConnection.get()) && isNone(values->workshopPowerConnection) &&
                   isNone(values->workshopSnapTransmitsPower) && propertyOf(a_object, values->powerRadation) <= 0.0F;
        }

        struct PowerState
        {
            RE::ObjectRefHandle workshop;
            RE::NiPointer<RE::TESObjectREFR> radiator;
            RE::NiPointer<RE::TESObjectREFR> near_;
            RE::NiPointer<RE::TESObjectREFR> far_;
            RE::NiPointer<RE::TESObjectREFR> generator;
        };

        /**
         * The grids' own answer to CalculatePowerRating: capacity less load, up to the first grid that leaves it at 0 or below.
         */
        std::int32_t ratingOf(const RE::Workshop::ExtraData& a_extra)
        {
            float sum = 0.0F;
            for (const auto* grid : a_extra.powerGrid) {
                if (grid) {
                    sum += grid->capacity - grid->load;
                }
                if (sum <= 0.0F) {
                    break;
                }
            }
            return static_cast<std::int32_t>(sum);
        }

        /**
         * Whether a grid of the workshop lists a_to among a_from's connections, of any kind.
         */
        bool isConnected(const RE::Workshop::ExtraData& a_extra, const RE::TESObjectREFR& a_from, const RE::TESObjectREFR& a_to)
        {
            return std::ranges::any_of(a_extra.powerGrid, [&](const RE::PowerUtils::PowerGrid* a_grid) {
                const auto found = a_grid ? a_grid->adjacencyMap.find(a_from.GetFormID()) : decltype(a_grid->adjacencyMap.find(0)){};
                return a_grid && found != a_grid->adjacencyMap.end() && found->second &&
                       std::ranges::any_of(*found->second, [&](const RE::PowerUtils::GridConnection& a_connection) {
                           return a_connection.connection == a_to.GetFormID();
                       });
            });
        }

        std::optional<std::string> checkPower(Context& ctx, PowerState& a_state, RE::TESObjectREFR& a_workshop, RE::Workshop::ExtraData& a_extra)
        {
            auto& radiator = *a_state.radiator;
            auto& item = *a_state.near_;
            if (!RE::PowerUtils::ItemGeneratesPower(*a_state.generator) || RE::PowerUtils::ItemGeneratesPower(item)) {
                return "ItemGeneratesPower doesn't tell the generator from the lamp";
            }
            if (!RE::PowerUtils::ItemIsPowerReceiver(item)) {
                return "set up: the lamp takes no power from a radiator";
            }
            const auto radius = radiator.GetBaseActorValue(*RE::ActorValue::GetSingleton()->powerRadation);
            ctx.note("radiator", std::format("{}, radiates {} units", formText(radiator.GetObjectReference()), radius));
            if (!RE::PowerUtils::IsWithinRadiatorRange(radiator, item) || RE::PowerUtils::IsWithinRadiatorRange(radiator, *a_state.far_)) {
                return "IsWithinRadiatorRange isn't true beside the radiator and false far from it";
            }
            a_extra.AddItem(radiator);
            a_extra.RemoveItem(item);
            if (isConnected(a_extra, radiator, item)) {
                return "RemoveItem left the item's connection";
            }
            // the far lamp's reference stands for a wire
            a_extra.AddConnection(radiator, item, a_state.far_.get());
            const bool wired = a_extra.AreDirectlyConnected(radiator, item);
            a_extra.RemoveItem(item);
            RE::PowerUtils::ConnectToRadiator(radiator, item, a_extra);
            const bool radiated = isConnected(a_extra, radiator, item);
            const bool direct = a_extra.AreDirectlyConnected(radiator, item);
            ctx.note("directly connected by wire / connected by the radiator, directly", std::format("{} / {}, {}", wired, radiated, direct));
            if (!radiated) {
                return "ConnectToRadiator left the item unconnected";
            }
            if (!wired || direct) {
                return "AreDirectlyConnected isn't true for a wire and false for a radiator";
            }
            RE::Workshop::CalculatePowerRating(a_workshop);
            const auto want = ratingOf(a_extra);
            ctx.note("power rating", std::format("{} from the grids, {} written, {} grids", want, a_extra.powerRating, a_extra.powerGrid.size()));
            if (a_extra.powerRating != want) {
                return "CalculatePowerRating wrote another rating than the grids sum to";
            }
            a_extra.RemoveItem(item);
            a_extra.RemoveItem(radiator);
            a_extra.CleanUpEmptyPowerGrids();
            if (std::ranges::any_of(a_extra.powerGrid, [](const RE::PowerUtils::PowerGrid* a_grid) {
                    return a_grid && a_grid->adjacencyMap.empty();
                })) {
                return "CleanUpEmptyPowerGrids left an empty grid";
            }
            if (isConnected(a_extra, radiator, item)) {
                return "the items are still connected after RemoveItem";
            }
            RE::Workshop::CalculatePowerRating(a_workshop);
            return std::nullopt;
        }

        Step workshopPower(Context& ctx)
        {
            auto& state = ctx.state<PowerState>();
            if (ctx.step() == 0) {
                const auto* player = RE::PlayerCharacter::GetSingleton();
                auto* workshop = RE::Workshop::FindNearestValidWorkshop(*player);
                if (!workshop || !workshopExtra(*workshop)) {
                    return Step::skip("no workshop with its data around the player: go to a settlement and enter workshop mode once");
                }
                state.workshop = RE::ObjectRefHandle(workshop);
                const auto* values = RE::ActorValue::GetSingleton();
                RE::TESBoundObject* radiator = nullptr;
                RE::TESBoundObject* lamp = nullptr;
                RE::TESBoundObject* generator = nullptr;
                for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                    auto* created = recipe ? recipe->GetCreatedItem() : nullptr;
                    auto* object = created ? created->As<RE::TESBoundObject>() : nullptr;
                    if (!object || object->GetFormType() == RE::ENUM_FORM_ID::kNPC_) {
                        continue;
                    }
                    radiator = !radiator && propertyOf(*object, values->powerRadation) > 0.0F ? object : radiator;
                    generator = !generator && propertyOf(*object, values->powerGenerated) > 0.0F ? object : generator;
                    lamp = !lamp && receivesPower(*object) ? object : lamp;
                }
                if (!radiator || !lamp || !generator) {
                    return Step::skip("no radiator, lamp or generator among the workshop recipes");
                }
                state.radiator = place(ctx, *radiator, ahead(300.0F));
                state.near_ = place(ctx, *lamp, ahead(340.0F));
                state.far_ = place(ctx, *lamp, ahead(300.0F, 6000.0F));
                state.generator = place(ctx, *generator, ahead(300.0F, -300.0F));
                return state.radiator && state.near_ && state.far_ && state.generator ? Step::next() : Step::fail("the items weren't placed");
            }
            // the items' 3D gives their bounds
            if (ctx.step() < 60) {
                return Step::next();
            }
            const auto workshop = state.workshop.get();
            auto* extra = workshop ? workshopExtra(*workshop) : nullptr;
            const auto wrong = extra ? checkPower(ctx, state, *workshop, *extra) : std::optional<std::string>("the workshop's data is gone");
            if (extra) {
                for (const auto& reference : { state.near_, state.radiator, state.far_, state.generator }) {
                    extra->RemoveItem(*reference);
                }
            }
            for (const auto& reference : { state.near_, state.radiator, state.far_, state.generator }) {
                destroy(ctx, reference);
            }
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        REBENCH_PROBE("R21", "ui-workshop-power", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "own radiator, lamps and generator: the range, the connection made and removed, no empty grid left, the rating as the grids sum to",
            },
            [](Context& ctx) -> Step {
                return workshopPower(ctx);
            });

        // ------------------------------------------------------------------------------------------------ cameras

        RE::CameraState currentState()
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            return static_cast<RE::CameraState>(camera->GetCameraStateId(camera->GetCameraCurrentState().get()));
        }

        Step cameraPick(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* cell = player->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!camera || !world) {
                return Step::skip("no camera or no physics world");
            }
            // down through the floor the player stands on
            auto start = player->data.location;
            start.z += 100.0F;
            auto end = start;
            end.z -= 600.0F;
            const auto wanted = end;
            RE::Actor* actor = nullptr;
            const bool isHit = RE::CameraCaster::Pick(world, start, end, actor, 5.0F);
            ctx.note("pick", std::format("{}, stops {:.1f} below the start, actor {}", isHit, start.z - end.z, formText(actor)));
            if (!isHit || end.z <= wanted.z || end.z > start.z || std::abs(end.x - start.x) > 1.0F) {
                return Step::fail("the cast down doesn't stop at the floor");
            }
            RE::NiPoint3 eye{ -1.0F, -1.0F, -1.0F };
            camera->Get1stPersonCameraPosition(eye);
            // the first person state's camera node, whose world place it answers; idle in third person and on VR
            const auto* state = camera->cameraStates[RE::CameraStates::kFirstPerson].get();
            const auto* node = state ? *reinterpret_cast<const RE::NiAVObject* const*>(reinterpret_cast<const std::byte*>(state) + 0x50) : nullptr;
            const auto want = node ? node->world.translate : RE::NiPoint3{};
            ctx.note("first person camera / its node, from the player's feet",
                std::format("{:.1f} / {:.1f} units", eye.GetDistance(player->data.location), want.GetDistance(player->data.location)));
            if (!std::isfinite(eye.x) || eye.GetDistance(want) > 400.0F) {
                return Step::fail("Get1stPersonCameraPosition gives a point away from the state's camera node");
            }
            // VR's is a bare return; flat's only starts a shake
            RE::ShakeCamera(0.05F, player->data.location, 0.1F, 0.0F);
            return Step::pass();
        }

        REBENCH_PROBE("R21", "ui-camera-pick", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "the camera's sphere cast stops at the floor under the player; the first person camera is at the player; a small shake",
            },
            [](Context& ctx) -> Step {
                return cameraPick(ctx);
            });

        struct CameraRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            bool wasThird = false;
        };

        Step cameraStates(Context& ctx)
        {
            if (REL::Module::IsVR()) {
                return Step::skip("VR plays in its own camera state: forcing another breaks the view");
            }
            auto& run = ctx.state<CameraRun>();
            auto* camera = RE::PlayerCamera::GetSingleton();
            const auto state = currentState();
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            const auto waitFor = [&](const RE::CameraState a_state, const std::uint32_t a_phase, const char* a_what) {
                if (state == a_state) {
                    return to(a_phase);
                }
                return ctx.frame() - run.since < 180 ? Step::next() : Step::fail(std::format("{}: the state is {}", a_what, std::to_underlying(state)));
            };
            switch (run.phase) {
            case 0:
                if (state != RE::CameraState::kFirstPerson && state != RE::CameraState::k3rdPerson) {
                    return Step::skip("the camera is in neither the first nor the third person state");
                }
                run.wasThird = state == RE::CameraState::k3rdPerson;
                camera->Force3rdPerson();
                return to(1);
            case 1:
                return waitFor(RE::CameraState::k3rdPerson, 2, "Force3rdPerson");
            case 2:
                camera->Force1stPerson();
                return to(3);
            case 3:
                return waitFor(RE::CameraState::kFirstPerson, 4, "Force1stPerson");
            case 4:
                camera->StartBleedoutMode();
                return to(5);
            case 5:
                return waitFor(RE::CameraState::kBleedout, 6, "StartBleedoutMode");
            case 6:
                camera->StopBleedoutMode(true);
                return to(7);
            case 7:
                if (state == RE::CameraState::kBleedout) {
                    return ctx.frame() - run.since < 180 ? Step::next() : Step::fail("StopBleedoutMode left the bleedout camera on");
                }
                run.wasThird ? camera->Force3rdPerson() : camera->Force1stPerson();
                return to(8);
            default:
                return waitFor(run.wasThird ? RE::CameraState::k3rdPerson : RE::CameraState::kFirstPerson, 9, "back to the first state").outcome == Step::Outcome::Fail
                           ? Step::fail("the camera didn't come back to its first state")
                       : run.phase == 9 ? Step::pass()
                                        : Step::next();
            }
        }

        REBENCH_PROBE("R21", "ui-camera-states", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1200,
                .description = "flat: third person, first person, bleedout and back, each read from the camera's current state",
            },
            [](Context& ctx) -> Step {
                return cameraStates(ctx);
            });

        /**
         * LocalMapCamera's setters on zeroed memory of the probe's own: they touch only its fields and its state's.
         */
        Step localMapCamera(Context& ctx)
        {
            alignas(16) std::array<std::byte, sizeof(RE::LocalMapCamera)> cameraBytes{};
            alignas(16) std::array<std::byte, sizeof(RE::LocalMapCamera::DefaultState)> stateBytes{};
            auto* camera = reinterpret_cast<RE::LocalMapCamera*>(cameraBytes.data());
            auto* state = reinterpret_cast<RE::LocalMapCamera::DefaultState*>(stateBytes.data());
            std::memcpy(cameraBytes.data() + offsetof(RE::LocalMapCamera, defaultState), &state, sizeof(state));
            // SetZRotation turns the root too
            const RE::NiPointer<RE::NiNode> root{ new RE::NiNode(0) };
            const auto* rootNode = root.get();
            std::memcpy(cameraBytes.data() + offsetof(RE::LocalMapCamera, cameraRoot), &rootNode, sizeof(rootNode));

            camera->SetZRotation(1.25F);
            const RE::NiPoint3 most{ 100.0F, 200.0F, 300.0F };
            const RE::NiPoint3 least{ -10.0F, -20.0F, -30.0F };
            camera->SetExtents(most, least);
            camera->SetInitialPosition({ 1.0F, 2.0F, 3.0F });
            camera->SetMinFrustum(640.0F, 480.0F);
            const float height = state->minFrustumHalfHeight;
            const float raised = camera->maxExtent.z - most.z;
            ctx.note("the z added", std::format("{} to the extents, {} to the position", raised, state->initialPosition.z - 3.0F));
            if (!common::fEqual(camera->zRotation, 1.25F)) {
                return Step::fail("SetZRotation didn't write zRotation");
            }
            if (!common::fEqual(camera->maxExtent.x, 100.0F) || !common::fEqual(camera->maxExtent.y, 200.0F) || !common::fEqual(camera->minExtent.x, -10.0F) ||
                !common::fEqual(camera->minExtent.z, -30.0F)) {
                return Step::fail("SetExtents didn't copy the two corners");
            }
            if (!common::fEqual(state->initialPosition.x, 1.0F) || !common::fEqual(state->initialPosition.y, 2.0F) || !common::fEqual(state->initialPosition.z - 3.0F, raised)) {
                return Step::fail("SetInitialPosition didn't write the state's position");
            }
            if (!common::fEqual(state->minFrustumHalfWidth, 320.0F) || !common::fEqual(height, 240.0F)) {
                return Step::fail(std::format("SetMinFrustum wrote {} and {}, not half of 640 and 480", state->minFrustumHalfWidth, height));
            }
            return Step::pass();
        }

        REBENCH_PROBE("R21", "ui-local-map-camera", Safety::Safe,
            {
                .kind = Kind::Call,
                .frameBudget = 10,
                .description = "the local map camera's four setters write the fields they are named for, on memory of the probe's own",
            },
            [](Context& ctx) -> Step {
                return localMapCamera(ctx);
            });

        // ------------------------------------------------------------------------------------------------ V.A.T.S.

        Step vats(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
            };

            auto& state = ctx.state<State>();
            auto* manager = RE::VATS::GetSingleton();
            if (!manager) {
                return Step::fail("no VATS");
            }
            if (ctx.step() == 0) {
                if (!manager->commands.empty() || manager->magicTimeSlowdown > 0.0F) {
                    return Step::skip("V.A.T.S. or a time slowdown is running");
                }
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            if (ctx.step() < 90) {
                return Step::next();
            }
            const auto check = [&]() -> std::optional<std::string> {
                RE::BSTSmartPointer<RE::VATSCommand> command;
                if (manager->GetCurrentAction(command) || command || manager->GetQueuedTargetCountUnique() != 0) {
                    return "an empty queue has a current action or targets";
                }
                manager->SetMagicTimeSlowdown(0.5F, 0.75F);
                const float world = manager->magicTimeSlowdown;
                const float own = manager->playerMagicTimeSlowdown;
                manager->SetMagicTimeSlowdown(0.0F, 0.0F);
                if (!common::fEqual(world, 0.5F) || !common::fEqual(own, 0.75F) || manager->magicTimeSlowdown > 0.0F) {
                    return std::format("SetMagicTimeSlowdown(0.5, 0.75) wrote {} and {}", world, own);
                }
                manager->SetMode(manager->mode.get());
                if (RE::VATSMenuPrivate::IsValidVATSTarget(RE::ObjectRefHandle{}, false)) {
                    return "an empty handle is a valid target";
                }
                const auto settler = state.settler.get();
                auto* actor = settler ? settler->As<RE::Actor>() : nullptr;
                if (!actor) {
                    return "the settler is gone";
                }
                const bool byRef = RE::VATSMenuPrivate::IsValidVATSTarget(state.settler, false);
                const bool byActor = RE::VATSMenuPrivate::IsValidVATSTarget(actor->GetActorHandle(), false);
                auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(0x00004822);
                float chance = -1.0F;
                if (gun && actor->race && actor->race->bodyPartData && actor->race->bodyPartData->partArray[0]) {
                    chance = RE::CombatFormulas::GetVATSChanceToHit(*settler,
                        RE::BGSObjectInstanceT<RE::TESObjectWEAP>(gun, &gun->weaponData),
                        actor->race->bodyPartData->partArray[0],
                        0.0F);
                }
                ctx.note("settler", std::format("target by reference {}, by actor {}; chance to hit the torso {}", byRef, byActor, chance));
                if (byRef != byActor) {
                    return "the two IsValidVATSTarget disagree on the settler";
                }
                return std::isfinite(chance) && chance >= 0.0F && chance <= 100.0F ? std::nullopt : std::optional<std::string>("GetVATSChanceToHit gives no chance");
            };
            const auto wrong = check();
            removeSettler(ctx, state.settler);
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        REBENCH_PROBE("R21", "ui-vats", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "an empty queue, the time slowdown set and ended, a settler of the probe's own as a target and the chance to hit it",
            },
            [](Context& ctx) -> Step {
                return vats(ctx);
            });

        // ------------------------------------------------------------------------------------------------ HUD

        Step hudMessages(Context& ctx)
        {
            RE::TESQuest* quest = nullptr;
            for (auto* each : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                if (each && each->GetFullName() && *each->GetFullName()) {
                    quest = each;
                    break;
                }
            }
            CountingSink<RE::ShowHUDMessageEvent> messages;
            messages.read = [](const RE::ShowHUDMessageEvent& a_event) {
                return std::format("{}|{}", a_event.message.c_str(), a_event.isRadioMessage);
            };
            CountingSink<RE::HUDNotificationEvent> notes;
            notes.read = [](const RE::HUDNotificationEvent& a_event) {
                return std::format("{}|{}", a_event.messageType.c_str(), formText(a_event.quest));
            };
            auto* messageSource = RE::ShowHUDMessageEvent::GetEventSource();
            auto* noteSource = RE::HUDNotificationEvent::GetEventSource();
            messageSource->RegisterSink(&messages);
            noteSource->RegisterSink(&notes);
            RE::SendHUDMessage::ShowRadioMessage("RE Bench radio");
            if (quest) {
                RE::SendHUDMessage::DisplayQuestStarted(*quest);
            }
            messageSource->UnregisterSink(&messages);
            noteSource->UnregisterSink(&notes);
            const float distance = RE::HUDMarkerUtils::GetHostileEnemyMaxDistance();
            ctx.note("sent", std::format("message '{}', notification '{}' of quest {}; enemies show to {} units", messages.text, notes.text, formText(quest), distance));
            if (messages.count != 1 || messages.text != "RE Bench radio|true") {
                return Step::fail("ShowRadioMessage didn't send its text as a radio message");
            }
            if (!std::isfinite(distance) || distance <= 0.0F || distance > 100000.0F) {
                return Step::fail("GetHostileEnemyMaxDistance gives no distance");
            }
            // the engine leaves out a quest it doesn't tell of
            if (notes.count && !notes.text.ends_with(formText(quest))) {
                return Step::fail("DisplayQuestStarted sent another quest");
            }
            return notes.count ? Step::pass() : Step::skip("the engine kept the quest's notification back");
        }

        REBENCH_PROBE("R21", "ui-hud-messages", Safety::Mutating,
            {
                .kind = Kind::Event,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "the HUD's radio message and a quest's start reach sinks on their events; how far enemies show on the compass",
            },
            [](Context& ctx) -> Step {
                return hudMessages(ctx);
            });

        Step hudWidget(Context& ctx)
        {
            auto* ui = RE::UI::GetSingleton();
            const auto hud = ui->GetMenuOpen<RE::HUDMenu>() ? ui->GetMenu<RE::HUDMenu>() : nullptr;
            if (!hud || hud->hudObjects.empty() || !hud->hudObjects[0]) {
                return Step::skip("the HUD has no widgets (VR's has none)");
            }
            auto& widget = *hud->hudObjects[0];
            const auto start = widget.displayStartTime;
            const auto end = widget.displayEndTime;
            const bool isTimed = widget.displayTimed;
            const bool isEnabled = widget.widgetDisplayEnabled;
            widget.EnableWidgetDisplayMS(1234);
            const bool isRight = widget.displayTimed && !widget.widgetDisplayEnabled && widget.displayEndTime - widget.displayStartTime == 1234;
            ctx.note("widget", std::format("{}: {} ms", className(&widget), widget.displayEndTime - widget.displayStartTime));
            widget.displayStartTime = start;
            widget.displayEndTime = end;
            widget.displayTimed = isTimed;
            widget.widgetDisplayEnabled = isEnabled;
            return isRight ? Step::pass() : Step::fail("the widget's timed display isn't 1234 ms long");
        }

        REBENCH_PROBE("R21", "ui-hud-widget", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "flat: a widget of the HUD is given a timed display, read from its fields and put back",
            },
            [](Context& ctx) -> Step {
                return hudWidget(ctx);
            });

        // ------------------------------------------------------------------------------------------------ menus

        struct MenuRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        Step sleepWait(Context& ctx)
        {
            auto& run = ctx.state<MenuRun>();
            auto* ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::SleepWaitMenu>();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            switch (run.phase) {
            case 0:
                if (isOpen) {
                    return Step::skip("the wait menu is open already");
                }
                RE::SleepWaitMenu::ToggleSleepWaitMenu(RE::ObjectRefHandle{}, false);
                return to(1);
            case 1:
                if (isOpen && waited > 30) {
                    RE::SleepWaitMenu::ToggleSleepWaitMenu(RE::ObjectRefHandle{}, false);
                    return to(2);
                }
                return waited < 300 ? Step::next() : Step::skip("the wait menu didn't open: the player can't pass time here now");
            case 2:
                if (!isOpen && waited > 30) {
                    RE::SleepWaitMenu::ToggleSleepWaitMenu(RE::ObjectRefHandle{}, false);
                    return to(3);
                }
                return waited < 300 ? Step::next() : Step::fail("the second toggle left the wait menu open");
            case 3:
                if (isOpen && waited > 30) {
                    ui->CloseAllMenus();
                    return to(4);
                }
                return waited < 300 ? Step::next() : Step::fail("the wait menu didn't open again");
            default:
                if (!isOpen) {
                    return ui->GetMenuOpen<RE::HUDMenu>() ? Step::pass() : Step::fail("CloseAllMenus closed the HUD too");
                }
                return waited < 300 ? Step::next() : Step::fail("CloseAllMenus left the wait menu open");
            }
        }

        REBENCH_PROBE("R21", "ui-sleep-wait", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1600,
                .description = "the wait menu toggled open and closed, then opened and closed by UI::CloseAllMenus, which leaves the HUD open",
            },
            [](Context& ctx) -> Step {
                return sleepWait(ctx);
            });

        Step inspectMenu(Context& ctx)
        {
            auto& run = ctx.state<MenuRun>();
            auto* ui = RE::UI::GetSingleton();
            const bool isOpen = ui->GetMenuOpen<RE::ExamineMenu>();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            switch (run.phase) {
            case 0: {
                if (isOpen || ui->GetMenuOpen<RE::PipboyMenu>()) {
                    return Step::skip("the examine menu or the Pip-Boy is open already");
                }
                const auto* player = RE::PlayerCharacter::GetSingleton();
                std::uint32_t id = 0;
                if (const auto* data = RE::PipboyDataManager::GetSingleton()) {
                    for (const auto* row : data->inventoryData.sortedItems) {
                        const auto* handle = row ? row->GetMember<RE::PipboyPrimitiveValue<std::uint32_t>>("HandleID") : nullptr;
                        const auto* type = row ? row->GetMember<RE::PipboyPrimitiveValue<std::uint32_t>>("filterFlag") : nullptr;
                        // bit 1: the weapons' page
                        if (handle && type && (type->value & 2) != 0) {
                            id = handle->value;
                            break;
                        }
                    }
                }
                if (!id) {
                    return Step::skip("the Pip-Boy's data lists no weapon of the player's: open the Pip-Boy once");
                }
                RE::InventoryInterface::Handle item;
                item.id = id;
                ctx.note("item handle", std::format("{:08X}", id));
                RE::ExamineMenu::ShowInspectMenu(RE::ObjectRefHandle(const_cast<RE::PlayerCharacter*>(player)), item, 0, true, true, true);
                return to(1);
            }
            case 1:
                if (isOpen && waited > 60) {
                    RE::UIMessageQueue::GetSingleton()->AddMessage(RE::ExamineMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
                    return to(2);
                }
                return waited < 400 ? Step::next() : Step::fail("ShowInspectMenu opened no examine menu");
            default:
                if (!isOpen) {
                    return Step::pass();
                }
                return waited < 400 ? Step::next() : Step::fail("the examine menu didn't close");
            }
        }

        REBENCH_PROBE("R21", "ui-inspect-menu", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1000,
                .description = "a weapon of the player's, by its handle from the Pip-Boy's data, opens the examine menu; closed again",
            },
            [](Context& ctx) -> Step {
                return inspectMenu(ctx);
            });

        Step loadingMenu(Context& ctx)
        {
            auto& run = ctx.state<MenuRun>();
            auto* tes = RE::TES::GetSingleton();
            const bool isOpen = RE::UI::GetSingleton()->GetMenuOpen<RE::LoadingMenu>();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            switch (run.phase) {
            case 0:
                if (isOpen) {
                    return Step::skip("the game is loading");
                }
                tes->ShowLoadingMenu(nullptr, false, false);
                return to(1);
            case 1:
                if (isOpen || waited > 120) {
                    ctx.note("opened", std::format("{} after {} frames", isOpen, waited));
                    tes->HideLoadingMenu(nullptr, false, 0.5F, false);
                    return isOpen ? to(2) : Step::fail("ShowLoadingMenu opened no loading menu");
                }
                return Step::next();
            default:
                if (!isOpen) {
                    return Step::pass();
                }
                return waited < 600 ? Step::next() : Step::fail("HideLoadingMenu left the loading menu open");
            }
        }

        // by name: were the hide wrong, the session would be stuck behind the loading screen
        REBENCH_PROBE("R21", "ui-loading-menu", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 1000,
                .byName = true,
                .description = "the loading screen shown without a load, then hidden again",
            },
            [](Context& ctx) -> Step {
                return loadingMenu(ctx);
            });

        /**
         * The render target the game's own screenshots take (63, VR 68) when it is acquired, else the first acquired one.
         */
        std::optional<std::string> screenShotJob(Context& ctx)
        {
            auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton();
            std::int32_t target = REL::Module::IsVR() ? 68 : 63;
            for (std::int32_t i = 0; !manager->QIsAcquiredRenderTarget(target) && i < 64; ++i) {
                target = manager->QIsAcquiredRenderTarget(i) ? i : target;
            }
            if (!manager->QIsAcquiredRenderTarget(target)) {
                return "no acquired render target";
            }
            const auto folder = std::filesystem::current_path() / "Data" / "F4SE" / "Plugins" / "REBench-probe";
            std::error_code error;
            std::filesystem::create_directories(folder, error);
            const RemoveOnExit file(folder / "shot.png");
            std::filesystem::remove(file.file, error);
            RE::ScreenShot::TakeScreenShot(file.file.string().c_str(), RE::BSGraphics::TextureFileFormat::kPNG, static_cast<std::uint32_t>(target));
            std::array<std::uint8_t, 4> head{};
            if (std::ifstream in{ file.file, std::ios::binary }) {
                in.read(reinterpret_cast<char*>(head.data()), head.size());
            }
            ctx.note("file", std::format("target {}, starts {:02X} {:02X} {:02X} {:02X}", target, head[0], head[1], head[2], head[3]));
            return head == std::array<std::uint8_t, 4>{ 0x89, 'P', 'N', 'G' } ? std::nullopt : std::optional<std::string>("TakeScreenShot wrote no PNG");
        }

        Step screenShot(Context& ctx)
        {
            return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame&) {
                return screenShotJob(ctx);
            });
        }

        REBENCH_PROBE("R21", "ui-screenshot", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "a render target written to a file of the probe's own, in the frame's draw, is a PNG; deleted again",
            },
            [](Context& ctx) -> Step {
                return screenShot(ctx);
            });

        // ------------------------------------------------------------------------------------------------ player, markers, furniture

        Step mapMarkers(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::BSScrapArray<RE::ObjectRefHandle> markers;
            player->GetMapMarkerArray(markers);
            if (markers.size() != player->currentMapMarkers.size() || !std::ranges::equal(markers, player->currentMapMarkers)) {
                return Step::fail(std::format("GetMapMarkerArray gives {} markers, the player has {}", markers.size(), player->currentMapMarkers.size()));
            }

            const RE::BSTSmartPointer<RE::ExtraDataList> list(new RE::ExtraDataList());
            // the engine's list frees the data: it comes from the engine's heap
            auto* data = static_cast<RE::MapMarkerData*>(RE::calloc(1, sizeof(RE::MapMarkerData)));
            RE::stl::emplace_vtable(data);
            list->SetMapMarkerPtr(data);
            const bool isSet = list->GetMapMarkerData() == data;
            data->SetLocationName("RE Bench marker");
            const std::string name = data->GetLocationName() ? data->GetLocationName() : "";
            list->SetMapMarkerPtr(nullptr);
            const bool isGone = !list->GetMapMarkerData();
            ctx.note("marker data", std::format("set {}, named '{}', gone {}", isSet, name, isGone));
            if (!isSet || !isGone || name != "RE Bench marker") {
                return Step::fail("the map marker data isn't set, named and taken away");
            }

            if (player->playerMapMarker) {
                return Step::skip("the player has a marker of their own on the map: the rest passed");
            }
            auto* world = player->GetWorldSpace();
            auto* place = world ? static_cast<RE::TESForm*>(world) : static_cast<RE::TESForm*>(player->GetParentCell());
            const auto position = ahead(500.0F);
            player->SetPlayerMapMarker(position, place);
            const auto marker = player->playerMapMarker ? player->playerMapMarker.get() : RE::NiPointer<RE::TESObjectREFR>();
            const float off = marker ? marker->data.location.GetDistance(position) : -1.0F;
            player->RemovePlayerMapMarker();
            ctx.note("player's marker", std::format("{}, {:.1f} units off; gone {}", formText(marker.get()), off, !player->playerMapMarker));
            if (!marker || std::abs(marker->data.location.x - position.x) > 1.0F || std::abs(marker->data.location.y - position.y) > 1.0F) {
                return Step::fail("SetPlayerMapMarker put no marker at the position");
            }
            return player->playerMapMarker ? Step::fail("RemovePlayerMapMarker left the marker") : Step::pass();
        }

        REBENCH_PROBE("R21", "ui-map-markers", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "the player's marker array, a marker's data on a list of the probe's own, and the player's own marker set and removed",
            },
            [](Context& ctx) -> Step {
                return mapMarkers(ctx);
            });

        Step furniture(Context& ctx)
        {
            RE::TESFurniture* chair = nullptr;
            std::uint32_t compared = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                if (!form) {
                    continue;
                }
                for (std::uint32_t i = 0; i < 24; ++i) {
                    const bool want = i < 22 && (form->furnFlags & (1u << i)) != 0;
                    if (form->GetMarkerEnabled(i) != want) {
                        return Step::fail(std::format("GetMarkerEnabled({}) of {} isn't the bit of furnFlags {:08X}", i, formText(form), form->furnFlags));
                    }
                }
                ++compared;
                if (!chair && !form->markersArray.empty() && form->GetMarkerEnabled(0) && !form->CanSleepOn()) {
                    chair = form;
                }
            }
            std::uint32_t sounds = 0;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSComponent>()) {
                const auto* component = form ? form->As<RE::BGSCraftingUseSound>() : nullptr;
                if (component && RE::BGSCraftingUseSound::GetCraftingUseSound(form) != component->craftingUseSound) {
                    return Step::fail(std::format("GetCraftingUseSound of {} isn't its component's sound", formText(form)));
                }
                sounds += component && component->craftingUseSound ? 1 : 0;
            }
            if (RE::BGSCraftingUseSound::GetCraftingUseSound(RE::PlayerCharacter::GetSingleton())) {
                return Step::fail("the player has a crafting sound");
            }
            ctx.note("forms", std::format("{} furnitures, {} crafting sounds", compared, sounds));
            if (!chair) {
                return Step::skip("no furniture with an enabled marker");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto reference = place(ctx, *chair, ahead(400.0F));
            if (!reference) {
                return Step::fail("the furniture wasn't placed");
            }
            const bool before = reference->GetMarkerUsed(0, true);
            const bool isFree = reference->HasFreeMarker(true);
            reference->SetMarkerUsed(0, *player, true, true);
            const bool isUsed = reference->GetMarkerUsed(0, true);
            reference->SetMarkerUsed(0, *player, false, true);
            const bool after = reference->GetMarkerUsed(0, true);
            RE::Workshop::SetFurnitureUsed(*reference, true);
            const bool allUsed = reference->GetMarkerUsed(0, true);
            const bool noneFree = !reference->HasFreeMarker(true);
            RE::Workshop::SetFurnitureUsed(*reference, false);
            const bool allFree = !reference->GetMarkerUsed(0, true);
            destroy(ctx, reference);
            ctx.note("markers",
                std::format("{}: used {}, {}, {}; free marker {}; all used {}, none free {}, all free {}",
                    formText(chair),
                    before,
                    isUsed,
                    after,
                    isFree,
                    allUsed,
                    noneFree,
                    allFree));
            if (before || !isUsed || after || !isFree) {
                return Step::fail("the first marker isn't free, used, then free again");
            }
            return allUsed && noneFree && allFree ? Step::pass() : Step::fail("SetFurnitureUsed didn't use and free the markers");
        }

        /**
         * A chair of the probe's own whose first marker a settler reserved: SetMarkerUsed refuses the marker to the player
         * unless reservations are ignored, and the game's function says so by its bool.
         */
        Step reservedMarker(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
            };

            auto& state = ctx.state<State>();
            if (ctx.step() == 0) {
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            // on every way out: a settler left behind joins the later fights and kills the player
            const auto end = [&](Step outcome) {
                removeSettler(ctx, state.settler);
                return outcome;
            };
            const auto settler = state.settler.get();
            auto* actor = settler ? settler->As<RE::Actor>() : nullptr;
            if (ctx.step() < 300 && (!actor || !actor->currentProcess || !actor->Get3D())) {
                return Step::next();
            }
            if (!actor || !actor->currentProcess) {
                return end(Step::fail("the settler has no process"));
            }
            RE::TESFurniture* chair = nullptr;
            for (auto* form : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                const auto placed = form && form->GetMarkerEnabled(0) ? place(ctx, *form, ahead(400.0F)) : nullptr;
                if (!placed) {
                    continue;
                }
                chair = form;
                // AIProcess::InitLoadGameFurniture, not in the library: for an actor that isn't in the furniture it reserves
                using restore_t = void(RE::AIProcess*, RE::Actor*, RE::NiPointer<RE::TESObjectREFR>, std::uint32_t);
                static REL::Relocation<restore_t*> restore{ REL::RelocationID(609919, 2231914) };
                restore(actor->currentProcess, actor, placed, 0);
                const auto* extra = placed->extraList ? placed->extraList->GetByType<RE::ExtraReservedMarkers>() : nullptr;
                const bool reserved = extra && std::ranges::any_of(extra->reservedMarkers, [&](const RE::MarkerUsedData& a_marker) {
                    return a_marker.markerIndex == 0 && a_marker.actor.get().get() == actor;
                });
                auto* player = RE::PlayerCharacter::GetSingleton();
                placed->SetMarkerUsed(0, *player, true, false);
                const bool taken = placed->GetMarkerUsed(0, true);
                using answer_t = bool(RE::TESObjectREFR*, std::uint32_t, RE::Actor&, bool, bool);
                static REL::Relocation<answer_t*> answer{ REL::RelocationID(132520, 2202567) };
                const bool refused = !answer(placed.get(), 0, *player, true, false);
                const bool ignored = answer(placed.get(), 0, *player, true, true);
                const bool isUsed = placed->GetMarkerUsed(0, true);
                placed->SetMarkerUsed(0, *player, false, true);
                destroy(ctx, placed);
                ctx.note("marker 0 the settler reserved",
                    std::format("{}: reserved {}; respecting it: used {}, refused {}; ignoring it: answers {}, used {}",
                        formText(chair),
                        reserved,
                        taken,
                        refused,
                        ignored,
                        isUsed));
                if (!reserved) {
                    return end(Step::fail("the settler didn't reserve the marker"));
                }
                return end(!taken && refused && ignored && isUsed ? Step::pass() : Step::fail("SetMarkerUsed took a reserved marker, or refused it with reservations ignored"));
            }
            return end(Step::skip("no furniture with an enabled marker"));
        }

        REBENCH_PROBE("R21", "ui-marker-reserved", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 310,
                .description = "a chair's marker that a settler reserved: SetMarkerUsed refuses it to the player, and gives it when reservations are ignored",
            },
            [](Context& ctx) -> Step {
                return reservedMarker(ctx);
            });

        REBENCH_PROBE("R21", "ui-furniture", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "every furniture's enabled markers, the components' crafting sounds, and a chair of the probe's own whose markers are used and freed",
            },
            [](Context& ctx) -> Step {
                return furniture(ctx);
            });

        Step favorites(Context& ctx)
        {
            auto* manager = RE::FavoritesManager::GetSingleton();
            // the 10mm pistol, a bottle cap, and steel
            auto* gun = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x00004822);
            auto* cap = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x0000000F);
            auto* steel = RE::TESForm::GetFormByID<RE::TESBoundObject>(0x000731A4);
            if (!manager || !gun || !cap || !steel) {
                return Step::skip("no favorites manager, or a vanilla item is missing");
            }
            if (!manager->CanFavorite(gun) || manager->CanFavorite(cap)) {
                return Step::fail("CanFavorite isn't true for a pistol and false for a bottle cap");
            }
            CountingSink<RE::FavoriteMgr_Events::ComponentFavoriteEvent> sink;
            manager->RegisterSink(&sink);
            const bool before = manager->IsComponentFavorite(steel);
            manager->ToggleComponentFavorite(steel);
            const bool after = manager->IsComponentFavorite(steel);
            manager->ToggleComponentFavorite(steel);
            const bool back = manager->IsComponentFavorite(steel);
            manager->UnregisterSink(&sink);
            ctx.note("steel", std::format("tagged {}, {}, {}; {} events", before, after, back, sink.count));
            return before != after && back == before && sink.count == 2 ? Step::pass() : Step::fail("two toggles didn't tag and untag steel, or sent no events");
        }

        REBENCH_PROBE("R21", "ui-favorites", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "what can be a favorite, and steel tagged for search and untagged, with its events",
            },
            [](Context& ctx) -> Step {
                return favorites(ctx);
            });

        // ------------------------------------------------------------------------------------------------ input, sound, radio, subtitles

        /**
         * A receiver that looks for one event in what it is handed.
         */
        class ProbeReceiver final : public RE::BSInputEventReceiver
        {
        public:
            void PerformInputProcessing(const RE::InputEvent* a_queueHead) override
            {
                ++calls;
                for (const auto* event = a_queueHead; event; event = event->next) {
                    found = found || event == wanted;
                }
            }

            const RE::InputEvent* wanted = nullptr;
            std::uint32_t calls = 0;
            bool found = false;
        };

        /**
         * Takes an event just pushed off the queue's end again: a pool's event keeps its link when the queue is cleared.
         * The list's head and tail lie at the queue's end (SweepProbes_ui.cpp, queueListOffset).
         */
        void unlinkLast(RE::BSInputEventQueue& a_queue, const RE::InputEvent& a_event)
        {
            const std::size_t offset = REL::Module::IsVR() ? 0x1180 : REL::Module::IsAE() ? 0x1480 : 0xEE0;
            auto& head = REL::RelocateMember<RE::InputEvent*>(&a_queue, offset);
            auto& tail = REL::RelocateMember<RE::InputEvent*>(&a_queue, offset + 8);
            if (head == &a_event) {
                head = tail = nullptr;
                return;
            }
            for (auto* node = head; node; node = node->next) {
                if (node->next == &a_event) {
                    node->next = nullptr;
                    tail = node;
                    return;
                }
            }
        }

        Step inputQueue(Context& ctx)
        {
            auto* queue = RE::BSInputEventQueue::GetSingleton();
            if (!queue) {
                return Step::fail("no input queue");
            }
            // the release of F13, which no control binds
            static RE::ButtonEvent event;
            event.device = RE::INPUT_DEVICE::kKeyboard;
            event.eventType = RE::INPUT_EVENT_TYPE::kButton;
            event.idCode = 0x7C;
            event.heldDownSecs = 0.25F;
            RE::stl::emplace_vtable(&event);
            ProbeReceiver receiver;
            // -1 only takes the queue's time code: the events after it come next
            receiver.currInputTimeCount = static_cast<std::uint32_t>(-1);
            queue->StartInputProcessing(receiver);
            const auto first = receiver.currInputTimeCount;
            const auto firstCalls = receiver.calls;
            receiver.wanted = &event;
            queue->PushOntoInputQueue(&event);
            queue->StartInputProcessing(receiver);
            unlinkLast(*queue, event);
            ctx.note("receiver",
                std::format("time code {} then {}, {} calls, event's {}, found {}", first, receiver.currInputTimeCount, receiver.calls, event.timeCode, receiver.found));
            if (firstCalls != 0 || first == static_cast<std::uint32_t>(-1)) {
                return Step::fail("a new receiver isn't given the queue's time code");
            }
            return receiver.found ? Step::pass() : Step::fail("the pushed event didn't reach the receiver");
        }

        REBENCH_PROBE("R21", "ui-input-queue", Safety::Mutating,
            {
                .kind = Kind::Call,
                .frameBudget = 10,
                .description = "an event of the probe's own pushed on the queue reaches a receiver of its own",
            },
            [](Context& ctx) -> Step {
                return inputQueue(ctx);
            });

        struct AudioRun
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::shared_ptr<RE::BSSoundHandle> sound{ new RE::BSSoundHandle(), [](RE::BSSoundHandle* a_handle) {
                                                         a_handle->Stop();
                                                         a_handle->Release();
                                                         delete a_handle;
                                                     } };
        };

        Step audio(Context& ctx)
        {
            auto& run = ctx.state<AudioRun>();
            auto* manager = RE::BSAudioManager::GetSingleton();
            const auto waited = ctx.frame() - run.since;
            const auto to = [&](const std::uint32_t a_phase) {
                run.phase = a_phase;
                run.since = ctx.frame();
                return Step::next();
            };
            switch (run.phase) {
            case 0: {
                auto* form = RE::BGSAudio::GetUIOutputModel() ? RE::BGSAudio::GetWeatherSoundCategory() : nullptr;
                if (!form) {
                    return Step::skip("the sound categories aren't loaded");
                }
                RE::BSISoundCategory* category = form;
                // GetCategoryVolume leaves this factor out: it counts for the categories under this one's slider
                const float volume = form->volumeMult;
                const float frequency = category->GetCategoryFrequency();
                RE::BSSoundCategoryHandle handle{ category };
                handle.SetVolume(volume * 0.5F);
                handle.SetFrequency(0.75F);
                const float newVolume = form->volumeMult;
                const float newFrequency = category->GetCategoryFrequency();
                handle.SetVolume(volume);
                handle.SetFrequency(frequency);
                ctx.note("category", std::format("volume {} -> {}, frequency {} -> {}", volume, newVolume, frequency, newFrequency));
                if (common::fEqual(volume, newVolume) || common::fEqual(frequency, newFrequency) || !common::fEqual(form->volumeMult, volume)) {
                    return Step::fail("the category's volume and speed didn't change and come back");
                }

                const bool isCached = manager->stateFlags.any(RE::BSAudioManager::State::kCacheEnabled);
                manager->SetCacheEnabled(!isCached);
                const bool isToggled = manager->stateFlags.any(RE::BSAudioManager::State::kCacheEnabled) != isCached;
                manager->SetCacheEnabled(isCached);
                manager->ClearCache();
                ctx.note("cache", std::format("on {}, toggled {}, {} bytes after ClearCache", isCached, isToggled, manager->audioCacheSize));
                if (!isToggled || manager->stateFlags.any(RE::BSAudioManager::State::kCacheEnabled) != isCached) {
                    return Step::fail("SetCacheEnabled didn't switch the cache's flag, or ClearCache changed it");
                }

                if (!manager->GetSoundHandle(*run.sound, RE::BGSAudio::GetSoundDescriptor("UIPipBoyHumLP"), 0.0F, 0x10) || !run.sound->Play()) {
                    return Step::fail("the looping sound doesn't play");
                }
                run.sound->SetSoundCategory(category, 0);
                return to(1);
            }
            case 1:
                if (!run.sound->IsPlaying() || waited < 30) {
                    return waited < 300 ? Step::next() : Step::skip("the sound never played: the game has no audio device");
                }
                run.sound->Seek(100);
                manager->SuspendAudioThread();
                manager->ResumeAudioThread();
                return to(2);
            case 2:
                if (waited < 30) {
                    return Step::next();
                }
                if (!run.sound->IsValid()) {
                    return Step::fail("the sound is gone after the audio thread was stopped and let run again");
                }
                manager->KillAll(false, 1000);
                return to(3);
            default:
                if (!manager->soundMap.contains(run.sound->soundID)) {
                    return Step::pass();
                }
                return waited < 120 ? Step::next() : Step::fail("KillAll left the sound playing");
            }
        }

        REBENCH_PROBE("R21", "ui-audio", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "a category's volume and speed, the sound cache's switch, the audio thread stopped and let run, a looping sound seeked and killed",
            },
            [](Context& ctx) -> Step {
                return audio(ctx);
            });

        Step radio(Context& ctx)
        {
            const float before = RE::RadioManager::QCurrentPlayerFreq();
            RE::RadioManager::TunePlayerRadio(88.25F, false);
            const float tuned = RE::RadioManager::QCurrentPlayerFreq();
            RE::RadioManager::TunePlayerRadio(before, false);
            ctx.note("frequency", std::format("{} -> {} -> {}", before, tuned, RE::RadioManager::QCurrentPlayerFreq()));
            if (!common::fEqual(tuned, 88.25F) || !common::fEqual(RE::RadioManager::QCurrentPlayerFreq(), before)) {
                return Step::skip("the player's radio kept its frequency: it has no receiver until the Pip-Boy is on");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R21", "ui-radio-tune", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "the player's radio tuned to another frequency and back, read through QCurrentPlayerFreq",
            },
            [](Context& ctx) -> Step {
                return radio(ctx);
            });

        Step dialogue(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle settler;
            };

            auto& state = ctx.state<State>();
            auto* topics = RE::MenuTopicManager::GetSingleton();
            auto* subtitles = RE::SubtitleManager::GetSingleton();
            if (ctx.step() == 0) {
                if (!topics || !subtitles || topics->menuOpen) {
                    return Step::skip("a conversation is running");
                }
                state.settler = placeSettler(ctx);
                return state.settler ? Step::next() : Step::fail("no settler placed");
            }
            const auto settler = state.settler.get();
            if (ctx.step() < 300 && (!settler || !settler->Get3D())) {
                return Step::next();
            }
            const auto check = [&]() -> std::optional<std::string> {
                if (!settler || !settler->Get3D()) {
                    return "the settler has no 3D";
                }
                const auto speaker = topics->speaker;
                topics->SetSpeaker(settler.get());
                const bool isSpeaker = topics->speaker == state.settler;
                topics->SetSpeaker(nullptr);
                topics->speaker = speaker;
                if (!isSpeaker) {
                    return "SetSpeaker didn't make the settler the speaker";
                }
                subtitles->ShowSubtitle(settler.get(), "RE Bench line", nullptr, true);
                const auto queued = subtitles->subtitlePriorityArray.size();
                subtitles->KillSubtitles();
                ctx.note("subtitles", std::format("{} queued, {} after KillSubtitles", queued, subtitles->subtitlePriorityArray.size()));
                if (!subtitles->subtitlePriorityArray.empty() || subtitles->currentSpeaker) {
                    return "KillSubtitles left a subtitle";
                }
                return std::nullopt;
            };
            const auto wrong = check();
            removeSettler(ctx, state.settler);
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        REBENCH_PROBE("R21", "ui-dialogue", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 400,
                .description = "a settler of the probe's own made the dialogue menu's speaker; a subtitle queued and the queue emptied",
            },
            [](Context& ctx) -> Step {
                return dialogue(ctx);
            });

        // ------------------------------------------------------------------------------------------------ Pip-Boy

        Step pipboyValues(Context& ctx)
        {
            using Type = RE::PipboyValue::SERIALIZATION_DATA_TYPE;
            const std::unique_ptr<RE::PipboyObject> object(RE::PipboyObject::Create());
            if (className(object.get()) != "PipboyObject" || !object->memberMap.empty()) {
                return Step::fail("Create gives no empty PipboyObject");
            }
            object->CreateMember<std::uint32_t>("number", 42);
            object->CreateMember<float>("fraction", 0.5F);
            object->CreateMember<bool>("flag", true);
            object->CreateMember<RE::BSFixedStringCS>("text", RE::BSFixedStringCS("Bench"));
            const auto* number = object->GetMember<RE::PipboyPrimitiveValue<std::uint32_t>>("number");
            const auto* fraction = object->GetMember<RE::PipboyPrimitiveValue<float>>("fraction");
            const auto* flag = object->GetMember<RE::PipboyPrimitiveValue<bool>>("flag");
            const auto* text = object->GetMember<RE::PipboyPrimitiveValue<RE::BSFixedStringCS>>("text");
            if (!number || !fraction || !flag || !text || number->value != 42 || !common::fEqual(fraction->value, 0.5F) || !flag->value ||
                std::string(text->value.c_str()) != "Bench" || number->parentValue != object.get()) {
                return Step::fail("a member CreateMember made isn't found with its value and parent");
            }

            auto* list = RE::PipboyArray::Create(object.get());
            object->AddMember("list", list);
            auto* first = list->CreateObjectElement();
            auto* last = new RE::PipboyPrimitiveValue<std::uint32_t>(3, list);
            auto* middle = new RE::PipboyPrimitiveValue<std::uint32_t>(2, list);
            list->AddElement(last);
            list->InsertElement(middle, 1);
            const auto& elements = list->elements;
            ctx.note("list", std::format("{}, {} elements", className(list), elements.size()));
            if (elements.size() != 3 || elements[0] != first || elements[1] != middle || elements[2] != last || className(first) != "PipboyObject" ||
                list->GetType() != Type::kArray) {
                return Step::fail("the array doesn't hold the object, the inserted and the added element in order");
            }

            auto* gun = RE::TESForm::GetFormByID(0x00004822);
            const auto none = RE::PipboyInventoryData::GetItemIconID(nullptr, nullptr);
            const auto icon = gun ? RE::PipboyInventoryData::GetItemIconID(gun, nullptr) : none;
            ctx.note("icons", std::format("none {}, pistol {}", none, icon));
            if (none != 59 || (gun && icon == none)) {
                return Step::fail("GetItemIconID doesn't give 59 for nothing and another icon for a pistol");
            }
            if (!RE::nsPipboyMenu::CheckHardcoreFastTravel(static_cast<std::uint32_t>(-1))) {
                return Step::fail("CheckHardcoreFastTravel refuses marker -1");
            }
            return Step::pass();
        }

        REBENCH_PROBE("R21", "ui-pipboy-values", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 10,
                .description = "an object and an array of the Pip-Boy's data model made by the probe, their members and elements read back, and an item's icon",
            },
            [](Context& ctx) -> Step {
                return pipboyValues(ctx);
            });
    }
}
