// Round 13 (R13), area ui: the UI markers r2 to r12 left checked. Three parts, each in its own namespace:
// workshop (r13_ui_ws: the power grid's functions on wires and items of the probe's own, workshop mode in the
// settlement around the player, BuildABot in RobotModMenu), Interface3D (r13_ui_i3d: a renderer of the probe's own and
// the renderers' globals, Inventory3DManager::ClearModel), and the Pip-Boy and menus (r13_ui_pip: PipboyManager's
// lowering, raising, cursor and open paths, the Pip-Boy task, the power armor glass, the HUD rollover's buttons and
// quick container rows, IMenu's code object and capture thread, Console::DisplayRef).

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/DWatches.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

namespace re_bench::probe::r13_ui_ws
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        // ---------------------------------------------------------------------------------------------- shared

        /**
         * A sink that counts and keeps each event a source sends while it is registered (any thread).
         */
        template <class Event>
        class Listener final : public RE::BSTEventSink<Event>
        {
        public:
            explicit Listener(RE::BSTEventSource<Event>* a_source)
                : _source(a_source)
            {
                if (_source) {
                    _source->RegisterSink(this);
                }
            }

            Listener(const Listener&) = delete;
            Listener& operator=(const Listener&) = delete;

            ~Listener() override
            {
                if (_source) {
                    _source->UnregisterSink(this);
                }
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                const std::scoped_lock lock(_lock);
                _events.push_back(a_event);
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] std::vector<Event> events() const
            {
                const std::scoped_lock lock(_lock);
                return _events;
            }

        private:
            RE::BSTEventSource<Event>* _source;
            mutable std::mutex _lock;
            std::vector<Event> _events;
        };

        std::string readString(std::uintptr_t a_address)
        {
            std::string text;
            for (auto c = REL::guarded_read<char>(a_address); c && *c && text.size() < 300; c = REL::guarded_read<char>(++a_address)) {
                text += *c;
            }
            return text;
        }

        /**
         * The decorated names of an object's class and all its bases from the game exe's RTTI; empty for an object of
         * another module (as S10's checkSources reads them).
         */
        std::vector<std::string> baseNames(const void* a_object)
        {
            const auto image = REL::Module::get().base();
            const auto vtable = REL::guarded_read<std::uintptr_t>(a_object);
            const auto locator = vtable ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto itself = locator ? REL::guarded_read<std::uint32_t>(*locator + 0x14) : std::nullopt;
            if (!itself || *locator - *itself != image) {
                return {};
            }
            const auto read = [&](const std::uintptr_t a_rva) {
                return REL::guarded_read<std::uint32_t>(image + a_rva).value_or(0);
            };
            const auto hierarchy = read(*locator - image + 0x10);
            const auto count = std::min(read(hierarchy + 0x08), 200u);
            const auto bases = read(hierarchy + 0x0C);
            std::vector<std::string> names;
            for (std::uint32_t i = 0; i < count; ++i) {
                names.push_back(readString(image + read(read(bases + i * sizeof(std::uint32_t))) + 0x10));
            }
            return names;
        }

        /**
         * The sinks registered with an event source: BSTEventSource keeps them in the array behind its 8-byte lock.
         */
        std::vector<const void*> sinksOf(const void* a_source)
        {
            const auto data = REL::guarded_read<std::uintptr_t>(reinterpret_cast<std::uintptr_t>(a_source) + 0x08).value_or(0);
            const auto count = std::min(REL::guarded_read<std::uint32_t>(reinterpret_cast<std::uintptr_t>(a_source) + 0x18).value_or(0), 1000u);
            std::vector<const void*> sinks;
            for (std::uint32_t i = 0; i < count; ++i) {
                sinks.push_back(reinterpret_cast<const void*>(REL::guarded_read<std::uintptr_t>(data + i * sizeof(void*)).value_or(0)));
            }
            return sinks;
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

        /**
         * The probe's own references: placed, linked to the workshop when asked, deleted again at the end (ownRef).
         */
        struct Owned
        {
            std::vector<RE::ObjectRefHandle> refs;

            RE::NiPointer<RE::TESObjectREFR> place(Context& a_ctx, RE::TESBoundObject& a_object, const RE::NiPoint3& a_position)
            {
                const auto handle = game::placeInWorld(a_object, a_position, RE::PlayerCharacter::GetSingleton()->data.angle.z);
                auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (reference) {
                    a_ctx.ownRef(reference->GetFormID());
                    refs.push_back(handle);
                }
                return reference;
            }

            void adopt(Context& a_ctx, RE::TESObjectREFR& a_reference)
            {
                a_ctx.ownRef(a_reference.GetFormID());
                refs.emplace_back(&a_reference);
            }

            [[nodiscard]] bool loaded() const
            {
                return std::ranges::all_of(refs, [](const RE::ObjectRefHandle& a_handle) {
                    const auto reference = a_handle.get();
                    return reference && reference->Get3D();
                });
            }

            void destroyAll(Context& a_ctx)
            {
                for (auto& handle : refs) {
                    if (const auto reference = handle.get(); reference && !reference->IsDeleted()) {
                        a_ctx.destroyRef(reference->GetFormID(), [&] {
                            game::deleteReference(*reference);
                        });
                    }
                }
                refs.clear();
            }
        };

        /**
         * The keyword a workshop's items link to it by (WorkshopItemKeyword, which f4sevr takes from the WorkshopItem
         * default object): found by its editor ID, which keywords keep.
         */
        RE::BGSKeyword* workshopItemKeyword()
        {
            for (auto* keyword : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>()) {
                if (keyword && _stricmp(keyword->GetFormEditorID(), "WorkshopItemKeyword") == 0) {
                    return keyword;
                }
            }
            return nullptr;
        }

        /**
         * The property sheet value of a_value on a base object that has one, else 0.
         */
        float propertyOf(const RE::TESForm& a_form, const RE::ActorValueInfo* a_value)
        {
            const auto* sheet = a_form.As<RE::BGSPropertySheet>();
            if (!sheet || !sheet->properties || !a_value) {
                return 0.0F;
            }
            for (const auto& [form, value] : *sheet->properties) {
                if (form == a_value) {
                    return value.f;
                }
            }
            return 0.0F;
        }

        bool hasTerminalLinkKeyword(const RE::TESForm& a_form)
        {
            const auto* keywords = a_form.As<RE::BGSKeywordForm>();
            bool found = false;
            if (keywords) {
                keywords->ForEachKeyword([&](RE::BGSKeyword* a_keyword) {
                    // sTerminalLinkKeywordPrefix: TerminalUtils::GetTerminalLinkKeyword takes the keyword starting with it
                    found = std::string_view(a_keyword->GetFormEditorID()).starts_with("LinkTerminal");
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        /**
         * The workshop pieces the probes build with, by what the engine reads of them: a generator (PowerGenerated), a
         * lamp (PowerRequired; one with a LinkTerminal keyword when there is one), a terminal (a recipe's BGSTerminal), a
         * radiator (PowerRadiation), each a recipe's created object with a model; the wire is the wire node's form. The
         * wireless receiver is one PowerUtils::ItemIsPowerReceiver takes (VR 0x20BA50, OG 210626, AE 2195060): the
         * CanBePowered keyword or a nonzero CanBePoweredAV, without the PowerConnection keyword, WorkshopPowerConnection,
         * PowerRadiation or WorkshopSnapTransmitsPower: an item with a wire connector is never powered by a radiator.
         */
        struct Pieces
        {
            RE::TESBoundObject* generator = nullptr;
            RE::TESBoundObject* lamp = nullptr;
            RE::TESBoundObject* terminal = nullptr;
            RE::TESBoundObject* radiator = nullptr;
            RE::TESBoundObject* wire = nullptr;
            RE::TESBoundObject* receiver = nullptr;
        };

        /**
         * The default objects ItemIsPowerReceiver reads (BGSDefaultObject holders "CanBePowered", "CanBePoweredAV",
         * "PowerConnection", their form at +0x20; VR's static initialisers at 0x29CD710 / 0x29CD750 / 0x29CDC10).
         */
        template <class T>
        T* receiverDefault(const int a_which)
        {
            static const REL::Relocation<T**> canBePowered{ REL::VariantID(829709, 2689895, 0x5941720, 4797185) };
            static const REL::Relocation<T**> canBePoweredAV{ REL::VariantID(783297, 2689897, 0x5941758, 4797187) };
            static const REL::Relocation<T**> powerConnection{ REL::VariantID(643407, 2689902, 0x5941800, 4797192) };
            return *(a_which == 0 ? canBePowered : a_which == 1 ? canBePoweredAV : powerConnection).get();
        }

        bool hasKeyword(const RE::TESForm& a_form, const RE::TESForm* a_keyword)
        {
            const auto* keywords = a_form.As<RE::BGSKeywordForm>();
            bool found = false;
            if (keywords && a_keyword) {
                keywords->ForEachKeyword([&](RE::BGSKeyword* a_each) {
                    found = a_each == a_keyword;
                    return found ? RE::BSContainer::ForEachResult::kStop : RE::BSContainer::ForEachResult::kContinue;
                });
            }
            return found;
        }

        /**
         * Whether a base passes ItemIsPowerReceiver's checks on its own keywords and property sheet.
         */
        bool receivesPower(const RE::TESForm& a_object)
        {
            const auto* values = RE::ActorValue::GetSingleton();
            auto* canBePowered = receiverDefault<RE::BGSKeyword>(0);
            auto* canBePoweredAV = receiverDefault<RE::ActorValueInfo>(1);
            auto* powerConnection = receiverDefault<RE::BGSKeyword>(2);
            const bool powered = hasKeyword(a_object, canBePowered) || (canBePoweredAV && !common::fEqual(propertyOf(a_object, canBePoweredAV), 0.0F));
            return powered && !hasKeyword(a_object, powerConnection) && common::fEqual(propertyOf(a_object, values->workshopPowerConnection), 0.0F) &&
                   propertyOf(a_object, values->powerRadation) <= 0.0F && common::fEqual(propertyOf(a_object, values->workshopSnapTransmitsPower), 0.0F);
        }

        Pieces findPieces()
        {
            Pieces pieces;
            const auto* values = RE::ActorValue::GetSingleton();
            RE::TESBoundObject* anyLamp = nullptr;
            for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                auto* created = recipe ? recipe->GetCreatedItem() : nullptr;
                auto* object = created ? created->As<RE::TESBoundObject>() : nullptr;
                if (!object) {
                    continue;
                }
                if (!pieces.terminal && object->GetFormType() == RE::ENUM_FORM_ID::kTERM) {
                    pieces.terminal = object;
                }
                if (!pieces.generator && propertyOf(*object, values->powerGenerated) > 0.0F) {
                    pieces.generator = object;
                }
                if (!pieces.radiator && propertyOf(*object, values->powerRadation) > 0.0F) {
                    pieces.radiator = object;
                }
                if (propertyOf(*object, values->powerRequired) > 0.0F) {
                    if (!anyLamp) {
                        anyLamp = object;
                    }
                    if (!pieces.lamp && hasTerminalLinkKeyword(*object)) {
                        pieces.lamp = object;
                    }
                }
                if (!pieces.receiver && receivesPower(*object)) {
                    pieces.receiver = object;
                }
            }
            if (!pieces.lamp) {
                pieces.lamp = anyLamp;
            }
            // Workshop::WireNode, the node the menu's wire placement builds from (Sweep/worldforms-workshop-items reads it)
            static REL::Relocation<RE::Workshop::WorkshopMenuNode*> wireNode{ REL::RelocationID(450339, 2690085, 450339, 4797373) };
            if (auto* form = wireNode->form; form && form->GetFormType() == RE::ENUM_FORM_ID::kBNDS) {
                pieces.wire = form->As<RE::TESBoundObject>();
            }
            if (!pieces.wire) {
                auto& splines = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSBendableSpline>();
                pieces.wire = splines.empty() ? nullptr : splines[0];
            }
            return pieces;
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "none";
        }

        RE::Workshop::ExtraData* workshopExtra(RE::TESObjectREFR& a_workshop)
        {
            return a_workshop.extraList ? a_workshop.extraList->GetByType<RE::Workshop::ExtraData>() : nullptr;
        }

        /**
         * The entries of a BSTScatterTable read raw, as the engine lays one out (PowerGrid::AreDirectlyConnected, VR
         * 0x250670, reads the adjacency map so: capacity at 0C, entries at 28): each a_entry bytes long, its next pointer
         * last, null in a free one. Raw, because BSTSet<GridConnection> can't be instantiated (no operator==).
         */
        template <class F>
        void forEachEntry(const std::uintptr_t a_table, const std::size_t a_entry, F&& a_each)
        {
            const auto capacity = std::min(REL::guarded_read<std::uint32_t>(a_table + 0x0C).value_or(0), 65536u);
            const auto entries = REL::guarded_read<std::uintptr_t>(a_table + 0x28).value_or(0);
            for (std::uint32_t i = 0; entries && i < capacity; ++i) {
                const auto entry = entries + i * a_entry;
                if (REL::guarded_read<std::uintptr_t>(entry + a_entry - 8).value_or(0) != 0) {
                    a_each(entry);
                }
            }
        }

        /**
         * A grid's adjacency map (CL's at 00), by address: naming the member's type looks up its operator& through its
         * template arguments, which instantiates BSTSet<GridConnection>.
         */
        std::uintptr_t adjacencyOf(const RE::PowerUtils::PowerGrid* a_grid)
        {
            return reinterpret_cast<std::uintptr_t>(a_grid);
        }

        /**
         * The form IDs the workshop's grids connect a_node to: its adjacency map entry {key, set} (0x18 bytes), the
         * set's entries GridConnection {connection, connector} (0x10 with next).
         */
        std::set<std::uint32_t> neighbours(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_node)
        {
            std::set<std::uint32_t> out;
            for (const auto* grid : a_extra.powerGrid) {
                if (!grid) {
                    continue;
                }
                forEachEntry(adjacencyOf(grid), 0x18, [&](const std::uintptr_t a_entry) {
                    if (REL::guarded_read<std::uint32_t>(a_entry).value_or(0) != a_node) {
                        return;
                    }
                    if (const auto set = REL::guarded_read<std::uintptr_t>(a_entry + 8).value_or(0)) {
                        forEachEntry(set, 0x10, [&](const std::uintptr_t a_connection) {
                            out.insert(REL::guarded_read<std::uint32_t>(a_connection).value_or(0));
                        });
                    }
                });
            }
            return out;
        }

        bool inGrid(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_node)
        {
            bool found = false;
            for (const auto* grid : a_extra.powerGrid) {
                if (grid) {
                    forEachEntry(adjacencyOf(grid), 0x18, [&](const std::uintptr_t a_entry) {
                        found = found || REL::guarded_read<std::uint32_t>(a_entry).value_or(0) == a_node;
                    });
                }
            }
            return found;
        }

        /**
         * Whether the grids connect a and b, directly or through one node between them (a wire).
         */
        bool connected(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_a, const std::uint32_t a_b)
        {
            const auto fromA = neighbours(a_extra, a_a);
            if (fromA.contains(a_b) || neighbours(a_extra, a_b).contains(a_a)) {
                return true;
            }
            return std::ranges::any_of(fromA, [&](const std::uint32_t a_middle) {
                return neighbours(a_extra, a_middle).contains(a_b);
            });
        }

        std::string neighboursText(const RE::Workshop::ExtraData& a_extra, const std::uint32_t a_node)
        {
            std::string text;
            for (const auto id : neighbours(a_extra, a_node)) {
                text += std::format("{:08X} ", id);
            }
            return text.empty() ? "none" : text;
        }

        /**
         * The links of a reference's ExtraLinkedRef: (keyword editor ID, target form ID).
         */
        std::vector<std::pair<std::string, std::uint32_t>> linksOf(RE::TESObjectREFR& a_reference)
        {
            std::vector<std::pair<std::string, std::uint32_t>> links;
            auto* extra = a_reference.extraList ? a_reference.extraList->GetByType<RE::ExtraLinkedRef>() : nullptr;
            if (!extra) {
                return links;
            }
            for (const auto& link : extra->linkedRefs) {
                const auto word = REL::guarded_read<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&link) + 8).value_or(0);
                // a link kept by form ID has the upper 4 bytes zero, a pointer has a TESObjectREFR there
                const std::uint32_t target = (word >> 32) == 0 ? static_cast<std::uint32_t>(word) : link.ref ? link.ref->GetFormID() : 0;
                links.emplace_back(link.keyword ? link.keyword->GetFormEditorID() : "", target);
            }
            return links;
        }

        // the engine's own ExtraData::RemoveItem (VR 0x2062D0, OG 1456203, 1.10.984 and 1.11.240 2194997 by IDMatch):
        // takes a probe's item out of the workshop's grids before it is deleted
        void removeFromGrids(RE::Workshop::ExtraData& a_extra, RE::TESObjectREFR& a_item)
        {
            using func_t = void (*)(RE::Workshop::ExtraData*, RE::TESObjectREFR*);
            static REL::Relocation<func_t> func{ REL::VariantID(1456203, 2194997, 0x2062D0) };
            func(&a_extra, &a_item);
        }

        // the engine's own PowerUtils::ItemIsPowerReceiver (OG 210626, NG and AE 2195060, VR 0x20BA50 by IDMatch): what
        // a radiator's AddItem and UpdateMovingWirelessItem connect
        bool itemIsPowerReceiver(RE::TESObjectREFR& a_item)
        {
            using func_t = bool (*)(RE::TESObjectREFR&);
            static REL::Relocation<func_t> func{ REL::VariantID(210626, 2195060, 0x20BA50) };
            return func(a_item);
        }

        // the engine's own Workshop::HasActiveEditItem (VR 0x21B0E0, OG 549397, 1.10.984 and 1.11.240 2195149 by
        // IDMatch): the placement item is valid and grabbed
        bool hasActiveEditItem()
        {
            using func_t = bool (*)();
            static REL::Relocation<func_t> func{ REL::VariantID(549397, 2195149, 0x21B0E0) };
            return func();
        }

        /**
         * The current workshop's handle (OG 737927, VR 0x5941CD8, 1.10.984 2689952, 1.11.240 4797241): StartWorkshop sets
         * it, leaving workshop mode clears it (OG 0x217EFA). A receiver's UpdateWirelessConnection looks for a radiator
         * outside the grids among this workshop's linked items only, so outside workshop mode it finds none.
         */
        std::uint32_t& currentWorkshopHandle()
        {
            static REL::Relocation<std::uint32_t*> handle{ REL::VariantID(737927, 2689952, 0x5941CD8, 4797241) };
            return *handle;
        }

        /**
         * Runs a_call with a_workshop as the current workshop, as Workshop::GetLoadedCounts and ScrapAll set the handle
         * around their own work, and puts the old handle back.
         */
        template <class F>
        void asCurrentWorkshop(RE::TESObjectREFR& a_workshop, F&& a_call)
        {
            auto& handle = currentWorkshopHandle();
            const auto before = handle;
            handle = RE::ObjectRefHandle(&a_workshop).native_handle();
            a_call();
            handle = before;
        }

        // ---- the watches: function-start hooks on the engine's own calls (each start has int3 padding before it)

        re::WatchSpec watchCheckAndSet()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1541862, 2224991, 0xC03100) };
            return { .binding = "WorkshopMenu::CheckAndSetItemForPlacement", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec watchUpdateButtonText()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1089189, 2224992, 0xC03210) };
            return { .binding = "WorkshopMenu::UpdateButtonText",
                .function = at.address(),
                .prologues = { "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08", "4C8BDC49894B08" } };
        }

        re::WatchSpec watchToggleEditMode()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1243386, 2195138) };
            return { .binding = "Workshop::ToggleEditMode", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec watchInitializePlacement()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1577199, 2195201, 0x224A20) };
            return { .binding = "Workshop::InitializePlacementReference", .function = at.address(), .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        re::WatchSpec watchSetSelectedEditItem()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(2562, 2195119, 0x2170A0) };
            return { .binding = "Workshop::SetSelectedEditItem", .function = at.address(), .prologues = { "4883EC488B01", "4883EC488B11", "4883EC488B11", "40534883EC40" } };
        }

        re::WatchSpec watchBuildABotUpdate()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1519352, 2219611, 0x9E6CE0) };
            return { .binding = "BuildABot::Update", .function = at.address(), .prologues = { "4055534156", "4055534157", "4055534157", "4055534156" } };
        }

        void hideMessageBox()
        {
            if (RE::UI::GetSingleton()->GetMenuOpen<RE::MessageBoxMenu>()) {
                RE::UIMessageQueue::GetSingleton()->AddMessage(RE::MessageBoxMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
            }
        }

        /**
         * Answers the open message box with its first button, as a click does (OnButtonPress): a box that is only
         * hidden keeps its message queued and comes back (VR's workshop tutorial did), pausing the game again.
         * Answers whether a box was open.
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

        // ---------------------------------------------------------------------------------------------- ui-ws-power

        /**
         * One wire of the probe's own between two of its items, made as PlaceCurrentReference's wire branch makes one
         * (VR 0x21C7E0: UpdateSpline, ConnectSpline, then AddItem, AddConnection, UpdateMovingWirelessItem on both ends,
         * EstablishTerminalLinks), the order f4sevr's AttachWire copies.
         */
        struct WireResult
        {
            bool spline = false;
        };

        WireResult attachWire(RE::Workshop::ExtraData& a_extra, RE::TESObjectREFR& a_wire, RE::TESObjectREFR& a_from, RE::TESObjectREFR& a_to)
        {
            WireResult result;
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            result.spline = RE::SplineUtils::UpdateSpline(&context, a_wire, a_to, 0, a_from, 0);
            RE::SplineUtils::ConnectSpline(&a_from, 0, &a_to, 0, &a_wire);
            a_extra.AddItem(a_wire);
            a_extra.AddConnection(a_from, a_to, &a_wire);
            RE::PowerUtils::UpdateMovingWirelessItem(a_from, a_extra);
            RE::PowerUtils::UpdateMovingWirelessItem(a_to, a_extra);
            return result;
        }

        struct PowerState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Owned owned;
            Pieces pieces;
            RE::ObjectRefHandle workshop;
            RE::BGSKeyword* keyword = nullptr;
            bool moved = false;
            bool started = false;
            std::uint32_t lastOpen = 0;
            // where the player stood before the probe moved them, put back at the end
            std::optional<RE::NiPoint3> movedFrom;
            bool movedBack = false;
            // generator, lamp, terminal, wire 1 (generator-lamp), wire 2 (lamp-terminal), radiator, receiver 1, receiver 2
            std::array<RE::ObjectRefHandle, 8> parts{};
            std::optional<Step> outcome;
            // the wireless part: when the 3D was all there, the radiator's AddItem tries and what connected receiver 1
            // (the radiator's physics query, else the receiver's own search); then the same for receiver 2
            std::uint32_t loadedAt = 0;
            std::uint32_t radiatorTries = 0;
            bool radiatorDone = false;
            bool near1Receives = false;
            bool physicsSeen = false;
            bool receiverReached = false;
            std::uint32_t near2LoadedAt = 0;
            std::uint32_t near2Tries = 0;
            bool near2Before = false;
        };

        // frames the wireless checks wait after the 3D for the physics world to take the bodies, frames between tries,
        // and tries: a body the world doesn't have yet is no hit for the radiator's query
        constexpr std::uint32_t kPhysicsSettle = 60;
        constexpr std::uint32_t kRadiatorRetry = 60;
        constexpr std::uint32_t kRadiatorTries = 4;

        enum Part : std::size_t
        {
            kGenerator,
            kLamp,
            kTerminal,
            kWire1,
            kWire2,
            kRadiator,
            kNear1,
            kNear2,
        };

        RE::NiPointer<RE::TESObjectREFR> part(const PowerState& a_state, const Part a_part)
        {
            return a_state.parts[a_part] ? a_state.parts[a_part].get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        /**
         * A connect point of a reference's model, in world space: its CPA extra data (BSConnectPoint::Parents) holds the
         * points behind its 0x18 bytes as a BSTArray of pointers, each point {reference count, parent name, name, rotation,
         * position, scale} (checked here on the values: a point whose fields don't read as such is passed over).
         */
        std::optional<RE::NiPoint3> connectPoint(RE::TESObjectREFR& a_reference, Context& a_ctx)
        {
            auto* root = a_reference.Get3D();
            auto* parents = root ? root->GetExtraData("CPA") : nullptr;
            if (!parents || className(parents) != "BSConnectPoint::Parents") {
                a_ctx.note(std::format("connect points of {}", formText(&a_reference)),
                    parents ? "CPA isn't a BSConnectPoint::Parents: " + className(parents) : "no CPA extra data");
                return std::nullopt;
            }
            const auto base = reinterpret_cast<std::uintptr_t>(parents);
            const auto data = REL::guarded_read<std::uintptr_t>(base + 0x18).value_or(0);
            const auto count = REL::guarded_read<std::uint32_t>(base + 0x28).value_or(0);
            for (std::uint32_t i = 0; i < std::min(count, 32u); ++i) {
                const auto point = REL::guarded_read<std::uintptr_t>(data + i * 8).value_or(0);
                const auto x = REL::guarded_read<float>(point + 0x28);
                const auto y = REL::guarded_read<float>(point + 0x2C);
                const auto z = REL::guarded_read<float>(point + 0x30);
                const auto scale = REL::guarded_read<float>(point + 0x34);
                if (!point || !x || !y || !z || !scale || !std::isfinite(*x) || std::fabs(*x) > 1000.0F || std::fabs(*y) > 1000.0F || std::fabs(*z) > 1000.0F) {
                    continue;
                }
                std::string parentText;
                if (const auto entry = REL::guarded_read<std::uintptr_t>(point + 0x8).value_or(0)) {
                    for (std::uintptr_t c = 0; c < 64; ++c) {
                        const auto ch = REL::guarded_read<char>(entry + 0x18 + c);
                        if (!ch || *ch == '\0' || *ch < 0x20 || *ch > 0x7E) {
                            break;
                        }
                        parentText += *ch;
                    }
                }
                RE::NiAVObject* parent = root;
                if (!parentText.empty()) {
                    if (auto* child = root->GetObjectByName(RE::BSFixedString(parentText.c_str()))) {
                        parent = child;
                    }
                }
                const RE::NiPoint3 local{ *x, *y, *z };
                const auto world = parent->world.rotate.Transpose() * local + parent->world.translate;
                a_ctx.note(std::format("connect point of {}", formText(&a_reference)),
                    std::format("{} of {} under '{}': local ({:.1f}, {:.1f}, {:.1f})", i, count, parentText, local.x, local.y, local.z));
                return world;
            }
            a_ctx.note(std::format("connect points of {}", formText(&a_reference)), std::format("{} in CPA, none read as a point", count));
            return std::nullopt;
        }

        /**
         * Workshop::GetSnappedReference at a connect point of the first of a_owners whose model has one (the generator's
         * CircuitBreaker01.nif has none; the radiator's has P-WS-Snap). It gives the first reference whose body is within
         * a_distance of the point other than the asking one (OG 1069718: a sphere query); when the asking one has
         * WorkshopSnapTransmitsPower, only one that has it too and a matching connect point. So asked for a_other, which
         * doesn't transmit, it must give the owner, and asked for the owner itself, never the owner.
         */
        std::optional<std::string> checkSnapped(Context& a_ctx, const std::vector<RE::TESObjectREFR*>& a_owners, const std::vector<RE::TESObjectREFR*>& a_others)
        {
            if (REL::Module::IsNG()) {
                a_ctx.note("Workshop::GetSnappedReference", "1.10.984 and 1.11.x inline it: not called");
                return std::nullopt;
            }
            RE::TESObjectREFR* owner = nullptr;
            std::optional<RE::NiPoint3> point;
            for (auto* candidate : a_owners) {
                if (candidate && (point = connectPoint(*candidate, a_ctx))) {
                    owner = candidate;
                    break;
                }
            }
            if (!owner) {
                return "GetSnappedReference: none of the probe's pieces has a connect point to ask at";
            }
            const auto other = std::ranges::find_if(a_others, [&](const RE::TESObjectREFR* a_other) {
                return a_other && a_other != owner;
            });
            auto* cell = owner->GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world || other == a_others.end()) {
                return "GetSnappedReference: no physics world at the piece with a connect point, or no other piece to ask for";
            }
            auto* atOther = RE::Workshop::GetSnappedReference(**other, *point, *world, 8.0F);
            auto* atSelf = RE::Workshop::GetSnappedReference(*owner, *point, *world, 8.0F);
            a_ctx.note("Workshop::GetSnappedReference",
                std::format("at {}'s connect point: asked for {} {}, for {} itself {}", formText(owner), formText(*other), formText(atOther), formText(owner), formText(atSelf)));
            if (atOther != owner) {
                return std::format("GetSnappedReference at {}'s own connect point gave {}, not {}", formText(owner), formText(atOther), formText(owner));
            }
            return atSelf == owner ? std::optional<std::string>("GetSnappedReference gave the asking reference itself") : std::nullopt;
        }

        Step finishPower(Context& a_ctx, PowerState& a_state, RE::Workshop::ExtraData* a_extra)
        {
            if (a_extra) {
                for (const auto index : { kWire1, kWire2 }) {
                    if (const auto wire = part(a_state, index)) {
                        RE::SplineUtils::DisconnectSpline(*wire);
                    }
                }
                for (const auto& handle : a_state.parts) {
                    if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        removeFromGrids(*a_extra, *reference);
                    }
                }
            }
            a_state.owned.destroyAll(a_ctx);
            if (a_state.movedFrom && !a_state.movedBack) {
                // the same worldspace: SetPos per axis puts the player back (a later probe reads the navmesh there)
                for (const auto& [axis, value] : { std::pair{ 'x', a_state.movedFrom->x }, std::pair{ 'y', a_state.movedFrom->y }, std::pair{ 'z', a_state.movedFrom->z } }) {
                    RE::Console::ExecuteCommand(std::format("player.setpos {} {:.1f}", axis, value).c_str());
                }
                a_state.movedBack = true;
                a_state.since = a_ctx.frame();
                return Step::next();
            }
            if (a_state.movedFrom && a_ctx.frame() - a_state.since < 120) {
                return Step::next();
            }
            return a_state.outcome.value_or(Step::fail("no outcome"));
        }

        /**
         * The settlement's workshop, the ways the engine finds one: FindNearestValidWorkshop (the nearest workbench with
         * the WorkshopKeyword whose buildable area holds the player, VR 0x204F20 -> IsReferenceWithinBuildableArea
         * 0x204290), the build area's FindNearbyWorkshop, and Sanctuary's workbench 000250FE by ID for SanctuaryExt.
         */
        RE::TESObjectREFR* findWorkshop(Context& a_ctx, const char* a_when)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* nearest = RE::Workshop::FindNearestValidWorkshop(*player);
            RE::Workshop::StartWorkshopStatus status{};
            auto* nearby = RE::Workshop::FindNearbyWorkshop(status);
            auto* sanctuary = RE::TESForm::GetFormByID<RE::TESObjectREFR>(0x000250FE);
            a_ctx.note(std::format("workshop search {}", a_when),
                std::format("FindNearestValidWorkshop {}, FindNearbyWorkshop {} (status {}), Sanctuary's workbench {}{}",
                    formText(nearest),
                    formText(nearby),
                    std::to_underlying(status),
                    formText(sanctuary),
                    sanctuary ? std::format(" (extra data {}, distance {:.0f})", workshopExtra(*sanctuary) != nullptr, sanctuary->data.location.GetDistance(player->data.location))
                              : ""));
            for (auto* candidate : { nearest, nearby, sanctuary }) {
                if (candidate && workshopExtra(*candidate)) {
                    return candidate;
                }
            }
            return nearest ? nearest : nearby ? nearby : sanctuary;
        }

        Step powerStep(Context& ctx)
        {
            auto& state = ctx.state<PowerState>();
            const auto workshop = state.workshop ? state.workshop.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* extra = workshop ? workshopExtra(*workshop) : nullptr;
            if (state.outcome) {
                return finishPower(ctx, state, extra);
            }
            switch (state.phase) {
            case 0: {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* found = findWorkshop(ctx, state.moved ? "after the move" : "at the start");
                // FindNearestValidWorkshop takes only a workbench whose buildable area holds the player, which
                // SanctuaryExt's coc point is outside of: go to the workshop found another way, and search again there
                if (!state.moved && found && !RE::Workshop::FindNearestValidWorkshop(*player)) {
                    ctx.note("moved", std::format("the player moved to the workshop {} and back after", formText(found)));
                    state.movedFrom = player->data.location;
                    RE::Console::ExecuteCommand(std::format("player.moveto {:08X}", found->GetFormID()).c_str());
                    state.moved = true;
                    state.phase = 3;
                    state.since = ctx.frame();
                    return Step::next();
                }
                if (found && !workshopExtra(*found) && !state.started) {
                    // a workbench gets its Workshop::ExtraData only from StartWorkshop (VR 0x21A02F, OG 171771), a save
                    // or AddStoredItem: a settlement never entered this session has none. Workshop mode in and out makes it.
                    ctx.note("workshop data", std::format("{} had no Workshop::ExtraData: made by entering workshop mode", formText(found)));
                    state.workshop = RE::ObjectRefHandle(found);
                    RE::Workshop::StartWorkshop(found);
                    state.started = true;
                    state.phase = 4;
                    state.since = ctx.frame();
                    return Step::next();
                }
                state.keyword = workshopItemKeyword();
                state.pieces = findPieces();
                ctx.note("pieces",
                    std::format("generator {}, lamp {}, terminal {}, radiator {}, wire {}, wireless receiver {}",
                        formText(state.pieces.generator),
                        formText(state.pieces.lamp),
                        formText(state.pieces.terminal),
                        formText(state.pieces.radiator),
                        formText(state.pieces.wire),
                        formText(state.pieces.receiver)));
                ctx.note("workshop found",
                    std::format("used {}, its Workshop::ExtraData {}, WorkshopItemKeyword {}",
                        found ? formText(found) : "none",
                        found && workshopExtra(*found) ? "found" : "none",
                        state.keyword ? "found" : "none"));
                if (!found || !workshopExtra(*found) || !state.keyword) {
                    state.outcome = Step::fail("no workshop with Workshop::ExtraData near the player, or no WorkshopItemKeyword: run it in a settlement (coc SanctuaryExt)");
                    return Step::next();
                }
                if (!state.pieces.generator || !state.pieces.lamp || !state.pieces.wire) {
                    state.outcome = Step::fail("no generator, lamp or wire base among the workshop recipes");
                    return Step::next();
                }
                state.workshop = RE::ObjectRefHandle(found);
                ctx.note("workshop", formText(found));
                const auto put = [&](const Part a_part, RE::TESBoundObject* a_object, const RE::NiPoint3& a_at) {
                    if (!a_object) {
                        return;
                    }
                    if (const auto reference = state.owned.place(ctx, *a_object, a_at)) {
                        reference->SetLinkedRef(found, state.keyword);
                        state.parts[a_part] = RE::ObjectRefHandle(reference.get());
                    }
                };
                put(kGenerator, state.pieces.generator, ahead(300.0F, 0.0F));
                put(kLamp, state.pieces.lamp, ahead(300.0F, 250.0F));
                put(kTerminal, state.pieces.terminal, ahead(300.0F, 500.0F));
                put(kWire1, state.pieces.wire, ahead(300.0F, 0.0F));
                if (state.pieces.terminal) {
                    put(kWire2, state.pieces.wire, ahead(300.0F, 250.0F));
                }
                if (state.pieces.receiver) {
                    put(kRadiator, state.pieces.radiator, ahead(300.0F, -600.0F));
                    put(kNear1, state.pieces.receiver, ahead(380.0F, -600.0F));
                }
                if (!part(state, kGenerator) || !part(state, kLamp) || !part(state, kWire1)) {
                    state.outcome = Step::fail("the generator, lamp or wire wasn't placed");
                    return Step::next();
                }
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1: {
                // the wire's spline has no 3D before UpdateSpline shapes it: wait for the others
                const bool ready = std::ranges::all_of(std::array{ kGenerator, kLamp, kTerminal, kRadiator, kNear1 }, [&](const Part a_part) {
                    const auto reference = part(state, a_part);
                    return !state.parts[a_part] || (reference && reference->Get3D());
                });
                if (!ready) {
                    if (ctx.frame() - state.since < 300) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("the probe's workshop items' 3D never loaded");
                    return Step::next();
                }
                if (!extra) {
                    state.outcome = Step::fail("the workshop's ExtraData is gone");
                    return Step::next();
                }
                auto generator = part(state, kGenerator);
                auto lamp = part(state, kLamp);
                auto terminal = part(state, kTerminal);
                auto radiator = part(state, kRadiator);
                auto near1 = part(state, kNear1);

                // AddItem on a radiator connects it to each receiver its physics query finds in range
                // (GatherPotentialConnectionsAroundRadiator, OG 668080, VR 0x210F20, 1.11.240 2195084: getClosestPoints with a
                // capsule of PowerRadiation's radius at the radiator, each hit body's reference kept when ItemIsPowerReceiver
                // holds). The query sees a body only once the physics world has it, which can be frames after Get3D: wait,
                // and try again a few times
                if (radiator && near1 && !state.radiatorDone) {
                    if (!state.loadedAt) {
                        state.loadedAt = ctx.frame();
                        state.near1Receives = itemIsPowerReceiver(*near1);
                        return Step::next();
                    }
                    if (ctx.frame() - state.loadedAt < kPhysicsSettle + state.radiatorTries * kRadiatorRetry) {
                        return Step::next();
                    }
                    extra->AddItem(*radiator);
                    ++state.radiatorTries;
                    state.physicsSeen = connected(*extra, radiator->GetFormID(), near1->GetFormID());
                    if (!state.physicsSeen && state.radiatorTries < kRadiatorTries) {
                        return Step::next();
                    }
                    state.radiatorDone = true;
                    if (!state.physicsSeen && state.near1Receives) {
                        // AddItem's receiver branch, without physics: the receiver's UpdateWirelessConnection (OG 811213, VR
                        // 0x2073A0, 1.11.240 2195004) takes a radiator outside the grids from the current workshop's linked
                        // items by IsWithinRadiatorRange (the distance against PowerRadiation plus the receiver's bound)
                        const bool before = !neighbours(*extra, near1->GetFormID()).empty();
                        asCurrentWorkshop(*workshop, [&] {
                            extra->AddItem(*near1);
                        });
                        state.receiverReached = !before && !neighbours(*extra, near1->GetFormID()).empty();
                    }
                }
                const auto lampId = lamp->GetFormID();
                const bool lampBefore = inGrid(*extra, lampId);

                const auto wire1 = attachWire(*extra, *part(state, kWire1), *generator, *lamp);
                std::optional<WireResult> wire2;
                std::vector<std::pair<std::string, std::uint32_t>> lampLinksBefore;
                std::vector<std::pair<std::string, std::uint32_t>> terminalLinksBefore;
                if (terminal && part(state, kWire2)) {
                    wire2 = attachWire(*extra, *part(state, kWire2), *lamp, *terminal);
                    lampLinksBefore = linksOf(*lamp);
                    terminalLinksBefore = linksOf(*terminal);
                    RE::TerminalUtils::EstablishTerminalLinks(*part(state, kWire2));
                }
                RE::TerminalUtils::EstablishTerminalLinks(*part(state, kWire1));

                // a second receiver placed in the radiator's range after it was added: the radiator's own moving update
                // connects it (a receiver's own search takes a radiator in a grid only when the grid powers it)
                if (radiator) {
                    if (const auto near2 = state.owned.place(ctx, *state.pieces.receiver, ahead(300.0F, -680.0F))) {
                        near2->SetLinkedRef(workshop.get(), state.keyword);
                        state.parts[kNear2] = RE::ObjectRefHandle(near2.get());
                    }
                }
                ctx.note("radiator",
                    radiator && near1 ? std::format("ItemIsPowerReceiver on the receiver {}; AddItem on the radiator connected it: {} ({} tries, the last {} frames after "
                                                    "the 3D){}",
                                            state.near1Receives,
                                            state.physicsSeen,
                                            state.radiatorTries,
                                            ctx.frame() - state.loadedAt,
                                            state.physicsSeen ? std::string()
                                                              : std::format("; AddItem on the receiver as the current workshop connected it: {} (neighbours {})",
                                                                    state.receiverReached,
                                                                    neighboursText(*extra, near1->GetFormID())))
                                      : "no radiator or no wireless receiver base");
                ctx.note("lamp in a grid before", std::format("{}", lampBefore));
                ctx.note("generator neighbours", neighboursText(*extra, generator->GetFormID()));
                ctx.note("lamp neighbours", neighboursText(*extra, lampId));

                std::vector<std::optional<std::string>> checks;
                checks.push_back(wire1.spline ? std::nullopt : std::optional<std::string>("UpdateSpline answered false for the generator-lamp wire"));
                auto* params = part(state, kWire1)->extraList ? part(state, kWire1)->extraList->GetByType<RE::ExtraBendableSplineParams>() : nullptr;
                checks.push_back(params ? std::nullopt : std::optional<std::string>("the wire has no ExtraBendableSplineParams after UpdateSpline"));
                checks.push_back(connected(*extra, generator->GetFormID(), lampId)
                                     ? std::nullopt
                                     : std::optional<std::string>("the workshop's grids don't connect the generator and the lamp after AddConnection"));
                if (radiator && near1) {
                    checks.push_back(
                        state.near1Receives || state.physicsSeen
                            ? std::nullopt
                            : std::optional<std::string>("the wireless receiver base isn't a power receiver by the engine's ItemIsPowerReceiver: the probe's pick is wrong"));
                    checks.push_back(state.physicsSeen || state.receiverReached
                                         ? std::nullopt
                                         : std::optional<std::string>("AddItem connected the receiver in the radiator's range by neither branch: the radiator's physics "
                                                                      "query, the receiver's search as the current workshop"));
                }
                if (wire2) {
                    const auto lampLinks = linksOf(*lamp);
                    const auto terminalLinks = linksOf(*terminal);
                    const auto terminalId = terminal->GetFormID();
                    const auto linked = std::ranges::any_of(lampLinks, [&](const auto& a_link) {
                        return a_link.second == terminalId && std::ranges::find(lampLinksBefore, a_link) == lampLinksBefore.end();
                    }) || std::ranges::any_of(terminalLinks, [&](const auto& a_link) {
                        return a_link.second == lampId && std::ranges::find(terminalLinksBefore, a_link) == terminalLinksBefore.end();
                    });
                    std::string text;
                    for (const auto& [keyword, target] : lampLinks) {
                        text += std::format("{}->{:08X} ", keyword, target);
                    }
                    ctx.note("lamp's links", text.empty() ? "none" : text);
                    ctx.note("lamp has a LinkTerminal keyword", std::format("{}", hasTerminalLinkKeyword(*state.pieces.lamp)));
                    checks.push_back(linked || !hasTerminalLinkKeyword(*state.pieces.lamp)
                                         ? std::nullopt
                                         : std::optional<std::string>("EstablishTerminalLinks didn't link the wired lamp and terminal"));
                } else {
                    ctx.note("TerminalUtils::EstablishTerminalLinks", "no terminal base: called on the wire only");
                }
                {
                    RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
                    const bool near = RE::Workshop::UpdateAttachedSplines(context, generator.get());
                    auto* root = generator->Get3D();
                    const float x = generator->data.location.x;
                    generator->data.location.x = x + 20000.0F;
                    if (root) {
                        root->world.translate.x += 20000.0F;
                    }
                    const bool far = RE::Workshop::UpdateAttachedSplines(context, generator.get());
                    generator->data.location.x = x;
                    if (root) {
                        root->world.translate.x -= 20000.0F;
                    }
                    const bool back = RE::Workshop::UpdateAttachedSplines(context, generator.get());
                    ctx.note("attached splines", std::format("{} where it is, {} 20000 units off, {} put back", near, far, back));
                    // a mod that lifts the length limit (Place in Red) leaves every wire in reach
                    const bool limited = RE::HookSites::WorkshopSplineLengthTest.Verify();
                    ctx.note("a wire's length limit", limited ? "the game's" : "patched out by a mod");
                    checks.push_back(
                        near && far != limited && back ? std::nullopt : std::optional<std::string>("UpdateAttachedSplines doesn't tell a wire in reach from one too long"));
                }
                // asked for the generator (or the lamp), which has no WorkshopSnapTransmitsPower
                checks.push_back(checkSnapped(ctx, { generator.get(), radiator.get(), terminal.get(), lamp.get() }, { generator.get(), lamp.get() }));
                if (const auto why = firstOf(checks)) {
                    state.outcome = Step::fail(*why);
                    return Step::next();
                }
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                const auto near2 = part(state, kNear2);
                const auto radiator = part(state, kRadiator);
                if (!radiator || !near2) {
                    state.outcome = Step::pass(radiator ? "the second receiver wasn't placed: UpdateMovingWirelessItem judged on the wire's ends only"
                                                        : "wire, grid and terminal links as the engine reads them; no radiator or wireless receiver base for the wireless part");
                    return Step::next();
                }
                if (!near2->Get3D()) {
                    if (ctx.frame() - state.since < 300) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("the second receiver's 3D never loaded");
                    return Step::next();
                }
                if (!extra) {
                    state.outcome = Step::fail("the workshop's ExtraData is gone");
                    return Step::next();
                }
                const auto radiatorId = radiator->GetFormID();
                const auto near2Id = near2->GetFormID();
                if (!state.near2LoadedAt) {
                    state.near2LoadedAt = ctx.frame();
                    state.near2Before = !neighbours(*extra, near2Id).empty();
                    return Step::next();
                }
                if (ctx.frame() - state.near2LoadedAt < kPhysicsSettle + state.near2Tries * kRadiatorRetry) {
                    return Step::next();
                }
                if (state.physicsSeen) {
                    // the radiator is in a grid (with receiver 1): its moving update keeps the receivers still in range
                    // and connects the new ones the same physics query finds (UpdateMovingWirelessItem's radiator branch)
                    RE::PowerUtils::UpdateMovingWirelessItem(*radiator, *extra);
                    ++state.near2Tries;
                    const bool after = connected(*extra, radiatorId, near2Id);
                    if (!after && state.near2Tries < kRadiatorTries) {
                        return Step::next();
                    }
                    ctx.note("UpdateMovingWirelessItem",
                        std::format("on the radiator, a receiver placed in its range after: connected before {}, after {} ({} tries)", state.near2Before, after, state.near2Tries));
                    state.outcome =
                        !state.near2Before && after
                            ? Step::pass("wire, grid, terminal links and the radiator's wireless connections (AddItem, UpdateMovingWirelessItem) as the engine reads them")
                            : Step::fail("UpdateMovingWirelessItem on the radiator didn't connect a receiver placed in its range (or it was before)");
                    return Step::next();
                }
                // the physics query saw no receiver: the receiver's own branch, which takes a radiator in a grid only when
                // the grid powers it (FindRadiatorToPowerItem reads its currentlyPowered) and one outside the grids from the
                // current workshop's items: the radiator leaves the grids first (ExtraData::RemoveItem)
                removeFromGrids(*extra, *radiator);
                const bool ungridded = !inGrid(*extra, radiatorId);
                asCurrentWorkshop(*workshop, [&] {
                    RE::PowerUtils::UpdateMovingWirelessItem(*near2, *extra);
                });
                const bool after = !neighbours(*extra, near2Id).empty();
                ctx.note("UpdateMovingWirelessItem",
                    std::format("on a receiver in the radiator's range, the radiator out of the grids {}, as the current workshop: connected before {}, after {} "
                                "(neighbours {}, the radiator {:08X})",
                        ungridded,
                        state.near2Before,
                        after,
                        neighboursText(*extra, near2Id),
                        radiatorId));
                state.outcome = !state.near2Before && after
                                    ? Step::pass(
                                          "wire, grid, terminal links and the receivers' wireless connections by their own search (AddItem, UpdateMovingWirelessItem); "
                                          "the radiator's physics query saw no receiver")
                                    : Step::fail("UpdateMovingWirelessItem on a receiver in an ungridded radiator's range didn't connect it (or it was before)");
                return Step::next();
            }
            case 3:
                // after the move: the cells around the workshop load before the search runs again
                if (ctx.frame() - state.since < 180) {
                    return Step::next();
                }
                state.phase = 0;
                return Step::next();
            case 4: {
                // in workshop mode (its first time raises a tutorial box, answered): then out again
                answerMessageBox();
                const bool open = RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>();
                if (!open || ctx.frame() - state.since < 30) {
                    if (ctx.frame() - state.since < 500) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("StartWorkshop opened no WorkshopMenu to make the workshop's data");
                    return Step::next();
                }
                RE::Workshop::RequestExitWorkshop(false);
                state.phase = 5;
                state.since = ctx.frame();
                return Step::next();
            }
            case 5: {
                answerMessageBox();
                if (RE::UI::GetSingleton()->GetMenuOpen<RE::WorkshopMenu>()) {
                    if ((ctx.frame() - state.since) % 60 == 59) {
                        RE::Workshop::RequestExitWorkshop(false);
                    }
                    if (ctx.frame() - state.since < 600) {
                        state.lastOpen = ctx.frame();
                        return Step::next();
                    }
                    state.outcome = Step::fail("WorkshopMenu didn't close after the workshop's data was made");
                    return Step::next();
                }
                if (ctx.frame() - state.lastOpen < 60) {
                    return Step::next();
                }
                state.phase = 0;
                return Step::next();
            }
            default:
                return Step::fail("no such phase");
            }
        }

        // ---------------------------------------------------------------------------------------------- ui-ws-mode

        struct ModeState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Owned owned;
            RE::ObjectRefHandle workshop;
            RE::ObjectRefHandle item;
            RE::TESBoundObject* itemBase = nullptr;
            RE::BGSKeyword* keyword = nullptr;
            bool godBefore = false;
            std::optional<std::uint16_t> rowBefore;
            RE::ObjectRefHandle ghost;
            std::vector<re::Watch*> watches;
            std::shared_ptr<Listener<RE::Workshop::BuildableAreaEvent>> area;
            std::shared_ptr<Listener<RE::Workshop::PlacementStatusEvent>> status;
            std::shared_ptr<Listener<RE::Workshop::ItemGrabbedEvent>> grabbed;
            std::shared_ptr<Listener<RE::Workshop::ItemMovedEvent>> moved;
            std::vector<std::optional<std::string>> checks;
            std::optional<Step> outcome;
            std::uint32_t boxesHidden = 0;
            std::uint32_t boxSeen = 0;
            bool destroyed = false;
        };

        /**
         * Workshop::Update's placement status (OG 140777, NG 2689853, AE 4797145, VR 0x59414F1) and the one it last sent
         * (OG 365920, NG 2689854, AE 4797146, VR 0x59414F2, read off the update's send, VR 0x202448): PlacementStatusEvent
         * goes out only when the two differ, so an item whose status is the last one sent raises none.
         */
        std::uint8_t& placementStatus(const bool a_lastSent)
        {
            static const REL::Relocation<std::uint8_t*> current{ REL::VariantID(140777, 2689853, 0x59414F1, 4797145) };
            static const REL::Relocation<std::uint8_t*> sent{ REL::VariantID(365920, 2689854, 0x59414F2, 4797146) };
            return *(a_lastSent ? sent : current).get();
        }

        // a status no reason has: the next update sends whatever it computes
        constexpr std::uint8_t NO_STATUS = 0xFF;

        /**
         * The held item's distance (OG 1302358, NG 2689966, AE 4797254, VR 0x5941D24) and sideways offset (OG 401486,
         * NG 2689965, AE 4797253, VR 0x5941D20) that UpdateItemHoldDistance / UpdateItemPanDistance step by a setting
         * times the amount (negated when the bool is false), then put back when the item's update refuses the place.
         */
        float& itemHoldGlobal(const bool a_pan)
        {
            static const REL::Relocation<float*> hold{ REL::VariantID(1302358, 2689966, 0x5941D24, 4797254) };
            static const REL::Relocation<float*> pan{ REL::VariantID(401486, 2689965, 0x5941D20, 4797253) };
            return *(a_pan ? pan : hold).get();
        }

        /**
         * The engine's calls of UpdateItemHoldDistance / UpdateItemPanDistance(ContextData&, bool, float): WorkshopMenu's
         * input functions (og 119865, 881196, 853760; 1.10.984 / 1.11.240 2224981..2224983; VR four hold calls and one pan
         * call, read off the exes). The float comes in xmm2, so the hooks take re::WatchShape::ThisIntFloat.
         */
        re::WatchSpec watchItemHold(const bool a_pan)
        {
            static const std::array<std::vector<std::uintptr_t>, 4> HOLD{
                { { 0xbeff99, 0xbf16f0, 0xbf193a }, { 0xaba110, 0xabbdfd, 0xabc03a }, { 0xb2c230, 0xb2df1d, 0xb2e15a }, { 0xbffd4f, 0xc016d3, 0xc0177a, 0xc018a5 } }
            };
            static const std::array<std::vector<std::uintptr_t>, 4> PAN{ { { 0xbf170b, 0xbf1910 }, { 0xabbe18, 0xabc010 }, { 0xb2df38, 0xb2e130 }, { 0xc01750 } } };
            static const REL::Relocation<std::uintptr_t> hold{ REL::RelocationID(604282, 2195139) };
            static const REL::Relocation<std::uintptr_t> pan{ REL::RelocationID(949689, 2195140) };
            return { .binding = a_pan ? "Workshop::UpdateItemPanDistance (every call)" : "Workshop::UpdateItemHoldDistance (every call)",
                .function = (a_pan ? pan : hold).address(),
                .shape = re::WatchShape::ThisIntFloat,
                .sites = d_sites::absolute(a_pan ? PAN : HOLD) };
        }

        /**
         * Steps one of the two globals through the binding: +1, +2, then -3 (a_away / a_positive true, true, false). The
         * second step must be twice the first and the third bring it back, which a float not passed in xmm2 or a bool not
         * in dl can't do. The global is put back after. Nothing to judge when the item's update refused every step.
         */
        std::optional<std::string> judgeItemStep(Context& a_ctx, const RE::Workshop::ContextData& a_context, const bool a_pan, const std::string_view a_when = "")
        {
            const auto name = std::string(a_pan ? "UpdateItemPanDistance" : "UpdateItemHoldDistance") + std::string(a_when);
            auto call = [&](const bool a_sign, const float a_amount) {
                if (a_pan) {
                    RE::Workshop::UpdateItemPanDistance(a_context, a_sign, a_amount);
                } else {
                    RE::Workshop::UpdateItemHoldDistance(a_context, a_sign, a_amount);
                }
                return itemHoldGlobal(a_pan);
            };
            auto& global = itemHoldGlobal(a_pan);
            const float v0 = global;
            const float v1 = call(true, 1.0F);
            const float v2 = call(true, 2.0F);
            const float v3 = call(false, 3.0F);
            global = v0;
            a_ctx.note(name, std::format("{:.3f} -> +1 {:.3f} -> +2 {:.3f} -> -3 {:.3f} (put back)", v0, v1, v2, v3));
            const float d1 = v1 - v0;
            const float d2 = v2 - v1;
            const float d3 = v3 - v2;
            const auto near = [](const float a_a, const float a_b) {
                return std::abs(a_a - a_b) <= 0.01F * std::max(1.0F, std::abs(a_b));
            };
            if (common::fEqual(d1, 0.0F) && common::fEqual(d2, 0.0F) && common::fEqual(d3, 0.0F)) {
                a_ctx.note(name + " judged", "no: the item's update refused every step (the global was put back each time)");
                return std::nullopt;
            }
            if (d1 > 0.0F && near(d2, 2.0F * d1) && near(d3, -3.0F * d1)) {
                a_ctx.note(name + " judged", "yes: +1 +2 -3 in proportion");
                return std::nullopt;
            }
            // the hold distance is clamped: a step that reached a bound is shorter, never of the other sign
            if (!a_pan && d1 >= 0.0F && d2 >= 0.0F && d3 <= 0.0F && (d1 > 0.0F || d2 > 0.0F)) {
                a_ctx.note(name + " judged", "signs only: a step reached the clamp");
                return std::nullopt;
            }
            return std::format("{}: steps {:+.3f} {:+.3f} {:+.3f} don't follow the amounts +1 +2 -3", name, d1, d2, d3);
        }

        std::vector<re::WatchSpec> modeSpecs()
        {
            return { watchCheckAndSet(), watchUpdateButtonText(), watchToggleEditMode(), watchInitializePlacement(), watchSetSelectedEditItem() };
        }

        RE::ObjectRefHandle placementItem()
        {
            return *RE::Workshop::PlacementItem;
        }

        RE::Scaleform::Ptr<RE::WorkshopMenu> workshopMenu()
        {
            const auto ui = RE::UI::GetSingleton();
            return ui->GetMenuOpen<RE::WorkshopMenu>() ? ui->GetMenu<RE::WorkshopMenu>() : nullptr;
        }

        /**
         * Whether the game's own sinks of a_source include the open WorkshopMenu as a BSTEventSink of a_event (its
         * constructor registers it, VR 0xBFD8F0 calls both sources' Register functions): a sink pointer inside the menu
         * whose RTTI names the sink of that event.
         */
        std::optional<std::string> menuSinks(Context& a_ctx, const void* a_source, const std::string_view a_event, const RE::WorkshopMenu& a_menu)
        {
            if (!a_source) {
                return std::format("{}: no source", a_event);
            }
            const auto low = reinterpret_cast<std::uintptr_t>(&a_menu);
            const auto expected = std::format("?$BSTEventSink@U{}@Workshop@@@@", a_event);
            const auto sinks = sinksOf(a_source);
            bool menuSink = false;
            std::string seen;
            for (const auto* sink : sinks) {
                const auto at = reinterpret_cast<std::uintptr_t>(sink);
                const auto names = baseNames(sink);
                const bool fits = std::ranges::any_of(names, [&](const std::string& a_name) {
                    return a_name.contains(expected);
                });
                if (!names.empty() && !fits) {
                    return std::format("{}: a game sink is {}, no BSTEventSink of the event", a_event, names.front());
                }
                menuSink = menuSink || (fits && at >= low && at < low + sizeof(RE::WorkshopMenu));
                seen += std::format("{} ", names.empty() ? "?" : names.front());
            }
            a_ctx.note(std::format("{} sinks", a_event), seen.empty() ? "none" : seen);
            return menuSink ? std::nullopt : std::optional<std::string>(std::format("{}: the open WorkshopMenu isn't among the source's sinks", a_event));
        }

        /**
         * The row of the menu tree's first node with a recipe along the selected path (GetSelectedWorkshopMenuNode
         * follows the selected child row by row), with that node.
         */
        std::optional<std::pair<std::uint16_t, RE::Workshop::WorkshopMenuNode*>> leafRow()
        {
            for (std::uint16_t row = 0; row < 8; ++row) {
                std::uint32_t column = 0;
                auto* node = RE::Workshop::GetSelectedWorkshopMenuNode(row, column);
                if (!node) {
                    return std::nullopt;
                }
                if (node->recipe) {
                    return std::make_pair(row, node);
                }
            }
            return std::nullopt;
        }

        /**
         * ShouldShowTagForSearch for the selected recipe, with its first component tagged and not: a tag there is found first, and
         * without tags the answer is whether the workshop is short of a component, as an empty one is.
         */
        std::optional<std::string> checkTagForSearch(Context& a_ctx, RE::WorkshopMenu& a_menu, const RE::BGSConstructibleObject& a_recipe, RE::TESObjectREFR* a_workshop)
        {
            using enum RE::WorkshopMenu::TAG_FOR_SEARCH_RESULT;
            auto* manager = RE::FavoritesManager::GetSingleton();
            const auto* items = a_recipe.requiredItems;
            auto* first = items && !items->empty() && (*items)[0].first ? (*items)[0].first->As<RE::TESBoundObject>() : nullptr;
            if (!first) {
                a_ctx.note("tag for search", "the recipe needs nothing");
                return a_menu.ShouldShowTagForSearch() == kNone ? std::nullopt : std::optional<std::string>("ShouldShowTagForSearch answers for a recipe without components");
            }
            std::vector<RE::TESBoundObject*> untagged;
            for (const auto& [form, count] : *items) {
                auto* component = form ? form->As<RE::TESBoundObject>() : nullptr;
                if (component && manager->IsComponentFavorite(component)) {
                    manager->ToggleComponentFavorite(component);
                    untagged.push_back(component);
                }
            }
            const auto without = a_menu.ShouldShowTagForSearch();
            manager->ToggleComponentFavorite(first);
            const auto with = a_menu.ShouldShowTagForSearch();
            manager->ToggleComponentFavorite(first);
            const auto again = a_menu.ShouldShowTagForSearch();
            for (auto* component : untagged) {
                manager->ToggleComponentFavorite(component);
            }
            const bool isEmpty = a_workshop && (!a_workshop->inventoryList || a_workshop->inventoryList->data.empty());
            a_ctx.note("tag for search",
                std::format("{} components: {} untagged, {} with the first tagged, {} after; the workshop is empty {}",
                    items->size(),
                    std::to_underlying(without),
                    std::to_underlying(with),
                    std::to_underlying(again),
                    isEmpty));
            const bool holds = with == kTaggedComponents && without != kTaggedComponents && again == without && (!isEmpty || without == kUntaggedComponents);
            return holds ? std::nullopt : std::optional<std::string>("ShouldShowTagForSearch doesn't follow the recipe's first component's tag");
        }

        Step finishMode(Context& a_ctx, ModeState& a_state)
        {
            if (a_state.rowBefore) {
                *RE::Workshop::CurrentRow = *a_state.rowBefore;
                a_state.rowBefore.reset();
            }
            const auto ui = RE::UI::GetSingleton();
            if (ui->GetMenuOpen<RE::WorkshopMenu>()) {
                if ((a_ctx.frame() - a_state.since) % 60 == 0) {
                    hideMessageBox();
                    RE::Workshop::RequestExitWorkshop(false);
                }
                if (a_ctx.frame() - a_state.since < 600) {
                    return Step::next();
                }
                return Step::fail("WorkshopMenu didn't close; the check said: " + a_state.outcome->message);
            }
            // no box of the workshop's may outlive the probe: answered until none has shown for 60 frames
            if (answerMessageBox()) {
                a_state.boxSeen = a_ctx.frame();
            }
            if (a_ctx.frame() - a_state.boxSeen < 60 && a_ctx.frame() - a_state.since < 900) {
                return Step::next();
            }
            a_state.area.reset();
            a_state.status.reset();
            a_state.grabbed.reset();
            a_state.moved.reset();
            if (RE::PlayerCharacter::GetSingleton()->IsGodMode() != a_state.godBefore) {
                RE::Console::ExecuteCommand("tgm");
            }
            if (const auto workshop = a_state.workshop ? a_state.workshop.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                if (auto* extra = workshopExtra(*workshop); extra && a_state.item) {
                    if (const auto item = a_state.item.get()) {
                        removeFromGrids(*extra, *item);
                    }
                }
            }
            a_state.owned.destroyAll(a_ctx);
            return *a_state.outcome;
        }

        void fail(ModeState& a_state, Context& a_ctx, std::string a_why)
        {
            a_state.outcome = Step::fail(std::move(a_why));
            a_state.since = a_ctx.frame();
        }

        void advance(ModeState& a_state, Context& a_ctx, const int a_phase)
        {
            a_state.phase = a_phase;
            a_state.since = a_ctx.frame();
        }

        /**
         * The first workshop mode of a session raises a tutorial message box, which pauses the game (and with it the
         * workshop's update and Papyrus, which the later phases wait on): answered as it comes, until the repair
         * requests, whose boxes are judged.
         */
        void hideTutorialBox(Context& a_ctx, ModeState& a_state)
        {
            const auto ui = RE::UI::GetSingleton();
            if (a_state.phase < 1 || a_state.phase > 7 || !ui->GetMenuOpen<RE::MessageBoxMenu>()) {
                return;
            }
            if (a_state.boxesHidden++ == 0) {
                const auto box = ui->GetMenu<RE::MessageBoxMenu>();
                const auto* message = box ? box->GetCurrentMessage() : nullptr;
                a_ctx.note("message box answered", std::format("first in phase {}: '{}'", a_state.phase, std::string(message ? message->bodyText.c_str() : "").substr(0, 80)));
            }
            answerMessageBox();
            a_ctx.note("message boxes answered", std::to_string(a_state.boxesHidden));
        }

        Step modeStep(Context& ctx)
        {
            auto& state = ctx.state<ModeState>();
            if (state.outcome) {
                return finishMode(ctx, state);
            }
            hideTutorialBox(ctx, state);
            const auto waited = ctx.frame() - state.since;
            const auto specs = modeSpecs();
            RE::Workshop::ContextData context(RE::PlayerCharacter::GetSingleton());
            switch (state.phase) {
            case 0: {
                if (workshopMenu()) {
                    return Step::fail("WorkshopMenu is open already: leave workshop mode first");
                }
                RE::Workshop::StartWorkshopStatus status{};
                auto* workshop = RE::Workshop::FindNearbyWorkshop(status);
                state.keyword = workshopItemKeyword();
                const auto pieces = findPieces();
                state.itemBase = pieces.generator;
                if (!workshop || !state.keyword || !state.itemBase) {
                    return Step::fail("no workshop around the player (coc SanctuaryExt), no WorkshopItemKeyword or no generator base");
                }
                state.workshop = RE::ObjectRefHandle(workshop);
                const auto item = state.owned.place(ctx, *state.itemBase, ahead(250.0F, 0.0F));
                if (!item) {
                    return Step::fail("the probe's workshop item wasn't placed");
                }
                item->SetLinkedRef(workshop, state.keyword);
                state.item = RE::ObjectRefHandle(item.get());
                state.watches = installAll(ctx, specs);
                for (auto* watch : state.watches) {
                    watch->clear();
                }
                // the engine's SetSelectedEditItem gets the handle by address: keep what it points at
                keepText(*state.watches[4], [](const re::WatchCall& a_call) {
                    const auto handle = REL::guarded_read<std::uint32_t>(a_call.args[0]);
                    return handle ? std::format("{:08X}", *handle) : std::string("unreadable");
                });
                state.godBefore = RE::PlayerCharacter::GetSingleton()->IsGodMode();
                ctx.note("workshop", std::format("{}, status {}; item {}", formText(workshop), std::to_underlying(status), formText(item.get())));
                advance(state, ctx, 1);
                return Step::next();
            }
            case 1:
                if (!state.owned.loaded()) {
                    if (waited < 300) {
                        return Step::next();
                    }
                    fail(state, ctx, "the probe's workshop item's 3D never loaded");
                    return Step::next();
                }
                RE::Workshop::StartWorkshop(state.workshop.get().get());
                advance(state, ctx, 2);
                return Step::next();
            case 2: {
                hideMessageBox();
                const auto menu = workshopMenu();
                if (!menu || waited < 60) {
                    if (waited < 500) {
                        return Step::next();
                    }
                    fail(state, ctx, "WorkshopMenu didn't open");
                    return Step::next();
                }
                // the sources, by the game's own sinks: the open WorkshopMenu is one of each
                state.checks.push_back(menuSinks(ctx, RE::Workshop::BuildableAreaEvent::GetEventSource(), "BuildableAreaEvent", *menu));
                state.checks.push_back(menuSinks(ctx, RE::Workshop::PlacementStatusEvent::GetEventSource(), "PlacementStatusEvent", *menu));
                // the menu's construction calls both (VR 0xBFD8F0), UpdateButtonText on the menu
                state.checks.push_back(judge(ctx, specs[0], *state.watches[0], [](const re::WatchCall&) {
                    return std::optional<std::string>{};
                }));
                state.checks.push_back(judge(ctx, specs[1], *state.watches[1], [](const re::WatchCall& a_call) -> std::optional<std::string> {
                    const auto name = className(reinterpret_cast<const void*>(a_call.args[0]));
                    return name == "WorkshopMenu" ? std::nullopt : std::optional<std::string>("called on a " + name);
                }));
                state.area = std::make_shared<Listener<RE::Workshop::BuildableAreaEvent>>(RE::Workshop::BuildableAreaEvent::GetEventSource());
                state.status = std::make_shared<Listener<RE::Workshop::PlacementStatusEvent>>(RE::Workshop::PlacementStatusEvent::GetEventSource());
                state.grabbed = std::make_shared<Listener<RE::Workshop::ItemGrabbedEvent>>(RE::Workshop::ItemGrabbedEvent::GetEventSource());
                state.moved = std::make_shared<Listener<RE::Workshop::ItemMovedEvent>>(RE::Workshop::ItemMovedEvent::GetEventSource());
                if (!RE::PlayerCharacter::GetSingleton()->IsGodMode()) {
                    // the menu builds only what its count allows: 999 in god mode
                    RE::Console::ExecuteCommand("tgm");
                }
                advance(state, ctx, 3);
                return Step::next();
            }
            case 3: {
                // the menu's own placement path: the selected node of the row set is a recipe's, so
                // CheckAndSetItemForPlacement toggles edit mode, whose CreateNewReference places its item
                const auto menu = workshopMenu();
                const auto leaf = leafRow();
                if (!menu || !leaf) {
                    fail(state, ctx, menu ? "no node with a recipe along the menu's selected path" : "WorkshopMenu closed");
                    return Step::next();
                }
                // CreateNewReference places the node's own form (OG 1042671 reads node +0x38, not the recipe's created
                // item, which can be another form: 00110029 made 00110000 on 1.11.240)
                const auto* recipe = leaf->second->recipe;
                const auto* created = recipe->GetCreatedItem();
                const RE::TESForm* expected = leaf->second->form ? leaf->second->form : created;
                state.rowBefore = *RE::Workshop::CurrentRow;
                *RE::Workshop::CurrentRow = leaf->first;
                state.checks.push_back(checkTagForSearch(ctx, *menu, *recipe, state.workshop.get().get()));
                for (const std::size_t index : { 2u, 3u }) {
                    state.watches[index]->clear();
                }
                menu->CheckAndSetItemForPlacement();
                placementStatus(true) = NO_STATUS;
                const auto ghost = placementItem().get();
                state.ghost = placementItem();
                ctx.note("menu placement",
                    std::format("row {} recipe {} makes {}, node form {}: placement item {} of {}",
                        leaf->first,
                        formText(recipe),
                        formText(created),
                        formText(leaf->second->form),
                        formText(ghost.get()),
                        formText(ghost ? ghost->GetObjectReference() : nullptr)));
                state.checks.push_back(ghost && ghost->GetObjectReference() == expected
                                           ? std::nullopt
                                           : std::optional<std::string>("CheckAndSetItemForPlacement placed no item of the selected node's form"));
                state.checks.push_back(judge(ctx, specs[2], *state.watches[2], [](const re::WatchCall&) {
                    return std::optional<std::string>{};
                }));
                // 1.10.984 and 1.11.x inline InitializePlacementReference into CreateNewReference: no call there
                state.checks.push_back(judgeSeen(ctx, specs[3], *state.watches[3], [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                    return a_call.args[1] == reinterpret_cast<std::uint64_t>(expected) ? std::nullopt : std::optional<std::string>("asked for another object than the node's");
                }));
                menu->UpdateButtonText();
                *RE::Workshop::CurrentRow = *state.rowBefore;
                state.rowBefore.reset();
                advance(state, ctx, 4);
                return Step::next();
            }
            case 4: {
                // the per-frame workshop update judges the floating item: PlacementStatusEvent to the probe's sink
                const auto events = state.status->events();
                if (events.empty() && waited < 120) {
                    return Step::next();
                }
                ctx.note("PlacementStatusEvent",
                    std::format("{} events, last {}; the update's status {}, last sent {} (the probe set {:#x}: unchanged means the update didn't reach its send)",
                        events.size(),
                        events.empty() ? -1 : static_cast<int>(events.back().value),
                        placementStatus(false),
                        placementStatus(true),
                        NO_STATUS));
                ctx.note("BuildableAreaEvent", std::format("{} events", state.area->events().size()));
                state.checks.push_back(!events.empty() && std::to_underlying(events.back().value) < std::to_underlying(RE::Workshop::PlacementStatusValue::kReasonCount)
                                           ? std::nullopt
                                           : std::optional<std::string>("no PlacementStatusEvent (or one out of range) while the menu's item floated"));
                // ToggleEditMode back: DestroyCurrentItem deletes the never-placed item, the placement item is cleared
                const auto ghost = state.ghost.get();
                RE::Workshop::ToggleEditMode(context);
                const auto after = state.ghost.get();
                ctx.note("ToggleEditMode",
                    std::format("item {} -> {}, placement item {}",
                        formText(ghost.get()),
                        after && !after->IsDeleted() ? "kept" : "deleted",
                        formText(placementItem().get().get())));
                state.checks.push_back(ghost && (!after || after->IsDeleted()) && !placementItem()
                                           ? std::nullopt
                                           : std::optional<std::string>("ToggleEditMode didn't destroy the menu's floating item"));
                advance(state, ctx, 5);
                return Step::next();
            }
            case 5: {
                // the probe's own new placement, then its own existing item selected: the placement item follows
                RE::Workshop::InitializePlacementReference(context, *state.itemBase);
                const auto made = placementItem().get();
                if (made) {
                    state.owned.adopt(ctx, *made);
                }
                state.checks.push_back(made && made->GetObjectReference() == state.itemBase && made.get() != state.item.get().get()
                                           ? std::nullopt
                                           : std::optional<std::string>("InitializePlacementReference made no new reference of the object it was given"));
                // SetSelectedEditItem reads the handle at the address it gets (every runtime: [rcx]); CL must pass it so
                if constexpr (!std::is_same_v<decltype(&RE::Workshop::SetSelectedEditItem), void (*)(const RE::ObjectRefHandle&)>) {
                    fail(state, ctx, "CL's SetSelectedEditItem still takes the handle by value (the engine reads it through rcx): apply edits_ui first");
                    return Step::next();
                } else {
                    RE::Workshop::SetSelectedEditItem(state.item);
                    state.checks.push_back(
                        placementItem() == state.item ? std::nullopt : std::optional<std::string>("SetSelectedEditItem didn't make the item the placement item"));
                    // grab it: UpdateActiveEdit toggles the active edit (VR 0x21B4F4) and sends ItemGrabbedEvent (0x21BD2D)
                    RE::Workshop::UpdateActiveEdit(context, false);
                    ctx.note("grabbed", std::format("HasActiveEditItem {}", hasActiveEditItem()));
                    state.checks.push_back(hasActiveEditItem() ? std::nullopt : std::optional<std::string>("UpdateActiveEdit on the selected item left no active edit"));
                    advance(state, ctx, 6);
                    return Step::next();
                }
            }
            case 6: {
                if (waited < 20) {
                    return Step::next();
                }
                const auto item = state.item.get();
                const auto grabbed = state.grabbed->events();
                const bool sawGrab = std::ranges::any_of(grabbed, [&](const RE::Workshop::ItemGrabbedEvent& a_event) {
                    return a_event.item.get() == item.get() && a_event.workshop && a_event.workshop.get() != item.get();
                });
                ctx.note("ItemGrabbedEvent", std::format("{} events, the item's {}", grabbed.size(), sawGrab));
                state.checks.push_back(sawGrab ? std::nullopt : std::optional<std::string>("no ItemGrabbedEvent for the item UpdateActiveEdit grabbed"));
                // while the item is held: the hold and pan steps by their globals, and the engine's own calls (input only)
                for (const bool pan : { false, true }) {
                    auto& watch = re::installWatch(watchItemHold(pan));
                    ctx.note(pan ? "pan watch" : "hold watch", watch.written() ? std::format("{} engine calls so far", watch.calls()) : watch.failure());
                    for (const auto& seen : watch.recent()) {
                        if (seen.args[1] > 1 || !std::isfinite(seen.floats[0])) {
                            state.checks.push_back(
                                std::format("an engine call reached the {} watch with bool {} and amount {}", pan ? "pan" : "hold", seen.args[1], seen.floats[0]));
                        }
                    }
                    state.checks.push_back(judgeItemStep(ctx, context, pan));
                }
                ctx.note("free move position, held", std::format("{}", RE::Workshop::CheckFreeMovePosition(context)));
                // and drop it where the update moved it: UpdateActiveEdit again, ItemMovedEvent (0x21C595) when it is placed
                RE::Workshop::UpdateActiveEdit(context, false);
                advance(state, ctx, 7);
                return Step::next();
            }
            case 7: {
                if (waited < 20) {
                    return Step::next();
                }
                const auto item = state.item.get();
                const auto moved = state.moved->events();
                const bool sawMove = std::ranges::any_of(moved, [&](const RE::Workshop::ItemMovedEvent& a_event) {
                    return a_event.movedItem.get() == item.get();
                });
                ctx.note("released", std::format("HasActiveEditItem {}, ItemMovedEvent for the item {}", hasActiveEditItem(), sawMove));
                // with no item moving, CheckFreeMovePosition lets every step stand: the hold and pan steps judged again
                if (!hasActiveEditItem()) {
                    if (!placementItem()) {
                        state.checks.push_back(
                            RE::Workshop::CheckFreeMovePosition(context) ? std::nullopt : std::optional<std::string>("CheckFreeMovePosition refuses with nothing held"));
                    }
                    for (const bool pan : { false, true }) {
                        ctx.note(pan ? "pan, released" : "hold, released", "steps below");
                        state.checks.push_back(judgeItemStep(ctx, context, pan, " (released)"));
                    }
                }
                // a drop the placement check refuses keeps the edit active: then the grab alone is judged
                state.checks.push_back(
                    sawMove || hasActiveEditItem() ? std::nullopt : std::optional<std::string>("the second UpdateActiveEdit ended the edit without moving the item"));
                // RequestRepairItem on the undamaged item: no message
                hideMessageBox();
                if constexpr (std::is_same_v<decltype(&RE::Workshop::SetSelectedEditItem), void (*)(const RE::ObjectRefHandle&)>) {
                    RE::Workshop::SetSelectedEditItem(state.item);
                }
                state.checks.push_back(RE::Workshop::RequestRepairItem(context) ? std::optional<std::string>("RequestRepairItem is true for an undamaged item") : std::nullopt);
                advance(state, ctx, 8);
                return Step::next();
            }
            case 8: {
                if (waited < 30) {
                    return Step::next();
                }
                const auto ui = RE::UI::GetSingleton();
                const bool box = ui->GetMenuOpen<RE::MessageBoxMenu>();
                const auto boxMenu = box ? ui->GetMenu<RE::MessageBoxMenu>() : nullptr;
                const auto* shown = boxMenu ? boxMenu->GetCurrentMessage() : nullptr;
                ctx.note("RequestRepairItem, undamaged", box ? std::format("a message box: '{}'", shown ? shown->bodyText.c_str() : "") : "no message box");
                state.checks.push_back(box ? std::optional<std::string>("RequestRepairItem asked to repair an undamaged item") : std::nullopt);
                hideMessageBox();
                // destroyed by Papyrus' DamageObject: ItemNeedsRepair (VR 0x20B040, OG 773277) holds for a destroyed item
                // (form flag 0x800000, or IsDead) that has a repair cost
                RE::Console::ExecuteCommand(std::format(R"({:08X}.cf "ObjectReference.DamageObject" 100000)", state.item.get()->GetFormID()).c_str());
                advance(state, ctx, 9);
                return Step::next();
            }
            case 9: {
                // Papyrus' DamageObject runs as a delayed functor (DamageObjectFunctor): wait for the destroyed flag
                const auto destroyedItem = state.item.get();
                state.destroyed = destroyedItem && (destroyedItem->GetFormFlags() & 0x800000) != 0;
                if (!state.destroyed && waited < 300) {
                    return Step::next();
                }
                ctx.note("after DamageObject", std::format("destroyed flag (0x800000) {} after {} frames", state.destroyed, waited));
                hideMessageBox();
                if constexpr (std::is_same_v<decltype(&RE::Workshop::SetSelectedEditItem), void (*)(const RE::ObjectRefHandle&)>) {
                    RE::Workshop::SetSelectedEditItem(state.item);
                }
                if (const bool asked = RE::Workshop::RequestRepairItem(context); state.destroyed) {
                    state.checks.push_back(asked ? std::nullopt : std::optional<std::string>("RequestRepairItem is false for the destroyed item"));
                }
                advance(state, ctx, 10);
                return Step::next();
            }
            case 10: {
                const auto ui = RE::UI::GetSingleton();
                if (!ui->GetMenuOpen<RE::MessageBoxMenu>() && waited < 60) {
                    return Step::next();
                }
                const auto box = ui->GetMenuOpen<RE::MessageBoxMenu>() ? ui->GetMenu<RE::MessageBoxMenu>() : nullptr;
                const auto* message = box ? box->GetCurrentMessage() : nullptr;
                const auto callback = message ? className(message->callback.get()) : std::string("no message");
                ctx.note("RequestRepairItem, destroyed",
                    std::format("{}: '{}', callback {}", box ? "a message box" : "no message box", message ? message->bodyText.c_str() : "", callback));
                // Yes/No with Workshop::RequestRepairCallback, or OK (no callback) when the components are short; an item
                // DamageObject didn't destroy needs no repair (ItemNeedsRepair), so that half isn't judged then
                const bool asked = message && (callback.contains("RequestRepairCallback") || !message->callback);
                if (state.destroyed) {
                    state.checks.push_back(asked ? std::nullopt : std::optional<std::string>("RequestRepairItem on the destroyed item showed no repair message"));
                } else {
                    ctx.note("RequestRepairItem, destroyed: not judged",
                        "DamageObject left the item undestroyed in 300 frames: ItemNeedsRepair has no destroyed item to answer for");
                }
                hideMessageBox();
                const auto why = firstOf(state.checks);
                state.outcome =
                    why ? Step::fail(*why) : Step::pass("WorkshopMenu's sinks, the menu's placement path, the edit functions and the repair request as the engine shows them");
                state.since = ctx.frame();
                return Step::next();
            }
            default:
                return Step::fail("no such phase");
            }
        }

        // ---------------------------------------------------------------------------------------------- ui-ws-buildabot

        // DLCRobot.esm's WorkbenchRobot and DLC01CompWorkbenchBot (small/robot-mod-menu opens RobotModMenu on them)
        constexpr RE::TESFormID ROBOT_BENCH = 0x001F16;
        constexpr RE::TESFormID WORKBENCH_BOT = 0x011079;

        struct BotState
        {
            int phase = 0;
            std::uint32_t since = 0;
            Owned owned;
            RE::ObjectRefHandle bench;
            RE::ObjectRefHandle bot;
            re::Watch* update = nullptr;
            bool enabledBefore = false;
            // the open menu's address and vtable, kept as numbers: holding the menu would keep it alive
            std::uintptr_t menu = 0;
            std::uintptr_t menuVtable = 0;
            std::uint32_t closedAt = 0;
            std::vector<std::optional<std::string>> checks;
            std::optional<Step> outcome;
        };

        Step botStep(Context& ctx)
        {
            auto& state = ctx.state<BotState>();
            const auto ui = RE::UI::GetSingleton();
            const auto waited = ctx.frame() - state.since;
            if (state.outcome) {
                if (ui->GetMenuOpen("RobotModMenu")) {
                    if (waited % 60 == 1) {
                        RE::UIMessageQueue::GetSingleton()->AddMessage("RobotModMenu", RE::UI_MESSAGE_TYPE::kHide);
                    }
                    return waited < 600 ? Step::next() : Step::fail("RobotModMenu didn't close; the check said: " + state.outcome->message);
                }
                if (state.phase == 3) {
                    // Only the menu's destructor turns the switch off again (VR 0xBBB41D: SetEnabled(false); its one
                    // other caller is the constructor), and the object can outlive the close by some frames: wait for it.
                    if (state.closedAt == 0) {
                        state.closedAt = ctx.frame();
                    }
                    const bool enabled = RE::BuildABot::QEnabled();
                    const auto since = ctx.frame() - state.closedAt;
                    if (enabled && since < 300) {
                        return Step::next();
                    }
                    const auto still = REL::guarded_read<std::uintptr_t>(state.menu).value_or(0) == state.menuVtable && state.menuVtable != 0;
                    ctx.note("QEnabled after the menu closed",
                        std::format("{} {} frames after; the menu object {}", enabled, since, still ? "still has RobotModMenu's vtable" : "is gone or reused"));
                    if (enabled) {
                        state.outcome = Step::fail(still ? "BuildABot::QEnabled still true 300 frames after RobotModMenu closed: the menu object isn't destroyed yet"
                                                         : "BuildABot::QEnabled still true after RobotModMenu was destroyed");
                    }
                    state.phase = 4;
                }
                state.owned.destroyAll(ctx);
                return *state.outcome;
            }
            switch (state.phase) {
            case 0: {
                if (ui->GetMenuOpen("RobotModMenu")) {
                    return Step::fail("RobotModMenu is open already");
                }
                auto* handler = RE::TESDataHandler::GetSingleton();
                auto* bench = handler->LookupForm<RE::TESFurniture>(ROBOT_BENCH, "DLCRobot.esm");
                auto* bot = handler->LookupForm<RE::TESNPC>(WORKBENCH_BOT, "DLCRobot.esm");
                if (!bench || bench->wbData.type != RE::WorkbenchData::Type::kRobotMod || !bot) {
                    return Step::fail("DLCRobot.esm's robot workbench or workbench bot isn't there");
                }
                const auto spec = watchBuildABotUpdate();
                state.update = &re::installWatch(spec);
                if (!state.update->written()) {
                    return Step::fail("no hook on BuildABot::Update: " + state.update->failure());
                }
                state.update->clear();
                state.enabledBefore = RE::BuildABot::QEnabled();
                const auto robot = RE::BuildABot::QBuildRobot();
                ctx.note("before", std::format("QEnabled {}, QBuildRobot {}", state.enabledBefore, formText(robot ? robot.get().get() : nullptr)));
                const auto benchRef = state.owned.place(ctx, *bench, ahead(250.0F, 0.0F));
                const auto botRef = state.owned.place(ctx, *bot, ahead(250.0F, 0.0F));
                if (!benchRef || !botRef) {
                    state.outcome = Step::fail("the workbench or the bot wasn't placed");
                    return Step::next();
                }
                state.bench = RE::ObjectRefHandle(benchRef.get());
                state.bot = RE::ObjectRefHandle(botRef.get());
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            }
            case 1: {
                if (!state.owned.loaded()) {
                    if (waited < 300) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("the workbench's or the bot's 3D never loaded");
                    return Step::next();
                }
                // as the robot workbench's selection callback opens it (small/robot-mod-menu)
                auto* params = new (RE::malloc(sizeof(RE::WorkbenchMenuBase::InitParams))) RE::WorkbenchMenuBase::InitParams();
                params->workbenchFurniture = state.bench;
                params->actor.reset(state.bot.get()->As<RE::Actor>());
                params->botCompanion = true;
                RE::BSUIMessageData::SendUIPtrMessage("RobotModMenu", RE::UI_MESSAGE_TYPE::kShow, params);
                state.phase = 2;
                state.since = ctx.frame();
                return Step::next();
            }
            case 2: {
                if (!ui->GetMenuOpen("RobotModMenu") || waited < 30) {
                    if (waited < 400) {
                        return Step::next();
                    }
                    state.outcome = Step::fail("SendUIPtrMessage opened no RobotModMenu");
                    return Step::next();
                }
                {
                    const auto menu = ui->GetMenu("RobotModMenu");
                    state.menu = reinterpret_cast<std::uintptr_t>(menu.get());
                    state.menuVtable = REL::guarded_read<std::uintptr_t>(state.menu).value_or(0);
                }
                // RobotModMenu's constructor (VR 0xBBADF0): SetBuildRobot(the bot's handle), SetEnabled(true), Update()
                const bool enabled = RE::BuildABot::QEnabled();
                const auto robot = RE::BuildABot::QBuildRobot();
                const auto engineCalls = state.update->calls();
                RE::BuildABot::Update();
                const auto robotAfter = RE::BuildABot::QBuildRobot();
                ctx.note("open",
                    std::format("QEnabled {}, QBuildRobot {} (the bot {}), Update: {} engine calls, {} with the probe's",
                        enabled,
                        formText(robot ? robot.get().get() : nullptr),
                        formText(state.bot.get().get()),
                        engineCalls,
                        state.update->calls()));
                state.checks.push_back(enabled ? std::nullopt : std::optional<std::string>("BuildABot::QEnabled false while RobotModMenu is open"));
                state.checks.push_back(robot == state.bot ? std::nullopt : std::optional<std::string>("BuildABot::QBuildRobot isn't the bot RobotModMenu was opened on"));
                state.checks.push_back(engineCalls > 0 ? std::nullopt : std::optional<std::string>("RobotModMenu's construction made no call at BuildABot::Update's address"));
                state.checks.push_back(state.update->calls() > engineCalls && robotAfter == robot && RE::BuildABot::QEnabled()
                                           ? std::nullopt
                                           : std::optional<std::string>("the probe's BuildABot::Update didn't reach the hook, or changed the robot or the switch"));
                const auto why = firstOf(state.checks);
                state.outcome = why ? Step::fail(*why) : Step::pass("QEnabled, QBuildRobot and Update as RobotModMenu's construction and teardown set them");
                state.phase = 3;
                state.since = ctx.frame();
                return Step::next();
            }
            default:
                return Step::fail("no such phase");
            }
        }
    }

    REBENCH_PROBE("R13", "ui-ws-power", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 3000,
            .description =
                "in a settlement (coc SanctuaryExt): a generator, lamp, terminal and radiator of the probe's own wired as PlaceCurrentReference's wire branch does "
                "(UpdateSpline, AddItem, AddConnection, UpdateMovingWirelessItem, EstablishTerminalLinks), judged by the workshop's grids, the wire's extra data "
                "and the links; a radiator's wireless receivers by AddItem and UpdateMovingWirelessItem on the radiator once the physics world has their bodies "
                "(by the receivers' own search, as the current workshop, when its physics query sees none); GetSnappedReference at a connect point of the "
                "probe's own pieces (1.10.163, VR); all deleted after. Moves the player to the workshop (and back) when FindNearestValidWorkshop reaches none; enters and "
                "leaves workshop mode when the workbench has no Workshop::ExtraData yet" },
        powerStep);

    REBENCH_PROBE("R13", "ui-ws-mode", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 2400,
            .description = "enters workshop mode in the settlement around the player (coc SanctuaryExt): the two event sources by WorkshopMenu's own sinks, the menu's placement "
                           "path (CheckAndSetItemForPlacement, ToggleEditMode, InitializePlacementReference, UpdateButtonText, watched), ShouldShowTagForSearch with a component "
                           "tagged and not, SetSelectedEditItem and "
                           "UpdateActiveEdit on an item of the probe's own (the grab and move events), UpdateItemHoldDistance / UpdateItemPanDistance on the grabbed item "
                           "(their globals), RequestRepairItem before and after DamageObject destroys it" },
        modeStep);

    REBENCH_PROBE("R13", "ui-ws-buildabot", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world", "plugin:DLCRobot.esm" },
            .frameBudget = 1500,
            .description = "RobotModMenu opened on a workbench bot of the probe's own: BuildABot::QEnabled and QBuildRobot as its constructor sets them, Update watched "
                           "(the constructor's call and the probe's), QEnabled off after it closed" },
        botStep);
}

namespace re_bench::probe::r13_ui_i3d
{
    namespace
    {
        using d_common::className;
        using Renderer = RE::Interface3D::Renderer;

        // the probe's renderer: no menu or mod uses this name
        constexpr const char* RENDERER_NAME = "REBenchProbe3D";

        bool near3(const RE::NiPoint3& a_got, const float a_x, const float a_y, const float a_z)
        {
            return common::fEqual(a_got.x, a_x) && common::fEqual(a_got.y, a_y) && common::fEqual(a_got.z, a_z);
        }

        bool nearColor(const RE::NiColor& a_got, const RE::NiColor& a_want)
        {
            return common::fEqual(a_got.r, a_want.r) && common::fEqual(a_got.g, a_want.g) && common::fEqual(a_got.b, a_want.b);
        }

        /**
         * A renderer of the probe's own, made by Renderer::Create under the renderers' lock and released (Release takes it
         * off the list and destroys it) when the holder goes. A renderer left by a run that stopped half-way has the same
         * name and is released first. Never enabled: the UI's draw loop (OG 1030129) skips a renderer that isn't.
         */
        class OwnRenderer
        {
        public:
            OwnRenderer()
            {
                const RE::BSFixedString name(RENDERER_NAME);
                if (auto* left = Renderer::GetByName(name)) {
                    left->Release();
                }
                renderer = Renderer::Create(name, RE::UI_DEPTH_PRIORITY::kStandard3DModel, 60.0F, false);
            }

            OwnRenderer(const OwnRenderer&) = delete;
            OwnRenderer& operator=(const OwnRenderer&) = delete;

            ~OwnRenderer()
            {
                release();
            }

            /**
             * Releases the renderer. SetDirectionalLight keeps its light by a raw pointer that no one releases (VR's
             * destructor 0xB027B0 doesn't read +0x248): the probe holds those lights itself, so the field is cleared first.
             */
            void release()
            {
                if (renderer) {
                    renderer->directionalLight = nullptr;
                    renderer->Release();
                    renderer = nullptr;
                }
            }

            Renderer* renderer = nullptr;
        };

        /**
         * Why the renderer Create gave isn't the probe's, or nothing: named as asked, at the depth asked, listed under its
         * name, not enabled, with no light, 3D or quad yet.
         */
        std::optional<std::string> wrongRenderer(Context& ctx, const Renderer* a_renderer)
        {
            if (!a_renderer) {
                return "Renderer::Create gave no renderer";
            }
            ctx.note("renderer", std::format("{:p}, {}", static_cast<const void*>(a_renderer), className(a_renderer)));
            if (Renderer::GetByName(RE::BSFixedString(RENDERER_NAME)) != a_renderer) {
                return "GetByName doesn't give the renderer Create made";
            }
            if (std::strcmp(a_renderer->name.c_str(), RENDERER_NAME) != 0 || a_renderer->depth.get() != RE::UI_DEPTH_PRIORITY::kStandard3DModel) {
                return std::format("the new renderer is named '{}' at depth {}", a_renderer->name.c_str(), std::to_underlying(a_renderer->depth.get()));
            }
            if (a_renderer->enabled || !a_renderer->mainLights.empty() || !a_renderer->offscreenLights.empty() || a_renderer->worldAttachedElementRoot ||
                a_renderer->offscreenElement || !a_renderer->colorFXInfos.empty() || !a_renderer->backgroundFXInfos.empty()) {
                return "the new renderer is enabled or has lights, 3D or quads already";
            }
            return std::nullopt;
        }

        /**
         * Why a light LightParams holds isn't the point light the Add call was given, or nothing: an engine NiPointLight
         * (RTTI) at a_at, with the diffuse color, the radius (NiLight::radius) and the dimmer, held by the list alone.
         */
        std::optional<std::string> wrongPointLight(const Renderer::LightParams& a_params, const RE::NiPoint3& a_at, const RE::NiColor& a_diffuse, const RE::NiPoint3& a_radius,
            const float a_dimmer)
        {
            const auto* light = a_params.light.get();
            if (a_params.type.get() != RE::Interface3D::LightType::kPoint || !light) {
                return std::format("type {} and light {:p}, not a point light", std::to_underlying(a_params.type.get()), static_cast<const void*>(light));
            }
            if (className(light) != "NiPointLight") {
                return "the light is a " + className(light);
            }
            if (!near3(light->local.translate, a_at.x, a_at.y, a_at.z)) {
                return std::format("the light is at ({}, {}, {})", light->local.translate.x, light->local.translate.y, light->local.translate.z);
            }
            if (!nearColor(light->diffuse, a_diffuse) || !near3(light->radius, a_radius.x, a_radius.y, a_radius.z) || !common::fEqual(light->dimmer, a_dimmer)) {
                return std::format("diffuse ({}, {}, {}), radius ({}, {}, {}), dimmer {}",
                    light->diffuse.r,
                    light->diffuse.g,
                    light->diffuse.b,
                    light->radius.x,
                    light->radius.y,
                    light->radius.z,
                    light->dimmer);
            }
            if (light->refCount != 1) {
                return std::format("the light's reference count is {}, not the list's 1", light->refCount);
            }
            return std::nullopt;
        }

        // ---- ui-i3d-lights: both light lists, filled and cleared; each clear leaves the other list alone

        std::optional<std::string> checkLights(Context& ctx, Renderer& a_renderer)
        {
            const RE::NiPoint3 mainAt{ 10.0F, 20.0F, 30.0F };
            const RE::NiColor mainDiffuse{ 0.25F, 0.5F, 0.75F };
            a_renderer.needsLightSetup = false;
            a_renderer.MainScreen_AddPointLight(mainAt, mainDiffuse, 123.0F, 0.625F);
            if (a_renderer.mainLights.size() != 1) {
                return std::format("MainScreen_AddPointLight left {} main lights, not 1", a_renderer.mainLights.size());
            }
            // a point light's radius sits in NiLight::radius.x, the other two zeroed (VR 0xB00607)
            if (const auto wrong = wrongPointLight(a_renderer.mainLights[0], mainAt, mainDiffuse, { 123.0F, 0.0F, 0.0F }, 0.625F)) {
                return "MainScreen_AddPointLight: " + *wrong;
            }
            if (!a_renderer.needsLightSetup || !a_renderer.offscreenLights.empty()) {
                return "MainScreen_AddPointLight didn't ask for a light setup, or added an offscreen light";
            }

            const RE::NiPoint3 offAt{ 1.0F, 2.0F, 3.0F };
            const RE::NiColor offDiffuse{ 0.1F, 0.2F, 0.3F };
            a_renderer.needsLightSetupOffscreen = false;
            a_renderer.Offscreen_AddLight(offAt, offDiffuse, RE::NiColor{ 40.0F, 50.0F, 60.0F }, 0.5F);
            if (a_renderer.offscreenLights.size() != 1 || a_renderer.mainLights.size() != 1) {
                return std::format("Offscreen_AddLight left {} offscreen and {} main lights", a_renderer.offscreenLights.size(), a_renderer.mainLights.size());
            }
            // the specular color goes into NiLight::radius (VR 0xB00BAD)
            if (const auto wrong = wrongPointLight(a_renderer.offscreenLights[0], offAt, offDiffuse, { 40.0F, 50.0F, 60.0F }, 0.5F)) {
                return "Offscreen_AddLight: " + *wrong;
            }
            if (!a_renderer.needsLightSetupOffscreen) {
                return "Offscreen_AddLight didn't ask for an offscreen light setup";
            }

            // the probe's own references: each clear must drop the list's
            const RE::NiPointer<RE::NiLight> mainLight = a_renderer.mainLights[0].light;
            const RE::NiPointer<RE::NiLight> offLight = a_renderer.offscreenLights[0].light;
            a_renderer.needsLightSetup = false;
            a_renderer.needsLightSetupOffscreen = false;
            a_renderer.MainScreen_ClearLights();
            ctx.note("after MainScreen_ClearLights",
                std::format("{} main, {} offscreen; references {} and {}",
                    a_renderer.mainLights.size(),
                    a_renderer.offscreenLights.size(),
                    mainLight->refCount,
                    offLight->refCount));
            if (!a_renderer.mainLights.empty() || a_renderer.offscreenLights.size() != 1 || mainLight->refCount != 1 || offLight->refCount != 2) {
                return "MainScreen_ClearLights didn't empty the main lights alone, or kept the main light's reference";
            }
            if (!a_renderer.needsLightSetup || a_renderer.needsLightSetupOffscreen) {
                return "MainScreen_ClearLights set the wrong light-setup flag";
            }
            a_renderer.Offscreen_ClearLights();
            if (!a_renderer.offscreenLights.empty() || offLight->refCount != 1 || !a_renderer.needsLightSetupOffscreen) {
                return "Offscreen_ClearLights didn't empty the offscreen lights, release its light or ask for a setup";
            }
            return std::nullopt;
        }

        // ---- ui-i3d-lights: the attached 3D

        std::optional<std::string> checkAttached(Context& ctx, Renderer& a_renderer)
        {
            const RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(0) };
            a_renderer.MainScreen_SetWorldAttached3D(node.get());
            const auto heldWhileSet = node->refCount;
            if (a_renderer.worldAttachedElementRoot.get() != node.get() || heldWhileSet != 2 || a_renderer.screenAttachedElementRoot || a_renderer.offscreenElement) {
                return std::format("MainScreen_SetWorldAttached3D: root {:p}, the node's reference count {}",
                    static_cast<const void*>(a_renderer.worldAttachedElementRoot.get()),
                    heldWhileSet);
            }
            a_renderer.MainScreen_SetWorldAttached3D(nullptr);
            if (a_renderer.worldAttachedElementRoot || node->refCount != 1) {
                return "MainScreen_SetWorldAttached3D(nullptr) didn't drop the root";
            }

            // the offscreen element set as the renderer's own NiPointer does; Offscreen_Clear3D must drop it alone
            a_renderer.offscreenElement = node;
            a_renderer.worldAttachedElementRoot = node;
            a_renderer.Offscreen_Clear3D();
            ctx.note("after Offscreen_Clear3D",
                std::format("offscreen {:p}, world-attached kept {}, references {}",
                    static_cast<const void*>(a_renderer.offscreenElement.get()),
                    a_renderer.worldAttachedElementRoot.get() == node.get(),
                    node->refCount));
            const bool cleared = !a_renderer.offscreenElement && a_renderer.worldAttachedElementRoot.get() == node.get() && node->refCount == 2;
            a_renderer.worldAttachedElementRoot.reset();
            return cleared ? std::nullopt : std::optional<std::string>("Offscreen_Clear3D didn't drop the offscreen element alone");
        }

        // ---- ui-i3d-lights: the offscreen directional light

        /**
         * Whether a rotation is orthonormal: unit rows at right angles, determinant 1.
         */
        bool isRotation(const RE::NiMatrix3& a_rotate)
        {
            const auto dot = [&](const int a_i, const int a_j) {
                const auto& a = a_rotate.entry[a_i];
                const auto& b = a_rotate.entry[a_j];
                return a.x * b.x + a.y * b.y + a.z * b.z;
            };
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < 3; ++j) {
                    if (std::abs(dot(i, j) - (i == j ? 1.0F : 0.0F)) > 0.001F) {
                        return false;
                    }
                }
            }
            return std::abs(a_rotate.Determinant() - 1.0F) < 0.001F;
        }

        bool sameRotation(const RE::NiMatrix3& a_a, const RE::NiMatrix3& a_b)
        {
            for (int i = 0; i < 3; ++i) {
                const auto& a = a_a.entry[i];
                const auto& b = a_b.entry[i];
                if (std::abs(a.x - b.x) > 0.001F || std::abs(a.y - b.y) > 0.001F || std::abs(a.z - b.z) > 0.001F) {
                    return false;
                }
            }
            return true;
        }

        /**
         * One SetDirectionalLight call: why the light it made isn't an updated NiDirectionalLight with the color and
         * dimmer, or nothing. The probe takes a reference on the light (the renderer keeps a raw pointer) into a_held.
         */
        std::optional<std::string> setDirectional(Renderer& a_renderer, const float a_xy, const float a_z, const RE::NiColor& a_diffuse, const float a_dimmer,
            std::vector<RE::NiPointer<RE::NiLight>>& a_held, RE::NiMatrix3& a_rotate)
        {
            a_renderer.needsLightSetupOffscreen = false;
            a_renderer.Offscreen_SetDirectionalLight(a_xy, a_z, a_diffuse, a_dimmer);
            auto* light = a_renderer.directionalLight;
            if (!light) {
                return "no directional light";
            }
            a_held.emplace_back(light);
            if (className(light) != "NiDirectionalLight") {
                return "the light is a " + className(light);
            }
            if (!nearColor(light->diffuse, a_diffuse) || !common::fEqual(light->dimmer, a_dimmer) || !a_renderer.needsLightSetupOffscreen) {
                return std::format("diffuse ({}, {}, {}), dimmer {}, offscreen setup asked {}",
                    light->diffuse.r,
                    light->diffuse.g,
                    light->diffuse.b,
                    light->dimmer,
                    a_renderer.needsLightSetupOffscreen);
            }
            // the function updates the light (NiAVObject::Update, VR 0xB00EEA): a light with no parent has world == local
            if (!isRotation(light->local.rotate) || !sameRotation(light->local.rotate, light->world.rotate)) {
                return "the light's rotation isn't a rotation, or its world rotation wasn't updated from it";
            }
            a_rotate = light->world.rotate;
            return std::nullopt;
        }

        std::optional<std::string> checkDirectional(Context& ctx, Renderer& a_renderer, std::vector<RE::NiPointer<RE::NiLight>>& a_held)
        {
            const RE::NiColor diffuse{ 0.2F, 0.4F, 0.6F };
            RE::NiMatrix3 flat{};
            RE::NiMatrix3 turned{};
            RE::NiMatrix3 raised{};
            if (const auto wrong = setDirectional(a_renderer, 0.0F, 0.0F, diffuse, 0.75F, a_held, flat)) {
                return "Offscreen_SetDirectionalLight(0, 0): " + *wrong;
            }
            if (const auto wrong = setDirectional(a_renderer, 30.0F, 0.0F, diffuse, 0.5F, a_held, turned)) {
                return "Offscreen_SetDirectionalLight(30, 0): " + *wrong;
            }
            if (const auto wrong = setDirectional(a_renderer, 0.0F, 45.0F, diffuse, 0.25F, a_held, raised)) {
                return "Offscreen_SetDirectionalLight(0, 45): " + *wrong;
            }
            ctx.note("directional light",
                std::format("first row at (0,0) ({:.3f}, {:.3f}, {:.3f}); (30,0) ({:.3f}, {:.3f}, {:.3f}); (0,45) ({:.3f}, {:.3f}, {:.3f})",
                    flat.entry[0].x,
                    flat.entry[0].y,
                    flat.entry[0].z,
                    turned.entry[0].x,
                    turned.entry[0].y,
                    turned.entry[0].z,
                    raised.entry[0].x,
                    raised.entry[0].y,
                    raised.entry[0].z));
            // both angles (xmm1, xmm2, in degrees: the code scales them by pi/180, VR 0xB00CCE) must reach the rotation
            if (sameRotation(flat, turned) || sameRotation(flat, raised) || sameRotation(turned, raised)) {
                return "Offscreen_SetDirectionalLight: an angle didn't change the light's rotation";
            }
            if (a_held[0].get() == a_held[1].get() || a_held[1].get() == a_held[2].get()) {
                return "Offscreen_SetDirectionalLight reused the light; it makes one each call (VR 0xB00CC1)";
            }
            return std::nullopt;
        }

        // ---- ui-i3d-lights: the cached shader-FX quads

        RE::UIShaderFXInfo quad(const float a_left)
        {
            RE::UIShaderFXInfo info{};
            info.renderQuad.left = a_left;
            info.renderQuad.right = a_left + 10.0F;
            info.renderQuad.top = 1.0F;
            info.renderQuad.bottom = 2.0F;
            info.shaderFX.colorBrightness = a_left / 100.0F;
            return info;
        }

        std::optional<std::string> checkQuads(Context& ctx, Renderer& a_renderer)
        {
            RE::BSTAlignedArray<RE::UIShaderFXInfo> color;
            color.push_back(quad(100.0F));
            color.push_back(quad(200.0F));
            RE::BSTAlignedArray<RE::UIShaderFXInfo> background;
            background.push_back(quad(300.0F));
            // the function takes cachedQuadsLock itself (VR 0xB01A5D / 0xB01C19); nothing else reads this renderer's quads
            a_renderer.TransferCachedShaderFXQuadsForRenderer(color, background);
            a_renderer.TransferCachedShaderFXQuadsForRenderer(background, color);
            ctx.note("quads", std::format("{} color, {} background", a_renderer.colorFXInfos.size(), a_renderer.backgroundFXInfos.size()));
            const auto left = [](const RE::BSTAlignedArray<RE::UIShaderFXInfo>& a_infos) {
                std::vector<float> lefts;
                for (const auto& info : a_infos) {
                    lefts.push_back(info.renderQuad.left);
                }
                return lefts;
            };
            // appended in order: color then background's on the first call, the other way round on the second
            if (left(a_renderer.colorFXInfos) != std::vector{ 100.0F, 200.0F, 300.0F } || left(a_renderer.backgroundFXInfos) != std::vector{ 300.0F, 100.0F, 200.0F }) {
                return "TransferCachedShaderFXQuadsForRenderer didn't append the color and background quads to their lists";
            }
            if (!common::fEqual(a_renderer.colorFXInfos[1].shaderFX.colorBrightness, 2.0F) || !common::fEqual(a_renderer.colorFXInfos[1].renderQuad.right, 210.0F)) {
                return "TransferCachedShaderFXQuadsForRenderer didn't copy a quad whole";
            }
            if (!a_renderer.cachedQuadsLock.try_lock_write()) {
                return "TransferCachedShaderFXQuadsForRenderer left cachedQuadsLock taken";
            }
            a_renderer.cachedQuadsLock.unlock_write();
            return std::nullopt;
        }

        Step lightsStep(Context& ctx)
        {
            OwnRenderer own;
            if (const auto wrong = wrongRenderer(ctx, own.renderer)) {
                return Step::fail(*wrong);
            }
            std::vector<RE::NiPointer<RE::NiLight>> held;
            const auto wrong = d_common::firstOf(
                { checkLights(ctx, *own.renderer), checkAttached(ctx, *own.renderer), checkDirectional(ctx, *own.renderer, held), checkQuads(ctx, *own.renderer) });
            own.release();
            if (Renderer::GetByName(RE::BSFixedString(RENDERER_NAME))) {
                return Step::fail("Renderer::Release left the probe's renderer in the list");
            }
            return wrong ? Step::fail(*wrong) : Step::pass("lights, attached 3D, directional light and quads as the calls set them");
        }

        // ---- ui-i3d-clear-model: Inventory3DManager::ClearModel on a manager of the probe's own

        /**
         * A manager in zeroed storage that names the probe's renderer. ClearModel reads only (VR 0x13092F0, OG 63218):
         * VR's unkE8 (null here, so VR runs the flat body), str3DRendererName, tempRef (null: no reference's virtual is
         * called) and writes addedLightsToScene.
         */
        Step clearModelStep(Context& ctx)
        {
            OwnRenderer own;
            if (const auto wrong = wrongRenderer(ctx, own.renderer)) {
                return Step::fail(*wrong);
            }
            auto& renderer = *own.renderer;
            renderer.Offscreen_AddLight({ 1.0F, 2.0F, 3.0F }, { 0.5F, 0.5F, 0.5F }, { 100.0F, 100.0F, 100.0F }, 1.0F);
            renderer.MainScreen_AddPointLight({ 4.0F, 5.0F, 6.0F }, { 0.5F, 0.5F, 0.5F }, 50.0F, 1.0F);
            if (renderer.offscreenLights.size() != 1 || renderer.mainLights.size() != 1) {
                return Step::fail("the lights to clear weren't added");
            }
            const RE::NiPointer<RE::NiLight> offLight = renderer.offscreenLights[0].light;
            const RE::NiPointer<RE::NiNode> node{ RE::NiNode::Create(0) };
            renderer.offscreenElement = node;

            alignas(16) std::byte storage[sizeof(RE::Inventory3DManager)]{};
            auto* manager = reinterpret_cast<RE::Inventory3DManager*>(storage);
            std::construct_at(&manager->str3DRendererName, RENDERER_NAME);
            manager->addedLightsToScene = true;
            manager->ClearModel();
            const bool lightsOff = !manager->addedLightsToScene;
            std::destroy_at(&manager->str3DRendererName);

            ctx.note("after ClearModel",
                std::format("offscreen element {:p} (node references {}), {} offscreen lights (light references {}), {} main lights, addedLightsToScene {}",
                    static_cast<const void*>(renderer.offscreenElement.get()),
                    node->refCount,
                    renderer.offscreenLights.size(),
                    offLight->refCount,
                    renderer.mainLights.size(),
                    !lightsOff));
            Step result = Step::pass("ClearModel cleared the named renderer's offscreen 3D and lights and its own lights flag");
            if (renderer.offscreenElement || node->refCount != 1) {
                result = Step::fail("ClearModel didn't clear the named renderer's offscreen 3D (Offscreen_Clear3D)");
            } else if (!renderer.offscreenLights.empty() || offLight->refCount != 1) {
                result = Step::fail("ClearModel didn't clear the named renderer's offscreen lights (Offscreen_ClearLights)");
            } else if (renderer.mainLights.size() != 1) {
                result = Step::fail("ClearModel cleared the main-screen lights too");
            } else if (!lightsOff) {
                result = Step::fail("ClearModel left addedLightsToScene set");
            }
            return result;
        }

        // ---- ui-i3d-globals: DisableAll's flag and the offscreen debug mode

        /**
         * DisableAll's flag where the UI's renderer draw loop (OG 1030129 / NG and AE 2222565 / VR 0xB02C20) reads it
         * before drawing any renderer: OG 0x5A66B42, NG 0x2FF7A6A, AE 0x3279FEA, VR 0x5AC8BD2.
         */
        volatile std::uint8_t& disableAllFlag()
        {
            static const REL::Relocation<volatile std::uint8_t*> flag{ REL::VariantID(789743, 2696451, 0x5AC8BD2, 4803742) };
            return *flag.get();
        }

        /**
         * The engine's own "is the offscreen debug mode on" (OG 400172: the debug geometry global isn't null).
         */
        bool isDebugModeOn()
        {
            using func_t = bool (*)();
            static const REL::Relocation<func_t> func{ REL::VariantID(400172, 2717532, 0xB01120) };
            return func();
        }

        /**
         * The geometry the debug mode draws (OG 558636) and the target it shows (OG 1240133), as SetDebugMode and the
         * renderer's reset (OG 445986) read them.
         */
        void* debugGeometry()
        {
            static const REL::Relocation<void**> global{ REL::VariantID(558636, 2696453, 0x5AC8BF8, 4803744) };
            return *global.get();
        }

        std::int32_t debugTarget()
        {
            static const REL::Relocation<std::int32_t*> global{ REL::VariantID(1240133, 2696452, 0x5AC8BD4, 4803743) };
            return *global.get();
        }

        /**
         * Where RenderTargetManager::SetRenderTargetPersistency (OG 1104516 / NG and AE 2277179 / VR 0x1DB9B60) keeps
         * each target's handle (8 bytes, -1 for a dedicated target, which it skips) and its persistent flag (the high byte
         * of the persistency word, stride 2), read off its own two instructions, `cmp qword ptr [rcx+rax*8+A], -1` and
         * `mov [rcx+rax*2+P], r8b` with rcx the image base.
         */
        struct Persistency
        {
            std::uintptr_t slots = 0;
            std::uintptr_t flags = 0;
        };

        std::optional<Persistency> findPersistency()
        {
            static const REL::Relocation<std::uintptr_t> function{ REL::VariantID(1104516, 2277179, 0x1DB9B60) };
            const auto* code = reinterpret_cast<const std::uint8_t*>(function.address());
            const auto base = REL::Module::get().base();
            Persistency found;
            for (std::size_t i = 0; i < 0x18; ++i) {
                std::int32_t disp = 0;
                if (code[i] == 0x48 && code[i + 1] == 0x83 && code[i + 2] == 0xBC && code[i + 3] == 0xC1 && code[i + 8] == 0xFF) {
                    std::memcpy(&disp, code + i + 4, 4);
                    found.slots = base + static_cast<std::uint32_t>(disp);
                }
                if (code[i] == 0x44 && code[i + 1] == 0x88 && code[i + 2] == 0x84 && code[i + 3] == 0x41) {
                    std::memcpy(&disp, code + i + 4, 4);
                    found.flags = base + static_cast<std::uint32_t>(disp);
                }
            }
            if (!found.slots || !found.flags) {
                return std::nullopt;
            }
            return found;
        }

        std::int64_t slotOf(const Persistency& a_at, const std::int32_t a_target)
        {
            return *reinterpret_cast<const std::int64_t*>(a_at.slots + static_cast<std::uintptr_t>(a_target) * 8);
        }

        std::uint8_t persistentOf(const Persistency& a_at, const std::int32_t a_target)
        {
            return *reinterpret_cast<const volatile std::uint8_t*>(a_at.flags + static_cast<std::uintptr_t>(a_target) * 2);
        }

        std::optional<std::string> checkDisableAll(Context& ctx)
        {
            auto& flag = disableAllFlag();
            const std::uint8_t before = flag;
            Renderer::DisableAll(true);
            const std::uint8_t on = flag;
            Renderer::DisableAll(false);
            const std::uint8_t off = flag;
            if (before) {
                Renderer::DisableAll(true);
            }
            ctx.note("DisableAll flag", std::format("{} before, {} after DisableAll(true), {} after DisableAll(false)", before, on, off));
            return on == 1 && off == 0 ? std::nullopt : std::optional<std::string>("DisableAll didn't set and clear the flag the renderers' draw loop reads");
        }

        std::optional<std::string> checkDebugMode(Context& ctx)
        {
            if (isDebugModeOn()) {
                ctx.note("debug mode", "on before the probe: left alone");
                return std::nullopt;
            }
            const auto at = findPersistency();
            if (!at) {
                return "SetRenderTargetPersistency's array instructions weren't found";
            }
            // A sized target, preferably one that isn't dedicated and isn't persistent. On PC every target the manager
            // makes is dedicated (handle -1: its creator, VR 0x1DB94DB / AE 2277176, forces the mode while the byte at
            // VR 0x38AC000 / AE 0x2F4E750 is 1, which nothing writes), and SetRenderTargetPersistency skips a dedicated
            // target: then the byte must stay as it was. The probe's own on and off leave the target as it was.
            const auto* targets = RE::BSGraphics::RenderTargetManager::GetSingleton();
            const std::int32_t count = REL::Module::IsVR() ? 144 : 100;
            std::int32_t target = -1;
            std::int32_t dedicated = -1;
            for (std::int32_t i = 1; i < count && target < 0; ++i) {
                if (targets->renderTargetData[i].width == 0 || targets->renderTargetData[i].height == 0) {
                    continue;
                }
                if (slotOf(*at, i) != -1 && persistentOf(*at, i) == 0) {
                    target = i;
                } else if (slotOf(*at, i) == -1 && dedicated < 0) {
                    dedicated = i;
                }
            }
            const bool isDedicated = target < 0;
            if (isDedicated) {
                target = dedicated;
            }
            if (target < 0) {
                return "no render target has a size";
            }
            const auto persistentBefore = persistentOf(*at, target);
            Renderer::Offscreen_SetDebugMode(true, false, target);
            const bool onShown = isDebugModeOn();
            const auto onPersistent = persistentOf(*at, target);
            const auto onTarget = debugTarget();
            const auto geometry = className(debugGeometry());
            Renderer::Offscreen_SetDebugMode(false, false, target);
            const bool offShown = isDebugModeOn();
            const auto offPersistent = persistentOf(*at, target);
            ctx.note("debug mode",
                std::format("target {} ({}x{}, {}): persistent {} before; on -> shown {}, persistent {}, target {}, geometry {}; off -> shown {}, persistent {}",
                    target,
                    targets->renderTargetData[target].width,
                    targets->renderTargetData[target].height,
                    isDedicated ? "dedicated" : "not dedicated",
                    persistentBefore,
                    onShown,
                    onPersistent,
                    onTarget,
                    geometry,
                    offShown,
                    offPersistent));
            if (!onShown || onTarget != target || geometry == "no object") {
                return "Offscreen_SetDebugMode(true) didn't make the debug geometry and keep the target it was given";
            }
            if (offShown) {
                return "Offscreen_SetDebugMode(false) didn't end the debug mode";
            }
            if (isDedicated ? onPersistent != persistentBefore || offPersistent != persistentBefore : onPersistent != 1 || offPersistent != 0) {
                return isDedicated ? "Offscreen_SetDebugMode changed a dedicated target's persistency, which SetRenderTargetPersistency skips"
                                   : "Offscreen_SetDebugMode didn't mark the target persistent and undo it";
            }
            return std::nullopt;
        }

        Step globalsStep(Context& ctx)
        {
            const auto wrong = d_common::firstOf({ checkDisableAll(ctx), checkDebugMode(ctx) });
            return wrong ? Step::fail(*wrong) : Step::pass();
        }
    }

    REBENCH_PROBE("R13", "ui-i3d-lights", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "On a renderer of the probe's own (Create, never enabled, Release): MainScreen_AddPointLight / Offscreen_AddLight make NiPointLights with the "
                           "position, color, radius and dimmer given, each ClearLights empties its own list and drops the lights' references, "
                           "MainScreen_SetWorldAttached3D / Offscreen_Clear3D hold and drop the node, Offscreen_SetDirectionalLight makes an updated "
                           "NiDirectionalLight both angles turn, TransferCachedShaderFXQuadsForRenderer appends the quads and frees its lock" },
        lightsStep);

    REBENCH_PROBE("R13", "ui-i3d-clear-model", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Inventory3DManager::ClearModel on a manager of the probe's own that names the probe's renderer: the renderer's offscreen 3D and offscreen "
                           "lights are released (references back), its main lights stay, addedLightsToScene clears" },
        clearModelStep);

    REBENCH_PROBE("R13", "ui-i3d-globals", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Renderer::DisableAll sets and clears the flag the renderers' draw loop reads; Offscreen_SetDebugMode on a sized target makes the debug "
                           "geometry (the engine's own getter) and ends it; a target that isn't dedicated is marked persistent in SetRenderTargetPersistency's array "
                           "and unmarked, a dedicated one (every target on PC) keeps its byte" },
        globalsStep);
}

namespace re_bench::probe::r13_ui_pip
{
    namespace
    {
        using namespace d_common;
        namespace game = f4cf::game;

        constexpr const char* PIPBOY_MENU = "PipboyMenu";
        constexpr const char* LEVELUP_MENU = "LevelUpMenu";
        constexpr const char* TERMINAL_MENU = "TerminalMenu";
        constexpr const char* HOLOTAPE_MENU = "HolotapeMenu";
        constexpr const char* TERMINAL_HOLOTAPE_MENU = "TerminalHolotapeMenu";
        // the Pip-Boy (ARMO), the toolbox without items, scripts or respawn R12 uses, and three items for it
        constexpr RE::TESFormID PIPBOY_ITEM = 0x21B3B;
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID STIMPAK = 0x23736;
        constexpr RE::TESFormID AMMO_10MM = 0x1F276;
        constexpr std::uint32_t WAIT = 400;

        bool isOpen(const char* a_menu)
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && ui->GetMenuOpen(a_menu);
        }

        /**
         * Asks the game to close a menu: flat's Pip-Boy through its manager (a plain hide leaves the manager raised).
         */
        void hide(const char* a_menu)
        {
#ifndef ENABLE_FALLOUT_VR
            if (std::string_view(a_menu) == PIPBOY_MENU) {
                RE::PipboyManager::GetSingleton()->PlayPipboyCloseAnim(true);
                return;
            }
#endif
            RE::UIMessageQueue::GetSingleton()->AddMessage(a_menu, RE::UI_MESSAGE_TYPE::kHide);
        }

        /**
         * Raises the Pip-Boy through its manager, which VR's plain show of PipboyMenu leaves out.
         */
        void showPipboy()
        {
            RE::PipboyManager::GetSingleton()->PlayPipboyGenericOpenAnim(RE::BSFixedString(PIPBOY_MENU), RE::BSFixedString(""), true);
        }

        /**
         * One step of closing a_menu: asks again every 60 frames; answers true once it has been gone 60 frames.
         */
        bool closing(const char* a_menu, std::uint32_t a_frame, std::uint32_t& a_lastSeen)
        {
            if (isOpen(a_menu)) {
                if (a_frame % 60 == 0) {
                    hide(a_menu);
                }
                a_lastSeen = a_frame;
                return false;
            }
            return a_frame - a_lastSeen >= 60;
        }

        /**
         * VR's open functions of the Pip-Boy (0xC32530, 0xC32CD0, 0xC33C60) act only while VRWorldData's byte +0x274 is
         * set, which PipboyStatusData::UpdatePipboyNotEquipped (VR 0xC5A1C0) keeps as "the Pip-Boy is worn". Flat has no
         * such check: true there.
         */
        bool pipboyWorn()
        {
#ifdef ENABLE_FALLOUT_VR
            const auto* world = RE::VRWorldData::GetSingleton();
            return world && REL::guarded_read<std::uint8_t>(reinterpret_cast<std::uintptr_t>(world) + 0x274).value_or(0) != 0;
#else
            return true;
#endif
        }

        /**
         * Gives the player the Pip-Boy and has it worn when VR says it isn't (a coc from the main menu leaves it off):
         * answers nothing once worn, Step::next() while it waits, a failure after a_frames.
         */
        std::optional<Step> wearPipboy(Context& ctx, std::uint32_t& a_asked, const std::uint32_t a_frames = 300)
        {
            if (pipboyWorn()) {
                return std::nullopt;
            }
            if (a_asked == 0) {
                a_asked = ctx.frame() + 1;
                RE::Console::ExecuteCommand(std::format("player.additem {:X} 1", PIPBOY_ITEM).c_str());
                RE::Console::ExecuteCommand(std::format("player.equipitem {:X}", PIPBOY_ITEM).c_str());
                ctx.note("Pip-Boy", "not worn: given and equipped");
                return Step::next();
            }
            return ctx.frame() - a_asked < a_frames ? Step::next() : Step::fail("the Pip-Boy still isn't worn (VRWorldData +0x274) after equipping it");
        }

        using Constraints = std::array<float, 4>;

        Constraints constraints(const RE::MenuCursor& a_cursor)
        {
            return { a_cursor.leftConstraintPct, a_cursor.rightConstraintPct, a_cursor.topConstraintPct, a_cursor.bottomConstraintPct };
        }

        void setConstraints(RE::MenuCursor& a_cursor, const Constraints& a_values)
        {
            a_cursor.leftConstraintPct = a_values[0];
            a_cursor.rightConstraintPct = a_values[1];
            a_cursor.topConstraintPct = a_values[2];
            a_cursor.bottomConstraintPct = a_values[3];
        }

        // no constraint the engine sets is negative
        constexpr Constraints SENTINEL{ -3.0F, -3.0F, -3.0F, -3.0F };

        bool same(const Constraints& a_left, const Constraints& a_right)
        {
            return std::ranges::equal(a_left, a_right, [](const float a, const float b) {
                return common::fEqual(a, b);
            });
        }

        bool cleared(const Constraints& a_values)
        {
            return same(a_values, Constraints{});
        }

        bool constrained(const Constraints& a_values)
        {
            return !cleared(a_values) && std::ranges::all_of(a_values, [](const float a) {
                return a >= 0.0F && a <= 1.0F;
            });
        }

        std::string text(const Constraints& a_values)
        {
            return std::format("{:.3f} {:.3f} {:.3f} {:.3f}", a_values[0], a_values[1], a_values[2], a_values[3]);
        }

        // ---------------------------------------------------------------------------- ui-pip-cursor

        /**
         * UpdateCursorConstraint(false) clears MenuCursor's constraints on every runtime (flat ClearConstraints 1425074,
         * VR 0x219DF60). (true) constrains on VR always (its test at 0xC3544C is a stub that answers true) and on flat
         * only while a gamepad is in use (OG 0xC2163F); the constraints then come from the Pip-Boy's settings.
         */
        Step cursorStep(Context& ctx)
        {
            auto* cursor = RE::MenuCursor::GetSingleton();
            auto* manager = RE::PipboyManager::GetSingleton();
            if (!cursor || !manager) {
                return Step::fail("no menu cursor or no Pip-Boy manager");
            }
            const auto saved = constraints(*cursor);
            setConstraints(*cursor, SENTINEL);
            manager->UpdateCursorConstraint(false);
            const auto off = constraints(*cursor);
            setConstraints(*cursor, SENTINEL);
            manager->UpdateCursorConstraint(true);
            const auto on = constraints(*cursor);
            cursor->ClearConstraints();
            cursor->ConstrainForPipboy();
            const auto normal = constraints(*cursor);
            cursor->ConstrainForPipboyPA();
            const auto armor = constraints(*cursor);
            setConstraints(*cursor, saved);

            const bool gamepad = RE::BSInputDeviceManager::GetSingleton()->QUsingGamepad();
            const bool expectSet = REL::Module::IsVR() || gamepad;
            ctx.note("false", text(off));
            ctx.note("true", std::format("{} (gamepad {}; Pip-Boy set {}, power armor set {})", text(on), gamepad, same(on, normal), same(on, armor)));
            if (!cleared(off)) {
                return Step::fail("UpdateCursorConstraint(false) didn't clear the constraints");
            }
            if (expectSet ? !constrained(on) : !cleared(on)) {
                return Step::fail(std::format("UpdateCursorConstraint(true) {} the constraints", expectSet ? "didn't set" : "didn't clear"));
            }
            return Step::pass();
        }

        // ---------------------------------------------------------------------------- ui-pip-lower

        struct LowerState
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t lastSeen = 0;
            Constraints saved{};
            std::optional<std::string> wrong;
        };

        using LowerReason = RE::PipboyManager::LOWER_REASON;

        /**
         * The perk chart's flow in the open Pip-Boy: LowerPipboy(kPerkGrid) clears the cursor's constraints and opens
         * LevelUpMenu through ProcessLoweringReason (VR 0xC35321 -> 0xB5C920); RaisePipboy, a kPerkGrid lowering being
         * set, enables the Pip-Boy's renderer again (VR 0xC335D4) and ends the lowering at once (0xC3369C).
         */
        Step lowerStep(Context& ctx)
        {
            auto& state = ctx.state<LowerState>();
            auto* manager = RE::PipboyManager::GetSingleton();
            auto* cursor = RE::MenuCursor::GetSingleton();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                state.lastSeen = ctx.frame();
            };
            switch (state.phase) {
            case 0:
                if (RE::PowerArmor::PlayerInPowerArmor()) {
                    return Step::fail("the player is in power armor: the lowering takes the animation path there");
                }
                if (manager->loweringReason.get() != LowerReason::kNone || isOpen(LEVELUP_MENU)) {
                    return Step::fail("a lowering is in progress, or LevelUpMenu is open");
                }
                state.saved = constraints(*cursor);
                if (!isOpen(PIPBOY_MENU)) {
                    showPipboy();
                }
                enter(1);
                return Step::next();
            case 1:
                if (!isOpen(PIPBOY_MENU)) {
                    if (elapsed < WAIT) {
                        return Step::next();
                    }
                    return Step::fail("the Pip-Boy didn't open");
                }
                if (elapsed < 30) {
                    return Step::next();
                }
                setConstraints(*cursor, SENTINEL);
                manager->LowerPipboy(LowerReason::kPerkGrid);
                ctx.note("after LowerPipboy", std::format("reason {}, constraints {}", std::to_underlying(manager->loweringReason.get()), text(constraints(*cursor))));
                if (!cleared(constraints(*cursor))) {
                    state.wrong = "LowerPipboy didn't clear the cursor's constraints";
                } else if (manager->loweringReason.get() != LowerReason::kPerkGrid) {
                    state.wrong = "LowerPipboy didn't take the perk chart's lowering";
                }
                enter(2);
                return Step::next();
            case 2:
                if (!isOpen(LEVELUP_MENU)) {
                    if (elapsed < WAIT) {
                        return Step::next();
                    }
                    state.wrong = state.wrong.value_or("LowerPipboy(kPerkGrid) opened no LevelUpMenu");
                    manager->RaisePipboy();
                    enter(4);
                    return Step::next();
                }
                {
                    auto* renderer = RE::Interface3D::Renderer::GetByName(RE::BSFixedString(PIPBOY_MENU));
                    if (renderer) {
                        renderer->Disable();
                    }
                    setConstraints(*cursor, SENTINEL);
                    manager->RaisePipboy();
                    const bool enabled = renderer && renderer->enabled;
                    ctx.note("after RaisePipboy",
                        std::format("reason {}, raising {}, renderer {}, constraints {}",
                            std::to_underlying(manager->loweringReason.get()),
                            manager->pipboyRaising,
                            renderer ? (enabled ? "enabled" : "disabled") : "none",
                            text(constraints(*cursor))));
                    if (!state.wrong && (manager->loweringReason.get() != LowerReason::kNone || manager->pipboyRaising)) {
                        state.wrong = "RaisePipboy didn't end the perk chart's lowering";
                    } else if (!state.wrong && renderer && !enabled) {
                        state.wrong = "RaisePipboy didn't enable the Pip-Boy's renderer again";
                    } else if (!state.wrong && same(constraints(*cursor), SENTINEL)) {
                        state.wrong = "RaisePipboy didn't touch the cursor's constraints";
                    }
                }
                enter(3);
                return Step::next();
            case 3:
                if (!closing(LEVELUP_MENU, ctx.frame(), state.lastSeen)) {
                    return elapsed < WAIT ? Step::next() : Step::fail("LevelUpMenu didn't close");
                }
                enter(4);
                return Step::next();
            default:
                if (!closing(PIPBOY_MENU, ctx.frame(), state.lastSeen)) {
                    return elapsed < WAIT ? Step::next() : Step::fail("the Pip-Boy didn't close");
                }
                setConstraints(*cursor, state.saved);
                return state.wrong ? Step::fail(*state.wrong) : Step::pass();
            }
        }

        // ---------------------------------------------------------------------------- ui-pip-open

        struct WearState
        {
            std::uint32_t asked = 0;
            bool worn = false;
        };

        // runMenuScene keeps its own state in ctx.state: a scene probe's own state is a static, reset at step 0
        WearState g_openWear;

        Step openCheck(Context& ctx)
        {
            if (!re::isMenuSceneOwn(ctx)) {
                return Step::fail("the Pip-Boy was open before: close it first");
            }
            const auto* manager = RE::PipboyManager::GetSingleton();
            ctx.note("menuToOpen", manager->menuToOpen.c_str());
            return Step::pass("PlayPipboyOpenAnim(PipboyMenu) opened the Pip-Boy");
        }

        /**
         * PlayPipboyOpenAnim(PipboyMenu): flat plays the open animation through QueueShowPipboy; VR, the Pip-Boy worn,
         * opens the menu at once (0xC32840). Either way PipboyMenu opens.
         */
        Step openStep(Context& ctx)
        {
            if (ctx.step() == 0) {
                g_openWear = {};
            }
            if (!g_openWear.worn) {
                if (const auto wait = wearPipboy(ctx, g_openWear.asked)) {
                    return *wait;
                }
                g_openWear.worn = true;
            }
            return re::runMenuScene(ctx,
                { .menu = PIPBOY_MENU,
                    .open = [](Context&) -> std::optional<std::string> {
                        RE::PipboyManager::GetSingleton()->PlayPipboyOpenAnim(RE::BSFixedString(PIPBOY_MENU));
                        return std::nullopt;
                    },
                    .check = openCheck });
        }

        // ---------------------------------------------------------------------------- ui-pip-queue

        re::WatchSpec onOpenAnim()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1500318, 2225448, 0xC32FD0) };
            return { .binding = "PipboyManager::OnPipboyOpenAnim", .function = at.address(), .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        re::WatchSpec onOpenAnimFailed()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(702357, 2225449, 0xC33060) };
            return { .binding = "PipboyManager::OnPipboyOpenAnimFailed",
                .function = at.address(),
                .prologues = { "40534883EC30", "40534883EC20", "40534883EC20", "40534883EC30" } };
        }

        // the task QueueShowPipboy queues: type 0x65 at +0, the animation at +8 (VR 0xDAEF3B; unpacked at VR 0xDB351A)
        constexpr std::uint32_t SHOW_PIPBOY_TASK = 0x65;

        /**
         * The tasks the unpack watch saw while the probe ran, each read while its call ran: type, animation, thread and
         * frame. Kept by the probe itself: keepText's key (thread, frame, rcx, rdx) is the same for two tasks run from
         * the same stack slot in one frame (QueueShowPipboy runs its task at once on the main thread, VR 0xDAEFA9, from
         * its own stack), so a later task's text would replace the Pip-Boy's.
         */
        struct TaskLog
        {
            struct Task
            {
                std::uint32_t type = 0;
                std::uint32_t animation = 0;
                std::uint32_t thread = 0;
                std::uint64_t frame = 0;
            };

            std::mutex lock;
            std::vector<Task> tasks;
        };

        struct QueueState
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t lastSeen = 0;
            std::uint64_t queuedAt = 0;
            std::shared_ptr<TaskLog> log;
            std::optional<std::string> wrong;
        };

        /**
         * QueueShowPipboy(kActionPipboy) with PipboyMenu as the menu to open, as flat's PlayPipboyOpenAnim leaves it: the
         * task queue unpacks a task 0x65 with the animation (at once on the main thread, else from its buffer) and runs
         * PlayerControls::DoAction on it, then OnPipboyOpenAnim (the Pip-Boy opens) or OnPipboyOpenAnimFailed on the
         * manager. VR's engine never queues it; VR's PlayPipboyGenericOpenAnim (0xC32FAA) calls OnPipboyOpenAnim itself,
         * so a callback alone doesn't prove the task: the probe waits for the task.
         */
        Step queueStep(Context& ctx)
        {
            auto& state = ctx.state<QueueState>();
            const std::vector<re::WatchSpec> specs{ d_watch::TaskQueueInterface__TaskUnpackFunc(), onOpenAnim(), onOpenAnimFailed() };
            const auto watches = installAll(ctx, specs);
            auto* manager = RE::PipboyManager::GetSingleton();
            const auto anim = static_cast<std::uint32_t>(std::to_underlying(RE::DEFAULT_OBJECT::kActionPipboy));
            const auto elapsed = ctx.frame() - state.since;
            switch (state.phase) {
            case 0:
                if (isOpen(PIPBOY_MENU) || manager->pipboyOpening) {
                    return Step::fail("the Pip-Boy is open or opening: close it first");
                }
                for (auto* watch : watches) {
                    if (!watch->written()) {
                        return Step::fail(std::format("no hook: {}", watch->failure()));
                    }
                    watch->clear();
                }
                state.log = std::make_shared<TaskLog>();
                watches[0]->setAfter([log = state.log](const re::WatchCall& a_call) {
                    TaskLog::Task task{ .type = REL::guarded_read<std::uint32_t>(a_call.args[0]).value_or(0),
                        .animation = REL::guarded_read<std::uint32_t>(a_call.args[0] + 8).value_or(0),
                        .thread = a_call.thread,
                        .frame = a_call.frame };
                    const std::scoped_lock lock(log->lock);
                    if (log->tasks.size() < 256) {
                        log->tasks.push_back(task);
                    }
                });
                ctx.note("before",
                    std::format("lowering {}, raising {}, menuToOpen '{}', Pip-Boy worn {}",
                        std::to_underlying(manager->loweringReason.get()),
                        manager->pipboyRaising,
                        manager->menuToOpen.c_str(),
                        pipboyWorn()));
                manager->menuToOpen = RE::BSFixedString(PIPBOY_MENU);
                state.queuedAt = re::frameCount();
                RE::TaskQueueInterface::GetSingleton()->QueueShowPipboy(RE::DEFAULT_OBJECT::kActionPipboy);
                state.phase = 1;
                state.since = ctx.frame();
                return Step::next();
            case 1: {
                std::vector<TaskLog::Task> tasks;
                {
                    const std::scoped_lock lock(state.log->lock);
                    tasks = state.log->tasks;
                }
                const auto mine = std::ranges::find_if(tasks, [&](const TaskLog::Task& a_task) {
                    return a_task.type == SHOW_PIPBOY_TASK && a_task.animation == anim;
                });
                const auto callbacks = watches[1]->calls() + watches[2]->calls();
                if ((mine == tasks.end() || callbacks == 0) && elapsed < 300) {
                    return Step::next();
                }
                std::string seen;
                for (const auto& task : tasks) {
                    seen += std::format("{}{:#x} {:#x} (frame +{}{})",
                        seen.empty() ? "" : ", ",
                        task.type,
                        task.animation,
                        task.frame - state.queuedAt,
                        task.thread == ::GetCurrentThreadId() ? "" : ", another thread");
                }
                ctx.note("unpacked", std::format("{} tasks: {}", tasks.size(), seen.empty() ? "none" : seen));
                const auto* ran = watches[1]->calls() ? watches[1] : watches[2];
                const auto calls = ran->recent();
                ctx.note("then",
                    callbacks == 0 ? std::string("no callback")
                                   : std::format("{} (frame +{})",
                                         watches[1]->calls() ? "OnPipboyOpenAnim" : "OnPipboyOpenAnimFailed",
                                         calls.empty() ? 0 : calls.back().frame - state.queuedAt));
                if (mine == tasks.end()) {
                    state.wrong = callbacks ? "the task queue unpacked no task 0x65 with kActionPipboy, though a Pip-Boy open callback ran (another open path)"
                                            : "the task queue unpacked no task 0x65 with kActionPipboy";
                } else if (calls.empty() || calls.back().args[0] != reinterpret_cast<std::uint64_t>(manager)) {
                    state.wrong = "the task's callback didn't run on the Pip-Boy manager";
                }
                state.phase = 2;
                state.since = ctx.frame();
                state.lastSeen = ctx.frame();
                return Step::next();
            }
            default:
                // a success opens PipboyMenu a few frames on: close it again
                if (elapsed < 120 && !isOpen(PIPBOY_MENU)) {
                    return Step::next();
                }
                if (!closing(PIPBOY_MENU, ctx.frame(), state.lastSeen)) {
                    return elapsed < WAIT ? Step::next() : Step::fail("the Pip-Boy didn't close");
                }
                if (!isOpen(PIPBOY_MENU) && !manager->pipboyOpening) {
                    manager->menuToOpen = RE::BSFixedString("");
                }
                watches[0]->setAfter({});
                return state.wrong ? Step::fail(*state.wrong) : Step::pass();
            }
        }

        // ---------------------------------------------------------------------------- ui-pip-terminal

        /**
         * The first terminal holotape of the game's data (a BGSNote of type kTerminal) and its terminal.
         */
        std::pair<RE::BGSNote*, RE::BGSTerminal*> terminalHolotape()
        {
            for (auto* note : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>()) {
                if (note && note->type == RE::BGSNote::NOTE_TYPE::kTerminal) {
                    if (auto* terminal = note->GetNoteTerminal()) {
                        return { note, terminal };
                    }
                }
            }
            return { nullptr, nullptr };
        }

        struct TerminalState
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t lastSeen = 0;
            std::uint32_t asked = 0;
            const char* opened = nullptr;
            std::uint8_t flag1A = 0;
            std::vector<std::string> wrong;
        };

        /**
         * Which of the menus a terminal opens is open: TerminalMenu, the Pip-Boy, or none.
         */
        const char* terminalMenuOpen()
        {
            for (const auto* menu : { TERMINAL_MENU, PIPBOY_MENU }) {
                if (isOpen(menu)) {
                    return menu;
                }
            }
            return nullptr;
        }

        /**
         * A terminal holotape of Fallout4.esm. VR: LoadTerminalHolotape with the Pip-Boy down shows the terminal as
         * TerminalMenu (BGSTerminal::Show, VR 0xC33D18). Then PlayPipboyOpenTerminalAnim, which keeps the terminal to
         * load and opens the Pip-Boy for it: a terminal menu opens.
         */
        Step terminalStep(Context& ctx)
        {
            auto& state = ctx.state<TerminalState>();
            auto* manager = RE::PipboyManager::GetSingleton();
            const auto [note, terminal] = terminalHolotape();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
                state.lastSeen = ctx.frame();
            };
            switch (state.phase) {
            case 0:
                if (!terminal) {
                    return Step::fail("no terminal holotape in the game's data");
                }
                if (terminalMenuOpen()) {
                    return Step::fail("TerminalMenu or the Pip-Boy is open: close it first");
                }
                ctx.note("holotape", std::format("{:08X}, terminal {:08X}", note->GetFormID(), terminal->GetFormID()));
#ifdef ENABLE_FALLOUT_VR
                // VR 0xC33D3A sets the manager's byte +0x1A, which the open paths read: put back at the end
                state.flag1A = *reinterpret_cast<std::uint8_t*>(reinterpret_cast<std::uintptr_t>(manager) + 0x1A);
                manager->LoadTerminalHolotape(terminal);
                enter(1);
#else
                enter(3);
#endif
                return Step::next();
            case 1:
                if (!isOpen(TERMINAL_MENU)) {
                    if (elapsed < WAIT) {
                        return Step::next();
                    }
                    state.wrong.emplace_back("LoadTerminalHolotape opened no TerminalMenu");
                    enter(3);
                    return Step::next();
                }
                ctx.note("LoadTerminalHolotape", std::format("TerminalMenu opened after {} frames", elapsed));
                enter(2);
                return Step::next();
            case 2:
                if (!closing(TERMINAL_MENU, ctx.frame(), state.lastSeen)) {
                    return elapsed < WAIT ? Step::next() : Step::fail("TerminalMenu didn't close");
                }
                enter(3);
                return Step::next();
            case 3:
                if (const auto wait = wearPipboy(ctx, state.asked)) {
                    if (wait->outcome == Step::Outcome::Next) {
                        return *wait;
                    }
                    state.wrong.emplace_back(wait->message);
                    enter(6);
                    return Step::next();
                }
                manager->PlayPipboyOpenTerminalAnim(terminal);
                enter(4);
                return Step::next();
            case 4:
                if (const auto* menu = terminalMenuOpen()) {
                    state.opened = menu;
                    ctx.note("PlayPipboyOpenTerminalAnim", std::format("{} opened after {} frames", menu, elapsed));
                    enter(5);
                    return Step::next();
                }
                if (elapsed < WAIT) {
                    return Step::next();
                }
                state.wrong.emplace_back("PlayPipboyOpenTerminalAnim opened neither TerminalMenu nor the Pip-Boy");
                enter(6);
                return Step::next();
            case 5:
                // a terminal on the Pip-Boy's screen may show TerminalMenu over the Pip-Boy: close what is open
                if (const auto* menu = terminalMenuOpen(); menu && !closing(menu, ctx.frame(), state.lastSeen)) {
                    return elapsed < WAIT * 2 ? Step::next() : Step::fail("the terminal's menus didn't close");
                }
                if (ctx.frame() - state.lastSeen < 60) {
                    return Step::next();
                }
                enter(6);
                return Step::next();
            default:
#ifdef ENABLE_FALLOUT_VR
                *reinterpret_cast<std::uint8_t*>(reinterpret_cast<std::uintptr_t>(manager) + 0x1A) = state.flag1A;
#endif
                if (!state.wrong.empty()) {
                    std::string all;
                    for (const auto& line : state.wrong) {
                        all += (all.empty() ? "" : "; ") + line;
                    }
                    return Step::fail(all);
                }
                return Step::pass();
            }
        }

        // ---------------------------------------------------------------------------- ui-holotape-terminal

        /**
         * The first program holotape of the game's data (a BGSNote of type kProgram) and its program file.
         */
        RE::BGSNote* programHolotape()
        {
            for (auto* note : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSNote>()) {
                if (note && note->type == RE::BGSNote::NOTE_TYPE::kProgram && !note->programFile.empty()) {
                    return note;
                }
            }
            return nullptr;
        }

        Step holotapeCheck(Context& ctx)
        {
            if (!re::isMenuSceneOwn(ctx)) {
                return Step::fail("TerminalHolotapeMenu was open before: close it first");
            }
            const auto menu = RE::UI::GetSingleton()->GetMenu(TERMINAL_HOLOTAPE_MENU);
            const auto name = className(menu.get());
            ctx.note("menu", std::format("{}; TerminalMenu open {}, HolotapeMenu open {}", name, isOpen(TERMINAL_MENU), isOpen(HOLOTAPE_MENU)));
            return name == "TerminalHolotapeMenu" ? Step::pass() : Step::fail(std::format("the open TerminalHolotapeMenu is a {}", name));
        }

        /**
         * ShowHolotapeInTerminal(program file) keeps the path for the menu and shows TerminalHolotapeMenu (VR 0xB8E349
         * with the name from VR 0x20D4EC0, OG 1437126: "TerminalHolotapeMenu"), whose constructor loads the program's movie.
         */
        Step holotapeStep(Context& ctx)
        {
            return re::runMenuScene(ctx,
                { .menu = TERMINAL_HOLOTAPE_MENU,
                    .open = [](Context& a_ctx) -> std::optional<std::string> {
                        auto* note = programHolotape();
                        if (!note) {
                            return "no program holotape in the game's data";
                        }
                        a_ctx.note("holotape", std::format("{:08X} {}", note->GetFormID(), note->programFile.c_str()));
                        RE::HolotapeMenu::ShowHolotapeInTerminal(note->programFile);
                        return std::nullopt;
                    },
                    .check = holotapeCheck });
        }

        // ---------------------------------------------------------------------------- ui-pa-pipboy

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

        /**
         * The Papyrus exit the console runs: Actor.SwitchToPowerArmor(None) (VR 0x14109C0) checks IsExitLocationClear,
         * then SwitchFromPowerArmorStart, whose player branch is VR's own immediate exit (VR 0xF01020) and flat's
         * animated one. SwitchFromPowerArmorFurnitureLoaded is only the frame's side of an exit: for a high-process
         * actor (the player) it moves the armor into the frame, and its callers (HandleLeaveHigh, VR 0x9BF582) remove
         * ExtraPowerArmor themselves, so alone it leaves the player in power armor.
         */
        void requestExit()
        {
            RE::Console::ExecuteCommand(R"(player.cf "Actor.SwitchToPowerArmor" none)");
        }

        /**
         * The player's ExtraPowerArmor as the engine reads it: its state byte (7 without one) and whether its frame
         * handle is set, with whether the actor's animation graph preload is there (FurnitureLoaded waits on it).
         */
        std::string armorText(RE::Actor& a_actor)
        {
            auto* extra = a_actor.extraList.get();
            if (!extra) {
                return "no extra data";
            }
            RE::ObjectRefHandle frame;
            const bool handle = extra->GetPowerArmorHandle(frame);
            return std::format("state {}, frame handle {}, anim graph preload {}",
                static_cast<int>(extra->GetPowerArmorState()),
                handle ? "set" : "none",
                extra->HasType(RE::EXTRA_DATA_TYPE::kAnimGraphPreload));
        }

        struct ArmorState
        {
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            RE::ObjectRefHandle frame;
            std::vector<std::string> wrong;
        };

        /**
         * The player in a frame of the probe's own: ShowPipboyPAGeometry shows the power armor's Pip-Boy glass, read
         * back through the node's own flags, and HidePipboyPAGeometry culls it again (flat OG 0x127AAFA / 0x127ABCA, VR
         * 0x12FD84A / 0x12FD87A, slot 0x2D / 0x30). Flat loads the glass with the power armor HUD (UpdatePowerArmorHUD
         * OG 1511766 -> 1387516); VR only when the glass is first shown (ShowPipboyPAGeometry -> 0x12FDD50, which loads
         * PADashPipboyScreen.nif and attaches it). The player leaves through the Papyrus exit; the frame is deleted.
         */
        Step armorStep(Context& ctx)
        {
            auto& state = ctx.state<ArmorState>();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto elapsed = ctx.frame() - state.since;
            const auto enter = [&](const std::uint32_t a_phase) {
                state.phase = a_phase;
                state.since = ctx.frame();
            };
            const auto frameRef = [&] {
                return state.frame ? state.frame.get() : RE::NiPointer<RE::TESObjectREFR>();
            };
            switch (state.phase) {
            case 0: {
                if (RE::PowerArmor::PlayerInPowerArmor()) {
                    return Step::fail("the player is in power armor already");
                }
                auto* frame = findFrame();
                if (!frame) {
                    return Step::fail("no power armor frame in the game's data");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 150.0F;
                position.y += std::cos(player->data.angle.z) * 150.0F;
                state.frame = game::placeInWorld(*frame, position, player->data.angle.z + std::numbers::pi_v<float>);
                if (const auto reference = frameRef()) {
                    ctx.ownRef(reference->GetFormID());
                } else {
                    return Step::fail("the frame wasn't placed");
                }
                enter(1);
                return Step::next();
            }
            case 1:
                if (const auto reference = frameRef(); !reference || !reference->Get3D()) {
                    return elapsed < 300 ? Step::next() : Step::fail("the frame's 3D didn't load");
                }
                RE::PowerArmor::SwitchToPowerArmor(*player, frameRef().get(), false);
                enter(2);
                return Step::next();
            case 2: {
                auto* geometry = RE::PowerArmorGeometry::GetSingleton();
                const bool in = RE::PowerArmor::PlayerInPowerArmor();
                // VR loads the glass in ShowPipboyPAGeometry itself: wait for it on flat only
                const bool glassReady = REL::Module::IsVR() || (geometry && geometry->pipboyPAGlass);
                if (!in || !geometry || !glassReady) {
                    if (elapsed < 600) {
                        return Step::next();
                    }
                    ctx.note("power armor", armorText(*player));
                    state.wrong.push_back(std::format("in power armor {}, PowerArmorGeometry {}, the Pip-Boy glass {} after 600 frames",
                        in,
                        geometry ? "there" : "none",
                        geometry && geometry->pipboyPAGlass ? "loaded" : "not loaded"));
                    enter(4);
                    return Step::next();
                }
                if (elapsed < 60) {
                    return Step::next();
                }
                ctx.note("power armor", armorText(*player));
                const bool loadedBefore = geometry->pipboyPAGlass != nullptr;
                if (loadedBefore) {
                    geometry->pipboyPAGlass->SetAppCulled(true);
                }
                geometry->ShowPipboyPAGeometry();
                auto* glass = geometry->pipboyPAGlass.get();
                const bool shown = glass && !glass->GetAppCulled();
                const bool attached = glass && glass->parent != nullptr;
#ifdef ENABLE_FALLOUT_VR
                ctx.note("pipboyScreenShown", std::format("{}", geometry->pipboyScreenShown));
#endif
                geometry->HidePipboyPAGeometry();
                const bool hidden = glass && glass->GetAppCulled();
                ctx.note("glass",
                    std::format("loaded before Show {} (culled by the probe), after Show: {}, culled {}, attached {}; after Hide culled {}",
                        loadedBefore,
                        glass ? className(glass) : "none",
                        glass ? std::format("{}", !shown) : "-",
                        attached,
                        hidden));
                if (!glass) {
                    state.wrong.emplace_back("ShowPipboyPAGeometry left no Pip-Boy glass");
                } else if (!shown) {
                    state.wrong.emplace_back("ShowPipboyPAGeometry left the Pip-Boy glass culled");
                } else if (!attached && REL::Module::IsVR()) {
                    // VR's Show attaches the glass it loads (0x12FD82F); flat's only unculls the one the power armor HUD
                    // keeps (OG 0x127AAFA), which needn't be in the scene while no HUD shows it
                    state.wrong.emplace_back("the Pip-Boy glass isn't in the scene after ShowPipboyPAGeometry");
                } else if (!hidden) {
                    state.wrong.emplace_back("HidePipboyPAGeometry didn't cull the Pip-Boy glass");
                }
                enter(4);
                return Step::next();
            }
            case 4:
                // the exit is fail-safe: asked again every 300 frames (a second ask while one runs does nothing)
                if (RE::PowerArmor::PlayerInPowerArmor()) {
                    if (elapsed % 300 == 0) {
                        requestExit();
                    }
                    if (elapsed < 900) {
                        return Step::next();
                    }
                    ctx.note("power armor at the end", armorText(*player));
                    state.wrong.emplace_back("the player is still in power armor 900 frames after the Papyrus exit");
                    enter(5);
                    return Step::next();
                }
                ctx.note("left power armor", std::format("{} frames after the Papyrus exit", elapsed));
                enter(5);
                return Step::next();
            default: {
                if (elapsed < 60) {
                    return Step::next();
                }
                // the Pip-Boy can stay up on VR after this (a coc with PipboyMenu open hung in LoadingMenu): lower it the
                // way S1/small-menus does, the menu first, then the manager VR keeps active
                auto* pipboy = RE::PipboyManager::GetSingleton();
                const bool menuOpen = RE::UI::GetSingleton()->GetMenuOpen(RE::PipboyMenu::MENU_NAME);
                if ((menuOpen || (pipboy && pipboy->QPipboyActive())) && elapsed < 960) {
                    if (elapsed % 60 == 1) {
                        if (menuOpen) {
#ifdef ENABLE_FALLOUT_VR
                            RE::UIMessageQueue::GetSingleton()->AddMessage(RE::PipboyMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide);
#else
                            pipboy->PlayPipboyCloseAnim(true);
#endif
                        } else {
                            pipboy->OnPipboyClosed();
                        }
                    }
                    return Step::next();
                }
                ctx.note("Pip-Boy at the end", std::format("menu open {}, active {}", menuOpen, pipboy && pipboy->QPipboyActive()));
                if (const auto reference = frameRef()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
                std::string all;
                for (const auto& line : state.wrong) {
                    all += (all.empty() ? "" : "; ") + line;
                }
                return all.empty() ? Step::pass() : Step::fail(all);
            }
            }
        }

        // ---------------------------------------------------------------------------- ui-hud-rollover-buttons

        /**
         * The HUD's rollover: flat's among HUDMenu's components; VR's primary wand's in the world-space menu
         * WSInteractRolloverPrimary (VR 0xC76D50 allocates it and keeps the pointer), found by RTTI.
         */
        RE::HUDRollover* hudRollover(Context& ctx)
        {
            const auto* ui = RE::UI::GetSingleton();
#ifdef ENABLE_FALLOUT_VR
            for (const auto& menu : ui->menuStack) {
                if (!menu || className(menu.get()) != "WSInteractRolloverPrimary") {
                    continue;
                }
                const auto* words = reinterpret_cast<const std::uintptr_t*>(menu.get());
                for (std::size_t i = 1; i < 0x100; ++i) {
                    const auto* candidate = reinterpret_cast<const void*>(words[i]);
                    if (candidate && words[i] > 0x10000 && className(candidate) == "HUDPrimaryWandRollover") {
                        ctx.note("found", std::format("WSInteractRolloverPrimary + {:#x}", i * 8));
                        return static_cast<RE::HUDRollover*>(const_cast<void*>(candidate));
                    }
                }
            }
#else
            const auto menu = ui->GetMenu(RE::HUDMenu::MENU_NAME);
            if (auto* hud = static_cast<RE::HUDMenu*>(menu.get())) {
                for (auto& object : hud->hudObjects) {
                    if (object && className(object.get()) == "HUDRollover") {
                        return static_cast<RE::HUDRollover*>(object.get());
                    }
                }
            }
#endif
            (void)ctx;
            return nullptr;
        }

        /**
         * A button's flash object: the BSGFxObject (a GFx::Value) its bytes start with.
         */
        RE::Scaleform::GFx::Value& buttonObject(std::byte* a_button)
        {
            return *reinterpret_cast<RE::Scaleform::GFx::Value*>(a_button);
        }

        std::string buttonText(RE::Scaleform::GFx::Value& a_button)
        {
            RE::Scaleform::GFx::Value text;
            return a_button.GetMember("ButtonText", &text) && text.IsString() ? std::string(text.GetString()) : std::string("(none)");
        }

        std::optional<bool> buttonVisible(RE::Scaleform::GFx::Value& a_button)
        {
            RE::Scaleform::GFx::Value visible;
            return a_button.GetMember("ButtonVisible", &visible) && visible.IsBoolean() ? std::optional<bool>(visible.GetBoolean()) : std::nullopt;
        }

        /**
         * ShowActivateButton / ShowPlayHolotapeButton set their button's ButtonVisible and ButtonText on its flash object
         * (BSGFxObject::SetMemberBool / SetMemberString, OG 0xAB1CB9 / 0xAB1CD1): read back from the ActionScript object.
         * VR shows the center button instead when its setting says so (0xAB762A), with the same text.
         */
        Step rolloverStep(Context& ctx)
        {
            auto* rollover = hudRollover(ctx);
            if (!rollover) {
                return Step::fail("no HUD rollover found");
            }
            auto& activate = buttonObject(rollover->activateButton);
            auto& play = buttonObject(rollover->playHolotapeButton);
            if (!activate.IsObject() || !play.IsObject()) {
                return Step::fail("the rollover's buttons have no flash object yet");
            }
            constexpr const char* ACTIVATE = "R13 activate";
            constexpr const char* PLAY = "R13 play";
            rollover->ShowActivateButton(ACTIVATE);
            const auto activateText = buttonText(activate);
            const auto activateShown = buttonVisible(activate);
            rollover->ShowPlayHolotapeButton(PLAY);
            const auto playText = buttonText(play);
            const auto playShown = buttonVisible(play);
            std::optional<std::string> wrong;
#ifdef ENABLE_FALLOUT_VR
            auto& center = buttonObject(rollover->activateCenterButton);
            const auto centerText = center.IsObject() ? buttonText(center) : std::string("(no object)");
            const auto centerShown = center.IsObject() ? buttonVisible(center) : std::nullopt;
            ctx.note("center button", std::format("'{}', visible {}", centerText, centerShown ? std::to_string(*centerShown) : "?"));
            if (centerText != ACTIVATE || !centerShown || !activateShown || *centerShown == *activateShown) {
                wrong = "ShowActivateButton didn't give both activate buttons the text and show exactly one";
            }
#else
            if (!activateShown || !*activateShown) {
                wrong = "ShowActivateButton didn't show the activate button";
            }
#endif
            rollover->HideRollover();
            ctx.note("activate button", std::format("'{}', visible {}", activateText, activateShown ? std::to_string(*activateShown) : "?"));
            ctx.note("play button", std::format("'{}', visible {}", playText, playShown ? std::to_string(*playShown) : "?"));
            if (activateText != ACTIVATE) {
                wrong = "the activate button's ButtonText isn't the text ShowActivateButton was given";
            } else if (playText != PLAY || !playShown || !*playShown) {
                wrong = "ShowPlayHolotapeButton didn't show the play button with its text";
            }
            return wrong ? Step::fail(*wrong) : Step::pass();
        }

        // ---------------------------------------------------------------------------- ui-quick-container-rows

        /**
         * HUDDataModel's quick container model, in place: flat inside the rollover model at +0x18 (OG 159326 makes it
         * at +0x20 of that), VR at +0x9B0 (VR 216459 0xA552F2). Its own fields: the container's handle (flat +0x208,
         * VR +0x2E0: the item list's), the first shown row, the selected row and the item count (flat +0x270 / +0x274 /
         * +0x278, VR +0x348 / +0x34C / +0x350), read by AddItemRows (OG 0xA92064 .. 0xA92128, VR 0xA948E4 .. 0xA949A8).
         */
        struct QuickModel
        {
            RE::HUDQuickContainerDataModel* model = nullptr;
            std::uint32_t* handle = nullptr;
            std::array<std::int32_t*, 3> rows{};
        };

        QuickModel quickModel()
        {
            auto* data = RE::HUDDataModel::GetSingleton();
            if (!data) {
                return {};
            }
            const auto base = reinterpret_cast<std::uintptr_t>(data) + (REL::Module::IsVR() ? 0x9B0 : 0x38);
            auto* model = reinterpret_cast<RE::HUDQuickContainerDataModel*>(base);
            const std::uintptr_t handle = REL::Module::IsVR() ? 0x2E0 : 0x208;
            const std::uintptr_t rows = REL::Module::IsVR() ? 0x348 : 0x270;
            return { model,
                reinterpret_cast<std::uint32_t*>(base + handle),
                { reinterpret_cast<std::int32_t*>(base + rows), reinterpret_cast<std::int32_t*>(base + rows + 4), reinterpret_cast<std::int32_t*>(base + rows + 8) } };
        }

        /**
         * The model's item list (flat +0x1B0, VR +0x288; its handle is the model's +0x208 / +0x2E0) is rebuilt from the
         * container's inventory only while its byte +0x78 (+0x228 / +0x300) is set. AddItemRows reads that list, never
         * the container: an item list that wasn't rebuilt gives no rows.
         */
        std::uint8_t* listDirty(const QuickModel& a_quick)
        {
            return reinterpret_cast<std::uint8_t*>(reinterpret_cast<std::uintptr_t>(a_quick.model) + (REL::Module::IsVR() ? 0x300 : 0x228));
        }

        /**
         * The engine's own update of the model's container (OG 1259532, NG and AE 2221646, VR 0xA946A0 by IDMatch; the
         * HUD's per-frame update OG 352670 calls it): a handle other than the list's takes it and marks the list, which
         * is then rebuilt from the container's inventory unless a_keep is set.
         */
        void updateQuickContainer(RE::HUDQuickContainerDataModel* a_model, const RE::ObjectRefHandle& a_handle, const bool a_keep)
        {
            using func_t = void (*)(RE::HUDQuickContainerDataModel*, const RE::ObjectRefHandle&, bool);
            static const REL::Relocation<func_t> func{ REL::VariantID(1259532, 2221646, 0xA946A0) };
            func(a_model, a_handle, a_keep);
        }

        struct QuickState
        {
            RE::ObjectRefHandle box;
            std::uint32_t placedAt = 0;
        };

        /**
         * A toolbox of the probe's own with three stacks given to the quick container model by the engine's own update:
         * AddItemRows gives a row per stack, with the stack's name and count. The model's container is put back the
         * same way (the list rebuilt from it, or emptied), so no row keeps the toolbox's items once it is deleted.
         */
        Step quickStep(Context& ctx)
        {
            auto& state = ctx.state<QuickState>();
            const auto boxRef = [&] {
                return state.box ? state.box.get() : RE::NiPointer<RE::TESObjectREFR>();
            };
            const auto finish = [&](Step a_outcome) {
                if (const auto reference = boxRef()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
                return a_outcome;
            };
            const auto quick = quickModel();
            if (!quick.model || className(quick.model) != "HUDQuickContainerDataModel") {
                return finish(Step::fail(std::format("HUDDataModel's quick container model is a {}", className(quick.model))));
            }

            const struct
            {
                RE::TESFormID id;
                std::int32_t count;
            } stacks[]{ { PISTOL, 1 }, { STIMPAK, 3 }, { AMMO_10MM, 7 } };

            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                const auto* player = RE::PlayerCharacter::GetSingleton();
                if (!base) {
                    return Step::fail("no toolbox base");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 150.0F;
                position.y += std::cos(player->data.angle.z) * 150.0F;
                state.box = game::placeInWorld(*base, position, 0.0F);
                const auto reference = boxRef();
                if (!reference) {
                    return Step::fail("the toolbox wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                for (const auto& stack : stacks) {
                    if (auto* item = RE::TESForm::GetFormByID<RE::TESBoundObject>(stack.id)) {
                        reference->AddObjectToContainer(item, nullptr, stack.count, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                    }
                }
                return Step::next();
            }
            if (ctx.step() < 10) {
                return Step::next();
            }
            const auto reference = boxRef();
            if (!reference) {
                return Step::fail("the toolbox is gone");
            }
            const auto savedHandle = *quick.handle;
            const std::array<std::int32_t, 3> savedRows{ *quick.rows[0], *quick.rows[1], *quick.rows[2] };
            updateQuickContainer(quick.model, state.box, false);
            const bool taken = *quick.handle == state.box.native_handle();
            const bool rebuilt = *listDirty(quick) == 0;
            *quick.rows[0] = 0;
            *quick.rows[1] = 0;
            RE::QuickContainerStateData data{};
            quick.model->AddItemRows(data);
            const auto counted = *quick.rows[2];
            // back: the saved handle in the list, marked, and the same update rebuilds the list from it (or empties it)
            *quick.handle = savedHandle;
            *listDirty(quick) = 1;
            updateQuickContainer(quick.model, RE::ObjectRefHandle(savedHandle), false);
            for (std::size_t i = 0; i < savedRows.size(); ++i) {
                *quick.rows[i] = savedRows[i];
            }
            ctx.note("update",
                std::format("handle {:#x} -> the toolbox's {:#x}: taken {}, list rebuilt {}; back to {:#x}",
                    savedHandle,
                    state.box.native_handle(),
                    taken,
                    rebuilt,
                    *quick.handle));
            std::string rows;
            for (const auto& row : data.itemData) {
                rows += std::format("{}'{}' x{}", rows.empty() ? "" : ", ", row.itemName.c_str(), row.itemCount);
            }
            ctx.note("rows", rows);
            ctx.note("items counted", std::to_string(counted));
            for (const auto& stack : stacks) {
                const auto* item = RE::TESForm::GetFormByID(stack.id);
                const auto name = item ? RE::TESFullName::GetFullName(*item) : std::string_view{};
                // the box's own count of the item, which can be more than the probe gave (the toolbox's base lists some)
                std::uint32_t held = 0;
                if (const auto* object = RE::TESForm::GetFormByID<RE::TESBoundObject>(stack.id)) {
                    for (const auto& one : game::getInventoryStacks(*reference, *object)) {
                        held += one.count;
                    }
                }
                // a weapon's row carries its instance name, which holds the base's name ("[10mm] 10mm Pistol" for "10mm"
                // with a sorting mod's tags on the VR install)
                const bool found = std::ranges::any_of(data.itemData, [&](const auto& a_row) {
                    const std::string_view row = a_row.itemName.c_str() ? a_row.itemName.c_str() : "";
                    return (row == name || (!name.empty() && row.contains(name))) && a_row.itemCount == held;
                });
                if (!found) {
                    return finish(Step::fail(std::format("no row '{}' x{} (the probe gave {})", name, held, stack.count)));
                }
            }
            if (data.itemData.size() != std::size(stacks) || counted != static_cast<std::int32_t>(std::size(stacks))) {
                return finish(Step::fail(std::format("{} rows and {} items counted for {} stacks", data.itemData.size(), counted, std::size(stacks))));
            }
            return finish(Step::pass());
        }

        // ---------------------------------------------------------------------------- ui-menu-code

        /**
         * The movie's memory heap's owner thread: MemoryHeap::AssignToCurrentThread stores it at +0x28 (OG 10379,
         * NG/AE 2287354, VR 0x2198701).
         */
        std::uint64_t heapThread(RE::Scaleform::GFx::Movie& a_movie)
        {
            auto* heap = a_movie.GetHeap();
            return heap ? REL::guarded_read<std::uint64_t>(reinterpret_cast<std::uintptr_t>(heap) + 0x28).value_or(0) : 0;
        }

        /**
         * SetCaptureThreadID from another thread and then from the game's: the movie's heap belongs to each in turn.
         */
        std::optional<std::string> checkCaptureThread(Context& ctx, RE::IMenu& a_menu, RE::Scaleform::GFx::Movie& a_movie)
        {
            const auto before = heapThread(a_movie);
            std::uint64_t worker = 0;
            std::uint64_t seen = 0;
            std::thread([&] {
                worker = ::GetCurrentThreadId();
                a_menu.SetCaptureThreadID();
                seen = heapThread(a_movie);
            }).join();
            a_menu.SetCaptureThreadID();
            const auto game = heapThread(a_movie);
            ctx.note("heap thread", std::format("{} before, {} from thread {}, {} from the game's {}", before, seen, worker, game, ::GetCurrentThreadId()));
            if (seen != worker) {
                return "SetCaptureThreadID from a thread didn't give the movie's heap to it";
            }
            if (game != ::GetCurrentThreadId()) {
                return "SetCaptureThreadID from the game's thread didn't give the heap back";
            }
            return std::nullopt;
        }

        /**
         * ReleaseMenuCodeObject on a code object of the probe's own, put in menuObj's place for the call (the engine
         * calls it on no menu: no caller on OG or VR): its BGSCodeObj, which RegisterCodeObject filled, is undefined
         * after (UnregisterCodeObject, VR 0x219911D), and menuObj is cleared. The menu's own code object goes back.
         */
        std::optional<std::string> checkReleaseCodeObject(Context& ctx, RE::IMenu& a_menu, RE::Scaleform::GFx::Movie& a_movie)
        {
            using Value = RE::Scaleform::GFx::Value;
            Value object;
            Value codeObj;
            a_movie.CreateObject(&object);
            a_movie.CreateObject(&codeObj);
            object.SetMember("BGSCodeObj", codeObj);
            a_menu.RegisterCodeObject(a_movie, object);
            Value code;
            if (!object.GetMember("BGSCodeObj", &code) || !code.IsObject() || !code.HasMember("DoQuicksave")) {
                return "RegisterCodeObject mapped no PauseMenu function onto the probe's object";
            }
            // the menu's own code object, moved aside byte for byte: no reference is taken or dropped
            alignas(Value) std::array<std::byte, sizeof(Value)> own{};
            std::memcpy(own.data(), &a_menu.menuObj, sizeof(Value));
            new (&a_menu.menuObj) Value(object);
            a_menu.ReleaseMenuCodeObject();
            const bool cleared = a_menu.menuObj.IsUndefined();
            std::memcpy(&a_menu.menuObj, own.data(), sizeof(Value));
            Value after;
            const bool gone = !object.GetMember("BGSCodeObj", &after) || after.IsUndefined();
            ctx.note("code object", std::format("menuObj cleared {}, BGSCodeObj gone {}", cleared, gone));
            if (!gone) {
                return "the object's BGSCodeObj is still set after ReleaseMenuCodeObject";
            }
            return cleared ? std::nullopt : std::optional<std::string>("menuObj isn't undefined after ReleaseMenuCodeObject");
        }

        Step menuCodeCheck(Context& ctx)
        {
            auto menu = RE::UI::GetSingleton()->GetMenu("PauseMenu");
            if (!menu || !menu->uiMovie) {
                return Step::fail("PauseMenu has no movie");
            }
            const auto why = firstOf({ checkCaptureThread(ctx, *menu, *menu->uiMovie), checkReleaseCodeObject(ctx, *menu, *menu->uiMovie) });
            return why ? Step::fail(*why) : Step::pass();
        }

        Step menuCodeStep(Context& ctx)
        {
            return re::runMenuScene(ctx,
                { .menu = "PauseMenu",
                    .open =
                        [](Context&) {
                            return re::showMenu("PauseMenu");
                        },
                    .check = menuCodeCheck });
        }

        // ---------------------------------------------------------------------------- ui-console-displayref

        re::WatchSpec debugTextPrint()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1404170, 2287592, 0x21A55F0) };
            return { .binding = "DebugText::Print", .function = at.address(), .prologues = { "488BC448895808", "488BC448895818", "488BC448895818", "488BC448895808" } };
        }

        /**
         * DisplayRef prints a reference's details only while this switch is on (OG 0x125C73B, NG 0xFB1A7B, VR 0x12DD6FB),
         * DebugText's own, next to its instance.
         */
        std::uint8_t* debugTextOn()
        {
            static const REL::Relocation<std::uint8_t*> flag{ REL::VariantID(1460666, 2707391, 0x65D9BD8) };
            return flag.get();
        }

        /**
         * A toolbox of the probe's own with an ExtraCount of 7: DisplayRef, debug text on, prints "Count 7" through
         * DebugText::Print (VR 0x12DD967), kept as each call runs. DisplayRef never reads `this` (OG, NG and VR).
         */
        Step displayRefStep(Context& ctx)
        {
            auto& box = ctx.state<RE::ObjectRefHandle>();
            const auto boxRef = [&] {
                return box ? box.get() : RE::NiPointer<RE::TESObjectREFR>();
            };
            const auto finish = [&](Step a_outcome) {
                if (const auto reference = boxRef()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        game::deleteReference(*reference);
                    });
                }
                return a_outcome;
            };
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                const auto* player = RE::PlayerCharacter::GetSingleton();
                if (!base) {
                    return Step::fail("no toolbox base");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 150.0F;
                position.y += std::cos(player->data.angle.z) * 150.0F;
                box = game::placeInWorld(*base, position, 0.0F);
                const auto reference = boxRef();
                if (!reference || !reference->extraList) {
                    return finish(Step::fail("the toolbox wasn't placed, or has no extra data"));
                }
                ctx.ownRef(reference->GetFormID());
                reference->extraList->SetCount(7);
                return Step::next();
            }
            auto reference = boxRef();
            if (!reference) {
                return Step::fail("the toolbox is gone");
            }
            const auto spec = debugTextPrint();
            auto& watch = re::installWatch(spec);
            if (!watch.written()) {
                return finish(Step::fail("no hook: " + watch.failure()));
            }
            watch.clear();
            keepStringArg(watch, 1);
            auto* on = debugTextOn();
            const auto wasOn = *on;
            alignas(16) std::array<std::byte, sizeof(RE::Console)> unused{};
            auto* console = reinterpret_cast<RE::Console*>(unused.data());
            *on = 1;
            console->DisplayRef(reference);
            const auto calls = watch.recent();
            // off again: the same call clears the debug text it printed (DeleteAllDebugText first)
            *on = 0;
            console->DisplayRef(reference);
            *on = wasOn;
            watch.setAfter({});
            std::string printed;
            bool count = false;
            for (const auto& call : calls) {
                const auto line = keptText(call);
                if (!line.empty()) {
                    printed += (printed.empty() ? "" : " | ") + line;
                }
                count = count || line == "Count 7";
            }
            ctx.note("printed", printed.substr(0, 400));
            return finish(count ? Step::pass() : Step::fail("DisplayRef printed no 'Count 7' for the toolbox of count 7"));
        }
    }

    REBENCH_PROBE("R13", "ui-pip-cursor", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "PipboyManager::UpdateCursorConstraint(false) clears MenuCursor's constraints; (true) sets them on VR, and on flat with a gamepad" },
        cursorStep);

    REBENCH_PROBE("R13", "ui-pip-lower", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2400,
            .description = "In the open Pip-Boy: LowerPipboy(kPerkGrid) clears the cursor and opens LevelUpMenu; RaisePipboy ends the lowering and enables the Pip-Boy renderer" },
        lowerStep);

    REBENCH_PROBE("R13", "ui-pip-open", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 400,
            .description = "PipboyManager::PlayPipboyOpenAnim(PipboyMenu) opens the Pip-Boy (VR: the Pip-Boy worn first)" },
        openStep);

    REBENCH_PROBE("R13", "ui-pip-queue", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "TaskQueueInterface::QueueShowPipboy(kActionPipboy): the queue unpacks task 0x65 with it, then OnPipboyOpenAnim or its Failed runs on the manager" },
        queueStep);

    REBENCH_PROBE("R13", "ui-pip-terminal", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3000,
            .description = "A terminal holotape of Fallout4.esm: VR LoadTerminalHolotape shows TerminalMenu; PlayPipboyOpenTerminalAnim opens a terminal menu" },
        terminalStep);

    REBENCH_PROBE("R13", "ui-holotape-terminal", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description = "HolotapeMenu::ShowHolotapeInTerminal(a program holotape's file) opens TerminalHolotapeMenu" },
        holotapeStep);

    REBENCH_PROBE("R13", "ui-pa-pipboy", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3200,
            .byName = true,
            .description = "PUTS THE PLAYER IN POWER ARMOR (a frame of its own): ShowPipboyPAGeometry loads (VR) and unculls the power armor's Pip-Boy glass, "
                           "HidePipboyPAGeometry culls it; out again through the Papyrus exit" },
        armorStep);

    REBENCH_PROBE("R13", "ui-hud-rollover-buttons", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "HUDRollover::ShowActivateButton / ShowPlayHolotapeButton: the buttons' flash objects read back ButtonText and ButtonVisible" },
        rolloverStep);

    REBENCH_PROBE("R13", "ui-quick-container-rows", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "HUDQuickContainerDataModel::AddItemRows on HUDDataModel's model, given a toolbox of the probe's own by the engine's own container update: one "
                           "row per stack, its name and count; the model's container put back after" },
        quickStep);

    REBENCH_PROBE("R13", "ui-menu-code", Safety::Mutating,
        { .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES,
            .description =
                "On a PauseMenu the probe opened: SetCaptureThreadID moves the movie's heap to the calling thread; ReleaseMenuCodeObject on a code object of the probe's own" },
        menuCodeStep);

    REBENCH_PROBE("R13", "ui-console-displayref", Safety::Mutating,
        { .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Console::DisplayRef on a toolbox of the probe's own with a count of 7, debug text on: DebugText::Print gets 'Count 7'" },
        displayRefStep);
}
