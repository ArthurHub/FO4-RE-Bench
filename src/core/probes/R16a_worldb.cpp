// Round 16a (r16a), worldb: world and player bindings still `// VR: checked`. Each is judged through something else:
// tested getters on references of the probe's own, the engine's own calls seen by watches (Enable's pop-out test, an
// unequip's biped removal, the material walk, a container's first inventory, a cell change), and the engine's own sends.

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <numbers>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Equipping.h"
#include "core/game/Inventory.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r16a_worldb
{
    namespace
    {
        using namespace d_common;
        using Type = RE::EXTRA_DATA_TYPE;

        // a toolbox without items, scripts or respawn; the 10mm pistol (R13's references)
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        // ActorTypeNPC: an actor keyword no item carries
        constexpr RE::TESFormID ACTOR_TYPE_NPC = 0x13794;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        // TESForm flag 27: Enable / Disable set it from the pop-in getter, Load3D clears it
        constexpr std::uint32_t POP_IN = 1u << 27;
        constexpr auto NONE = static_cast<std::uint32_t>(-1);
        const RE::BGSEquipIndex WEAPON_INDEX{ 0 };

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        /**
         * A reference of a_base placed a_ahead units in front of the player and a_side to its right, owned by the probe;
         * null when none was placed.
         */
        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, RE::TESBoundObject& a_base, const float a_side, const float a_ahead = 150.0f, const float a_heading = 0.0f)
        {
            const auto& me = player();
            const float heading = me.data.angle.z;
            auto position = me.data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            const auto handle = f4cf::game::placeInWorld(a_base, position, a_heading);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        RE::NiPointer<RE::TESObjectREFR> placeForm(Context& ctx, const RE::TESFormID a_base, const float a_side)
        {
            auto* base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            return base ? place(ctx, *base, a_side) : RE::NiPointer<RE::TESObjectREFR>();
        }

        void remove(Context& ctx, RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference) {
                const auto reference = a_reference;
                ctx.destroyRef(reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            a_reference = nullptr;
        }

        template <class T>
        T* firstForm()
        {
            auto& forms = RE::TESDataHandler::GetSingleton()->GetFormArray<T>();
            return forms.empty() ? nullptr : forms[0];
        }

        bool containsNoCase(std::string_view a_text, std::string_view a_part)
        {
            const auto lower = [](std::string_view a_in) {
                std::string out(a_in);
                std::ranges::transform(out, out.begin(), [](const unsigned char a_c) {
                    return static_cast<char>(std::tolower(a_c));
                });
                return out;
            };
            return lower(a_text).find(lower(a_part)) != std::string::npos;
        }

        /**
         * Whether a_object sits under a_root in the scene graph (parent pointers), a_root itself included.
         */
        bool isUnder(const RE::NiAVObject* a_object, const RE::NiAVObject* a_root)
        {
            for (auto* at = a_object; at; at = at->parent) {
                if (at == a_root) {
                    return true;
                }
            }
            return false;
        }

        /**
         * Calls a_visit on a_root and every object under it.
         */
        template <class Visit>
        void forEachObject(RE::NiAVObject* a_root, Visit&& a_visit)
        {
            if (!a_root) {
                return;
            }
            a_visit(*a_root);
            if (auto* node = a_root->IsNode()) {
                for (auto& child : node->children) {
                    forEachObject(child.get(), a_visit);
                }
            }
        }

        // a BSSimpleList<ObjectRefHandle> node as the engine walks it (handle, next); BSSimpleList's iterators warn (C4864)
        struct HandleNode
        {
            RE::ObjectRefHandle handle;
            const HandleNode* next;
        };

        bool listsHandle(const void* a_list, const RE::ObjectRefHandle& a_handle)
        {
            for (const auto* node = static_cast<const HandleNode*>(a_list); node; node = node->next) {
                if (node->handle == a_handle) {
                    return true;
                }
            }
            return false;
        }

        /**
         * The engine's ExtraDataList::SetRoomImageSpace (not bound in CL; R13 calls it the same way): it makes the room
         * data (ExtraRoomRefData) the room checks need.
         */
        void setRoomImageSpace(RE::ExtraDataList& a_list, RE::TESImageSpace* a_imageSpace)
        {
            using func_t = void(RE::ExtraDataList*, RE::TESImageSpace*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(405966, 2190395) };
            func(&a_list, a_imageSpace);
        }

        /**
         * This runtime's address of one call site in a_rvas (og, ng, ae, vr), each a call of the binding read off the exes.
         */
        std::vector<std::uintptr_t> sitesOf(const std::array<std::vector<std::uintptr_t>, 4>& a_rvas)
        {
            std::vector<std::uintptr_t> sites;
            const auto base = REL::Module::get().base();
            for (const auto rva : a_rvas[re::runtimeIndex()]) {
                sites.push_back(base + rva);
            }
            return sites;
        }
    }

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-extra-links: rooms, portals, linked references and the pop-out flag on a toolbox and a pistol of the probe's

    namespace
    {
        /**
         * The watch of ShouldPopOutWhenDisabledByParent's start (`sub rsp, 28h; mov dl, 36h` on all four): its one caller
         * is TESObjectREFR::Enable's loop over the enable-state children, for an inverse child it is about to disable.
         */
        re::WatchSpec popOutSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(549709, 2190267) };
            return { .binding = "ExtraDataList::ShouldPopOutWhenDisabledByParent",
                .function = at.address(),
                .prologues = { "4883EC28B236", "4883EC28B236", "4883EC28B236", "4883EC28B236" } };
        }

        /**
         * SetRoomIsMaster against GetRoomIsMaster (tested), which answers the flag once the room has a linked room (and
         * true without one); RemoveRoomLinkedPortalRef against GetRoomLinkedPortalRefList (tested) after the tested
         * AddRoomLinkedPortalRef. The room data goes again at the end.
         */
        std::optional<std::string> checkRooms(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            auto* image = firstForm<RE::TESImageSpace>();
            if (!image) {
                return "no image space";
            }
            if (list.HasType(Type::kRoomRefData)) {
                return "the toolbox has room data already";
            }
            const auto pistolHandle = a_pistol.GetHandle();
            const auto playerHandle = player().GetHandle();
            setRoomImageSpace(list, image);
            if (!list.HasType(Type::kRoomRefData)) {
                return "SetRoomImageSpace made no room data";
            }
            list.AddRoomLinkedRoomRef(pistolHandle);
            const bool linked = list.GetRoomIsMaster();
            list.SetRoomIsMaster(true);
            const bool master = list.GetRoomIsMaster();
            const auto masterRoom = list.GetMasterRoom();
            list.SetRoomIsMaster(false);
            const bool notMaster = list.GetRoomIsMaster();
            const auto linkedMasterRoom = list.GetMasterRoom();
            list.RemoveRoomLinkedRoomRef(pistolHandle);

            const auto portals = [&] {
                return static_cast<const void*>(list.GetRoomLinkedPortalRefList());
            };
            list.AddRoomLinkedPortalRef(playerHandle);
            list.AddRoomLinkedPortalRef(pistolHandle);
            const bool bothListed = listsHandle(portals(), playerHandle) && listsHandle(portals(), pistolHandle);
            list.RemoveRoomLinkedPortalRef(playerHandle);
            const bool playerGone = !listsHandle(portals(), playerHandle);
            const bool pistolKept = listsHandle(portals(), pistolHandle);
            list.RemoveRoomLinkedPortalRef(pistolHandle);
            const bool pistolGone = !listsHandle(portals(), pistolHandle);
            list.RemoveExtra(Type::kRoomRefData);

            ctx.note("rooms",
                std::format("a linked room: master {}; SetRoomIsMaster(true) -> {} (master room {:X}), (false) -> {} (master room {:X}, the pistol {:X})",
                    linked,
                    master,
                    masterRoom.native_handle(),
                    notMaster,
                    linkedMasterRoom.native_handle(),
                    pistolHandle.native_handle()));
            ctx.note("portals",
                std::format("both listed {}; RemoveRoomLinkedPortalRef(player): gone {}, the pistol kept {}; (pistol): gone {}", bothListed, playerGone, pistolKept, pistolGone));
            if (linked) {
                return "GetRoomIsMaster says master for a room with a linked room before any SetRoomIsMaster";
            }
            if (!master || notMaster) {
                return "GetRoomIsMaster doesn't follow SetRoomIsMaster";
            }
            if (!bothListed) {
                return "AddRoomLinkedPortalRef didn't list the two portals";
            }
            if (!playerGone || !pistolKept || !pistolGone) {
                return "RemoveRoomLinkedPortalRef didn't take exactly its portal off the list";
            }
            return std::nullopt;
        }

        /**
         * SetPortalLinkedRoomRef against GetPortalLinkedRoomRef (tested): each side holds the room it was given, the
         * call adds ExtraPortalRefData, and a second call replaces a side. The pistol has no BSPortal, so the engine's
         * BSPortal update doesn't run.
         */
        std::optional<std::string> checkPortal(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_pistol.extraList;
            if (list.HasType(Type::kPortalRefData) || list.HasType(Type::kPortal)) {
                return "the pistol has portal data already";
            }
            const auto boxHandle = a_box.GetHandle();
            const auto playerHandle = player().GetHandle();
            list.SetPortalLinkedRoomRef(0, boxHandle);
            list.SetPortalLinkedRoomRef(1, playerHandle);
            const bool made = list.HasType(Type::kPortalRefData);
            const auto side0 = list.GetPortalLinkedRoomRef(0);
            const auto side1 = list.GetPortalLinkedRoomRef(1);
            list.SetPortalLinkedRoomRef(0, playerHandle);
            const auto replaced = list.GetPortalLinkedRoomRef(0);
            list.RemoveExtra(Type::kPortalRefData);
            ctx.note("portal rooms",
                std::format("extra made {}; sides {:X} {:X} (box {:X}, player {:X}); side 0 replaced {:X}",
                    made,
                    side0.native_handle(),
                    side1.native_handle(),
                    boxHandle.native_handle(),
                    playerHandle.native_handle(),
                    replaced.native_handle()));
            if (!made) {
                return "SetPortalLinkedRoomRef added no ExtraPortalRefData";
            }
            if (side0 != boxHandle || side1 != playerHandle || replaced != playerHandle) {
                return "GetPortalLinkedRoomRef doesn't give the rooms SetPortalLinkedRoomRef put on each side";
            }
            return std::nullopt;
        }

        /**
         * CleanUpLinkedRefs against the tested link readers: the pistol linked to the toolbox (SetLinkedRefData) and listed
         * as its child (AddLinkedRefChild), with no keyword. With a_flag false the pistol's own link and ExtraLinkedRef go
         * and the toolbox no longer lists it; with a_flag true on the toolbox its children list goes and the child's link
         * to it is cleared.
         */
        std::optional<std::string> checkLinks(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& boxList = *a_box.extraList;
            auto& pistolList = *a_pistol.extraList;
            if (pistolList.HasType(Type::kLinkedRef) || boxList.HasType(Type::kLinkedRefChildren)) {
                return "the references are linked already";
            }
            const auto link = [&] {
                pistolList.SetLinkedRefData(&a_box, nullptr, false);
                boxList.AddLinkedRefChild(a_pistol.GetHandle(), nullptr);
                return pistolList.GetLinkedRef(nullptr) == &a_box && boxList.GetLinkedRefChild(nullptr) == &a_pistol;
            };
            const bool linked = link();
            pistolList.CleanUpLinkedRefs(&a_pistol, false);
            const bool ownExtraGone = !pistolList.HasType(Type::kLinkedRef);
            const bool ownLinkGone = pistolList.GetLinkedRef(nullptr) == nullptr;
            const bool childGone = boxList.GetLinkedRefChild(nullptr) == nullptr;

            const bool relinked = link();
            boxList.CleanUpLinkedRefs(&a_box, true);
            const bool childrenGone = !boxList.HasType(Type::kLinkedRefChildren);
            const bool childLinkGone = pistolList.GetLinkedRef(nullptr) != &a_box;
            pistolList.RemoveExtra(Type::kLinkedRef);
            boxList.RemoveExtra(Type::kLinkedRefChildren);

            ctx.note("linked refs",
                std::format("linked {}; CleanUpLinkedRefs(pistol, false): extra gone {}, link gone {}, the toolbox's child gone {}; relinked {}; "
                            "CleanUpLinkedRefs(toolbox, true): children gone {}, the pistol's link to it gone {}",
                    linked,
                    ownExtraGone,
                    ownLinkGone,
                    childGone,
                    relinked,
                    childrenGone,
                    childLinkGone));
            if (!linked || !relinked) {
                return "the tested SetLinkedRefData / AddLinkedRefChild didn't link the pistol to the toolbox";
            }
            if (!ownExtraGone || !ownLinkGone || !childGone) {
                return "CleanUpLinkedRefs(ref, false) didn't unlink the reference from what it links to";
            }
            if (!childrenGone || !childLinkGone) {
                return "CleanUpLinkedRefs(ref, true) didn't unlink the reference's children";
            }
            return std::nullopt;
        }

        /**
         * ShouldPopOutWhenDisabledByParent against the tested writers of ExtraEnableStateParent's flags: bit 2 of
         * SetEnableStateParentFlags, and SetPopOutWhenDisabledByParent.
         */
        std::optional<std::string> checkPopOutGetter(Context& ctx, RE::ExtraDataList& a_list)
        {
            std::string seen;
            for (const auto flags : std::array<std::uint8_t, 4>{ 0, 4, 5, 1 }) {
                a_list.SetEnableStateParentFlags(flags);
                const bool popOut = a_list.ShouldPopOutWhenDisabledByParent();
                seen += std::format(" {}:{}", flags, popOut ? 1 : 0);
                if (popOut != ((flags & 4) != 0)) {
                    ctx.note("pop out by flags", seen);
                    return std::format("ShouldPopOutWhenDisabledByParent answers {} for the flags {}", popOut, flags);
                }
            }
            a_list.SetPopOutWhenDisabledByParent(true);
            const bool set = a_list.ShouldPopOutWhenDisabledByParent();
            a_list.SetPopOutWhenDisabledByParent(false);
            const bool cleared = a_list.ShouldPopOutWhenDisabledByParent();
            ctx.note("pop out by flags", seen + std::format("; SetPopOutWhenDisabledByParent true -> {}, false -> {}", set, cleared));
            if (!set || cleared) {
                return "ShouldPopOutWhenDisabledByParent doesn't follow SetPopOutWhenDisabledByParent";
            }
            return std::nullopt;
        }

        struct Links
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            RE::NiPointer<RE::TESObjectREFR> pistol;
            re::Watch* watch = nullptr;
            // 0 place, 1 wait and the direct checks, 2 the parent off, 3 the parent on (judged), 4 the child back on
            std::uint32_t phase = 0;
            std::uint32_t round = 0;
            std::uint32_t since = 0;
            std::string seen;
        };

        Step finishLinks(Context& ctx, Links& a_run, Step a_answer)
        {
            if (a_run.box && a_run.box->extraList) {
                a_run.box->extraList->RemoveEnableStateChild(a_run.pistol ? a_run.pistol->GetHandle() : RE::ObjectRefHandle{});
            }
            if (a_run.pistol && a_run.pistol->extraList) {
                a_run.pistol->extraList->RemoveExtra(Type::kEnableStateParent);
                a_run.pistol->formFlags &= ~POP_IN;
            }
            remove(ctx, a_run.pistol);
            remove(ctx, a_run.box);
            return a_answer;
        }

        /**
         * One round: the pistol an inverse enable-state child of the toolbox with the round's flags (1, then 5 = pop out
         * too). The toolbox's Disable leaves it on; the toolbox's Enable disables it and asks ShouldPopOut on its list
         * first, which the watch sees with the flag's bit as its answer.
         */
        Step linksStep(Context& ctx)
        {
            constexpr std::array<std::uint8_t, 2> ROUNDS{ 1, 5 };
            auto& run = ctx.state<Links>();
            switch (run.phase) {
            case 0:
                run.box = placeForm(ctx, TOOLBOX, -60.0f);
                run.pistol = placeForm(ctx, PISTOL, 60.0f);
                if (!run.box || !run.pistol) {
                    return finishLinks(ctx, run, Step::fail("the references weren't placed"));
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            case 1: {
                const bool ready = run.box->extraList && run.pistol->extraList && run.box->Get3D() && run.pistol->Get3D();
                if (!ready) {
                    return ctx.frame() < run.since + PLACING_FRAMES ? Step::next() : finishLinks(ctx, run, Step::fail("the placed references got no extra data or 3D"));
                }
                if (const auto why = firstOf({ checkRooms(ctx, *run.box, *run.pistol), checkPortal(ctx, *run.box, *run.pistol), checkLinks(ctx, *run.box, *run.pistol) })) {
                    return finishLinks(ctx, run, Step::fail(*why));
                }
                auto& list = *run.pistol->extraList;
                list.SetEnableStateParent(run.box->GetHandle());
                run.box->extraList->RemoveEnableStateChild(run.pistol->GetHandle());
                run.box->extraList->AddEnableStateChild(run.pistol->GetHandle());
                if (!list.HasType(Type::kEnableStateParent)) {
                    return finishLinks(ctx, run, Step::fail("the tested SetEnableStateParent made no extra"));
                }
                if (const auto why = checkPopOutGetter(ctx, list)) {
                    return finishLinks(ctx, run, Step::fail(*why));
                }
                run.watch = installAll(ctx, { popOutSpec() })[0];
                if (!run.watch->written()) {
                    return finishLinks(ctx, run, Step::fail("the ShouldPopOut watch wasn't written: " + run.watch->failure()));
                }
                run.phase = 2;
                return Step::next();
            }
            case 2: {
                if (run.round >= ROUNDS.size()) {
                    ctx.note("enable rounds", run.seen);
                    return finishLinks(ctx, run, Step::pass("rooms, portals, linked refs and the pop-out flag as the tested readers and the engine's Enable say"));
                }
                if (run.box->IsDisabled() || run.pistol->IsDisabled()) {
                    return finishLinks(ctx, run, Step::fail("the toolbox or the pistol is disabled before a round"));
                }
                run.pistol->extraList->SetEnableStateParentFlags(ROUNDS[run.round]);
                run.pistol->formFlags &= ~POP_IN;
                run.box->Disable();
                if (!run.box->IsDisabled() || run.pistol->IsDisabled()) {
                    return finishLinks(ctx, run, Step::fail("the toolbox's Disable didn't leave its inverse child on"));
                }
                run.phase = 3;
                return Step::next();
            }
            case 3: {
                auto& list = *run.pistol->extraList;
                const auto flags = ROUNDS[run.round];
                run.watch->clear();
                run.box->Enable(false);
                const auto calls = run.watch->recent();
                const auto ours = std::ranges::find_if(calls, [&](const re::WatchCall& a_call) {
                    return a_call.args[0] == reinterpret_cast<std::uint64_t>(&list);
                });
                const bool childOff = run.pistol->IsDisabled();
                run.seen += std::format(" flags {}: {} calls, on the pistol's list {}, answer {}, child {};",
                    flags,
                    calls.size(),
                    ours != calls.end(),
                    ours != calls.end() ? std::to_string(ours->result & 0xFF) : "-",
                    childOff ? "off" : "on");
                if (run.box->IsDisabled() || !childOff) {
                    ctx.note("enable rounds", run.seen);
                    return finishLinks(ctx, run, Step::fail("the toolbox's Enable didn't disable its inverse child"));
                }
                if (ours == calls.end()) {
                    ctx.note("enable rounds", run.seen);
                    return finishLinks(ctx, run, Step::fail("Enable disabled the inverse child without asking ShouldPopOut on its list"));
                }
                if (((ours->result & 0xFF) != 0) != ((flags & 4) != 0)) {
                    ctx.note("enable rounds", run.seen);
                    return finishLinks(ctx, run, Step::fail(std::format("the engine's ShouldPopOut call answered {} for the flags {}", ours->result & 0xFF, flags)));
                }
                run.since = ctx.frame();
                run.phase = 4;
                return Step::next();
            }
            default:
                // the child back on, a frame after its disable; the next round a frame later still
                if (run.pistol->IsDisabled()) {
                    run.pistol->Enable(false);
                    if (ctx.frame() < run.since + 10) {
                        return Step::next();
                    }
                    return finishLinks(ctx, run, Step::fail("the pistol didn't come back on"));
                }
                run.pistol->formFlags &= ~POP_IN;
                ++run.round;
                run.phase = 2;
                return Step::next();
            }
        }
    }

    REBENCH_PROBE("R16a", "worldb-extra-links", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 120,
            .description = "On a toolbox and pistol of the probe's own: SetRoomIsMaster against GetRoomIsMaster, RemoveRoomLinkedPortalRef against "
                           "GetRoomLinkedPortalRefList, SetPortalLinkedRoomRef against GetPortalLinkedRoomRef, CleanUpLinkedRefs against "
                           "GetLinkedRef / GetLinkedRefChild (all tested); ShouldPopOutWhenDisabledByParent against the tested flag writers, and "
                           "a watch on it while the toolbox's Enable disables its inverse child (answer = the pop-out bit)",
        },
        linksStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-master-volume: a sink of the probe's on the master volume source, fed by the engine's SetMasterVolume

    namespace
    {
        using VolumeEvent = RE::BSAudioUtil::MasterVolumeChangedEvent;

        /**
         * Keeps the volume of each MasterVolumeChangedEvent it gets: the event is the one float SetMasterVolume sends.
         */
        class VolumeSink final : public RE::BSTEventSink<VolumeEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const VolumeEvent& a_event, RE::BSTEventSource<VolumeEvent>*) override
            {
                const std::scoped_lock lock(_lock);
                _volumes.push_back(*reinterpret_cast<const float*>(&a_event));
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] std::vector<float> volumes() const
            {
                const std::scoped_lock lock(_lock);
                return _volumes;
            }

        private:
            mutable std::mutex _lock;
            std::vector<float> _volumes;
        };

        /**
         * The probe's sink, never destroyed: it stays valid should an unregister fail.
         */
        VolumeSink& volumeSink()
        {
            static auto* sink = new VolumeSink();
            return *sink;
        }

        Step masterVolumeStep(Context& ctx)
        {
            auto* audio = RE::BSAudioManager::GetSingleton();
            if (!audio) {
                return Step::skip("no audio manager");
            }
            auto& sink = volumeSink();
            const float volume = audio->masterVolume;
            const auto before = sink.volumes().size();
            audio->MasterVolumeChangedSinkRegistrar(true, &sink);
            audio->SetMasterVolume(volume);
            const auto registered = sink.volumes();
            audio->MasterVolumeChangedSinkRegistrar(false, &sink);
            audio->SetMasterVolume(volume);
            const auto unregistered = sink.volumes().size();
            const auto got = registered.size() - before;
            ctx.note("master volume",
                std::format("{} (after: {}); events while registered {}, after unregistering {}", volume, audio->masterVolume, got, unregistered - registered.size()));
            if (!common::fEqual(audio->masterVolume, volume)) {
                return Step::fail("SetMasterVolume with the current volume changed it");
            }
            if (got != 1 || !common::fEqual(registered.back(), volume)) {
                return Step::fail(std::format("the registered sink got {} events from SetMasterVolume, not one with the volume", got));
            }
            if (unregistered != registered.size()) {
                return Step::fail("the sink still got the event after MasterVolumeChangedSinkRegistrar(false)");
            }
            return Step::pass("the registrar adds and removes the sink on the source the engine's SetMasterVolume sends to");
        }
    }

    REBENCH_PROBE("R16a", "worldb-master-volume", Safety::Mutating,
        {
            .kind = Kind::Event,
            .frameBudget = 5,
            .description = "BSAudioManager::MasterVolumeChangedSinkRegistrar(true/false) with a sink of the probe's; the engine's own "
                           "SetMasterVolume (with the current volume) sends one event with that volume while registered, none after",
        },
        masterVolumeStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-gun: a weapon of the probe's own equipped, drawn, fired twice (a sink of the probe's registered, then not),
    // sheathed and unequipped while watches see the engine's biped removal

    namespace
    {
        /**
         * Counts the WeaponFiredEvents it gets (the event's fields aren't mapped).
         */
        class FiredSink final : public RE::BSTEventSink<RE::WeaponFiredEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::WeaponFiredEvent&, RE::BSTEventSource<RE::WeaponFiredEvent>*) override
            {
                _count.fetch_add(1, std::memory_order_acq_rel);
                return RE::BSEventNotifyControl::kContinue;
            }

            [[nodiscard]] std::uint32_t count() const
            {
                return _count.load(std::memory_order_acquire);
            }

        private:
            std::atomic<std::uint32_t> _count{ 0 };
        };

        FiredSink& firedSink()
        {
            static auto* sink = new FiredSink();
            return *sink;
        }

        /**
         * The calls of BipedAnim::RemoveBipedWeapon: its start (`cmp edx, -1; je rel32`) can't take a hook. Both are in
         * the actors' RemoveWeapon (PlayerCharacter's vtable slot A6 and Actor's).
         */
        re::WatchSpec removeBipedWeaponSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(919473, 2194354) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ { { 0xd77a35, 0xea0db2 }, { 0xbdaf15, 0xcd7034 }, { 0xc60ee5, 0xd5d054 }, { 0xdc8315, 0xf0b42a } } };
            return { .binding = "BipedAnim::RemoveBipedWeapon", .function = at.address(), .sites = sitesOf(SITES) };
        }

        re::WatchSpec detachParentsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1548116, 2197536) };
            return { .binding = "BGSMod::DetachParentsAddedByNode",
                .function = at.address(),
                .prologues = { "4883EC28488B09", "4883EC28488B09", "4883EC28488B09", "4883EC28488B09" } };
        }

        /**
         * A vanilla weapon the player has none of, and ammo when the player has none; the end takes every copy away.
         */
        class Given
        {
        public:
            Given(RE::TESBoundObject& a_object, const std::uint32_t a_count)
                : _object(a_object)
            {
                f4cf::game::addToInventory(player(), a_object, a_count);
            }

            Given(const Given&) = delete;
            Given& operator=(const Given&) = delete;

            ~Given()
            {
                const auto stacks = f4cf::game::getInventoryStacks(player(), _object);
                for (const auto& stack : std::views::reverse(stacks)) {
                    f4cf::game::removeStack(player(), stack);
                }
            }

        private:
            RE::TESBoundObject& _object;
        };

        struct Gun
        {
            RE::TESObjectWEAP* weapon = nullptr;
            std::shared_ptr<Given> given;
            std::shared_ptr<Given> ammo;
            RE::TESBoundObject* held = nullptr;
            std::vector<re::Watch*> watches;
            // what the detach watch's calls held, read while they ran: "<part class> under <root class>"
            std::shared_ptr<std::vector<std::string>> detached = std::make_shared<std::vector<std::string>>();
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::uint32_t firedBefore = 0;
            std::uint32_t firedRegistered = 0;
            bool unregistered = false;
            bool wasDrawn = false;
            std::string outcome;
            bool failed = false;
            // the answer, given once the player's weapon and its drawn state are back
            std::optional<Step> answer;
        };

        bool inHand(const Gun& a_gun)
        {
            const auto held = f4cf::game::getHeldWeapon(player());
            return held && held->weapon == a_gun.weapon;
        }

        std::uint32_t weaponState()
        {
            return static_cast<std::uint32_t>(player().GetWeaponState());
        }

        void fire(const Gun& a_gun)
        {
            if (const auto held = f4cf::game::getHeldWeapon(player()); held && held->weapon == a_gun.weapon) {
                RE::TESObjectWEAP::Fire({ held->weapon, held->instance.get() }, &player(), held->equipIndex, a_gun.weapon->weaponData.ammo, nullptr);
            }
        }

        /**
         * Keeps a_answer for the end, unregisters the sink if the run stopped before it did, takes the probe's gun off
         * and away and equips the player's weapon again; the restore phase (7) then waits for it and its drawn state.
         */
        Step finishGun(Context& ctx, Gun& a_gun, Step a_answer)
        {
            a_gun.answer = std::move(a_answer);
            if (!a_gun.unregistered) {
                RE::TESObjectWEAP::UnregisterWeaponFiredEvent(&firedSink());
                a_gun.unregistered = true;
            }
            if (inHand(a_gun)) {
                const RE::BGSObjectInstance instance{ a_gun.weapon, nullptr };
                RE::ActorEquipManager::GetSingleton()->UnequipObject(&player(), &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
            }
            a_gun.given.reset();
            a_gun.ammo.reset();
            if (a_gun.held) {
                if (const auto stacks = f4cf::game::getInventoryStacks(player(), *a_gun.held); !stacks.empty()) {
                    f4cf::game::equipStack(player(), stacks.front());
                }
            }
            a_gun.since = ctx.frame();
            a_gun.phase = 7;
            return Step::next();
        }

        /**
         * The biped removal watch against the player's bipeds and the gun's biped slot (other actors' calls are left
         * out), and the detach watch's calls by what they held.
         */
        std::optional<std::string> judgeRemoval(Context& ctx, Gun& a_gun)
        {
            const auto specs = std::vector{ removeBipedWeaponSpec(), detachParentsSpec() };
            auto& me = player();
            const auto* third = me.biped.get();
            const auto* first = me.firstPersonBipedAnim.get();
            const auto gunSlot = static_cast<std::uint32_t>(RE::BIPED_OBJECT::kWeaponGun);
            if (!a_gun.watches[0]->written()) {
                return "BipedAnim::RemoveBipedWeapon: no hook (" + a_gun.watches[0]->failure() + ")";
            }
            std::uint32_t onPlayer = 0;
            std::string slots;
            for (const auto& call : a_gun.watches[0]->recent()) {
                const auto* biped = reinterpret_cast<const RE::BipedAnim*>(call.args[0]);
                if (biped != third && biped != first) {
                    continue;
                }
                ++onPlayer;
                slots += std::format(" {}{}", biped == first ? "1st:" : "3rd:", static_cast<std::int32_t>(call.args[1]));
                if (static_cast<std::uint32_t>(call.args[1]) != gunSlot) {
                    ctx.note("RemoveBipedWeapon on the player (biped:slot)", slots);
                    return std::format("BipedAnim::RemoveBipedWeapon: biped slot {} on the player, not the gun's ({})", static_cast<std::int32_t>(call.args[1]), gunSlot);
                }
            }
            ctx.note("RemoveBipedWeapon on the player (biped:slot)", std::format("{} of {} calls:{}", onPlayer, a_gun.watches[0]->calls(), slots));
            if (onPlayer == 0) {
                return "BipedAnim::RemoveBipedWeapon: the unequip never removed the gun from the player's bipeds";
            }
            if (a_gun.watches[1]->written() && a_gun.watches[1]->calls() == 0) {
                ctx.note(std::string(specs[1].binding), "0 calls: the gun's parts had nothing to detach");
                return std::nullopt;
            }
            std::string seen;
            for (const auto& text : *a_gun.detached) {
                seen += " " + text;
                if (text.starts_with("bad")) {
                    ctx.note("detached", seen);
                    return "BGSMod::DetachParentsAddedByNode: " + text;
                }
            }
            ctx.note("detached", seen);
            return judge(ctx, specs[1], *a_gun.watches[1], [](const re::WatchCall&) -> std::optional<std::string> {
                return std::nullopt;
            });
        }

        Step gunStep(Context& ctx)
        {
            auto& gun = ctx.state<Gun>();
            auto& me = player();
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto later = [&](const std::uint32_t a_frames) {
                return ctx.frame() >= gun.since + a_frames;
            };
            switch (gun.phase) {
            case 0: {
                // a settled weapon state first: an earlier probe's draw or sheathe would swallow this one's
                if (const auto now = weaponState(); now != 0 && now != 3) {
                    return ctx.frame() < 300 ? Step::next() : Step::skip(std::format("the weapon state stayed {} for 300 frames", now));
                }
                for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                    auto* weapon = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                    if (weapon && weapon->weaponData.ammo && me.GetInventoryObjectCount(weapon) == 0) {
                        gun.weapon = weapon;
                        break;
                    }
                }
                if (!gun.weapon) {
                    return Step::fail("no vanilla gun the player has none of");
                }
                const auto held = me.GetEquippedItem(WEAPON_INDEX).object;
                gun.held = held ? held->As<RE::TESBoundObject>() : nullptr;
                gun.wasDrawn = me.GetWeaponMagicDrawn();
                if (me.GetInventoryObjectCount(gun.weapon->weaponData.ammo) == 0) {
                    gun.ammo = std::make_shared<Given>(*gun.weapon->weaponData.ammo, 20);
                }
                gun.given = std::make_shared<Given>(*gun.weapon, 1);
                ctx.note("gun", formText(gun.weapon));
                manager->EquipObject(&me, RE::BGSObjectInstance(gun.weapon, nullptr), 0, 1, nullptr, false, false, false, true, false);
                gun.since = ctx.frame();
                gun.phase = 1;
                return Step::next();
            }
            case 1:
                if (!inHand(gun)) {
                    return later(400) ? finishGun(ctx, gun, Step::fail("the gun never got into the player's hand")) : Step::next();
                }
                if (const auto now = weaponState(); now != 0 && now != 3) {
                    return later(700) ? finishGun(ctx, gun, Step::fail("the weapon state never settled after the equip")) : Step::next();
                }
                me.DrawWeaponMagicHands(true);
                gun.since = ctx.frame();
                gun.phase = 2;
                return Step::next();
            case 2:
                if (weaponState() != 3) {
                    return later(300) ? finishGun(ctx, gun, Step::fail("the gun was never drawn")) : Step::next();
                }
                // registered: the engine's Fire sends WeaponFiredEvent to the source the registrar adds to
                gun.firedBefore = firedSink().count();
                RE::TESObjectWEAP::RegisterWeaponFiredEvent(&firedSink());
                fire(gun);
                gun.since = ctx.frame();
                gun.phase = 3;
                return Step::next();
            case 3:
                if (!later(30)) {
                    return Step::next();
                }
                gun.firedRegistered = firedSink().count();
                RE::TESObjectWEAP::UnregisterWeaponFiredEvent(&firedSink());
                gun.unregistered = true;
                fire(gun);
                gun.since = ctx.frame();
                gun.phase = 4;
                return Step::next();
            case 4: {
                if (!later(30)) {
                    return Step::next();
                }
                const auto afterUnregister = firedSink().count();
                ctx.note("WeaponFiredEvent",
                    std::format("registered: {} events from one Fire; unregistered: {} more", gun.firedRegistered - gun.firedBefore, afterUnregister - gun.firedRegistered));
                if (gun.firedRegistered == gun.firedBefore) {
                    return finishGun(ctx, gun, Step::fail("the sink RegisterWeaponFiredEvent added got no WeaponFiredEvent from the engine's Fire"));
                }
                if (afterUnregister != gun.firedRegistered) {
                    gun.outcome = "the sink kept getting WeaponFiredEvent after the unregister twin (the probe's own relocation)";
                    gun.failed = true;
                }
                me.DrawWeaponMagicHands(false);
                gun.since = ctx.frame();
                gun.phase = 5;
                return Step::next();
            }
            case 5: {
                if (weaponState() != 0) {
                    return later(300) ? finishGun(ctx, gun, Step::fail("the gun was never sheathed")) : Step::next();
                }
                gun.watches = installAll(ctx, { removeBipedWeaponSpec(), detachParentsSpec() });
                for (auto* watch : gun.watches) {
                    watch->clear();
                }
                gun.detached->clear();
                auto seen = gun.detached;
                gun.watches[1]->setAfter([seen](const re::WatchCall& a_call) {
                    const auto* part = reinterpret_cast<const RE::NiPointer<RE::NiAVObject>*>(a_call.args[0]);
                    const auto* root = reinterpret_cast<const RE::NiAVObject*>(a_call.args[1]);
                    const auto partClass = className(part ? part->get() : nullptr);
                    const auto rootClass = className(root);
                    const bool good = partClass != "?" && rootClass != "?" && root && const_cast<RE::NiAVObject*>(root)->IsNode();
                    seen->push_back(std::format("{}{} under {}", good ? "" : "bad: ", partClass, rootClass));
                });
                const RE::BGSObjectInstance instance{ gun.weapon, nullptr };
                manager->UnequipObject(&me, &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                gun.since = ctx.frame();
                gun.phase = 6;
                return Step::next();
            }
            case 7: {
                // the player's weapon back in the hand (or none), settled
                const auto held = me.GetEquippedItem(WEAPON_INDEX).object;
                const bool back = !gun.held || held == gun.held;
                if ((!back || (weaponState() != 0 && weaponState() != 3)) && !later(400)) {
                    return Step::next();
                }
                if (gun.wasDrawn && back && weaponState() == 0) {
                    me.DrawWeaponMagicHands(true);
                }
                gun.since = ctx.frame();
                gun.phase = 8;
                return Step::next();
            }
            case 8:
                if (gun.wasDrawn && weaponState() != 3 && !later(300)) {
                    return Step::next();
                }
                ctx.note("the player's weapon back, drawn", std::format("{}, {}", formText(me.GetEquippedItem(WEAPON_INDEX).object), me.GetWeaponMagicDrawn()));
                return gun.answer ? *gun.answer : Step::fail("the probe's state is gone");
            default: {
                if (inHand(gun) && !later(300)) {
                    return Step::next();
                }
                if (!later(30)) {
                    return Step::next();
                }
                if (inHand(gun)) {
                    return finishGun(ctx, gun, Step::fail("the unequip left the gun in the hand"));
                }
                const auto why = judgeRemoval(ctx, gun);
                if (why) {
                    return finishGun(ctx, gun, Step::fail(*why));
                }
                if (gun.failed) {
                    return finishGun(ctx, gun, Step::fail(gun.outcome));
                }
                return finishGun(ctx, gun, Step::pass("RegisterWeaponFiredEvent's sink got the engine's event; the unequip removed the gun from the player's biped"));
            }
            }
        }
    }

    REBENCH_PROBE("R16a", "worldb-gun", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 2600,
            .description = "a gun of the probe's own: TESObjectWEAP::RegisterWeaponFiredEvent with a sink of the probe's, which the engine's "
                           "Fire (tested) feeds, and its unregister twin; on the unequip, watches on BipedAnim::RemoveBipedWeapon (a player's "
                           "biped, the gun's biped slot) and BGSMod::DetachParentsAddedByNode (a part under a node); the player's weapon comes back",
        },
        gunStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-preculled: the pre-culled getters follow their flags, each flipped for one call through its own writer

    namespace
    {
        /**
         * QWantEnabled with the pre-culled flag (og 493183 / ng 2712638, the byte SetEnabled writes) flipped, then put back:
         * the getter must answer each value. On VR, QUseShadowSplits the same way with bUseShadowSplits:Umbra flipped
         * through its Setting. No frame passes while a flag is flipped.
         */
        Step preCulledStep(Context& ctx)
        {
            static REL::Relocation<bool*> flag{ REL::RelocationID(493183, 2712638) };
            const bool was = *flag;
            *flag = !was;
            const bool flipped = RE::BSPreCulledObjects::QWantEnabled();
            *flag = was;
            const bool back = RE::BSPreCulledObjects::QWantEnabled();
            ctx.note("QWantEnabled: flag flipped / back", std::format("{} -> {} / {} -> {}", !was, flipped, was, back));
            if (flipped != !was || back != was) {
                return Step::fail("QWantEnabled doesn't follow the pre-culled flag");
            }
#if defined(ENABLE_FALLOUT_VR) && !defined(FALLOUT_CROSS_VR)
            auto* ini = RE::INISettingCollection::GetSingleton();
            auto* setting = ini ? ini->GetSetting("bUseShadowSplits:Umbra") : nullptr;
            if (!setting) {
                return Step::fail("no bUseShadowSplits:Umbra setting");
            }
            const bool splits = setting->GetBinary();
            setting->SetBinary(!splits);
            const bool splitsFlipped = RE::BSPreCulledObjects::QUseShadowSplits();
            setting->SetBinary(splits);
            const bool splitsBack = RE::BSPreCulledObjects::QUseShadowSplits();
            ctx.note("QUseShadowSplits: setting flipped / back", std::format("{} -> {} / {} -> {}", !splits, splitsFlipped, splits, splitsBack));
            if (splitsFlipped != !splits || splitsBack != splits) {
                return Step::fail("QUseShadowSplits doesn't follow bUseShadowSplits:Umbra");
            }
#endif
            return Step::pass("the getters follow their flags both ways");
        }
    }

    REBENCH_PROBE("R16a", "worldb-preculled", Safety::Mutating,
        {
            .kind = Kind::Call,
            .frameBudget = 5,
            .description = "BSPreCulledObjects::QWantEnabled with its flag (the byte SetEnabled writes, by its own ID) flipped and back; on VR "
                           "QUseShadowSplits with bUseShadowSplits:Umbra flipped through the Setting and back",
        },
        preCulledStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-worn-keyword: WornHasKeyword against the keywords of the armor the player's biped holds

    namespace
    {
        Step wornKeywordStep(Context& ctx)
        {
            auto& me = player();
            auto* biped = me.biped.get();
            if (!biped) {
                return Step::skip("the player has no biped");
            }
            std::vector<RE::BGSKeyword*> worn;
            std::uint32_t armors = 0;
            for (const auto& part : biped->object) {
                auto* form = part.parent.object;
                auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr;
                if (!armor) {
                    continue;
                }
                ++armors;
                auto* keywords = static_cast<RE::BGSKeywordForm*>(armor);
                for (std::uint32_t i = 0; i < keywords->GetNumKeywords(); ++i) {
                    if (auto* keyword = keywords->keywords[i]; keyword && std::ranges::find(worn, keyword) == worn.end()) {
                        worn.push_back(keyword);
                    }
                }
            }
            ctx.note("worn armor parts / keywords", std::format("{} / {}", armors, worn.size()));
            if (worn.empty()) {
                return Step::skip("the player wears no armor with keywords");
            }
            for (auto* keyword : worn) {
                if (!me.WornHasKeyword(keyword)) {
                    return Step::fail(std::format("WornHasKeyword is false for keyword {} of a worn armor", formText(keyword)));
                }
            }
            // an actor keyword: no item, worn or carried, has it
            auto* actorKeyword = RE::TESForm::GetFormByID<RE::BGSKeyword>(ACTOR_TYPE_NPC);
            if (!actorKeyword || std::ranges::find(worn, actorKeyword) != worn.end()) {
                return Step::fail("no ActorTypeNPC keyword, or a worn armor has it");
            }
            if (me.WornHasKeyword(actorKeyword)) {
                return Step::fail("WornHasKeyword is true for ActorTypeNPC, which no item has");
            }
            return Step::pass(std::format("true for the {} keywords of the worn armor, false for ActorTypeNPC", worn.size()));
        }
    }

    REBENCH_PROBE("R16a", "worldb-worn-keyword", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 5,
            .description = "TESObjectREFR::WornHasKeyword on the player: true for every keyword of the armor its biped holds, false for "
                           "ActorTypeNPC (an actor keyword)",
        },
        wornKeywordStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-marker-user: GetMarkerUser on a chair of the probe's own, before, while and after the player sits in it,
    // then with the player's reservation

    namespace
    {
        constexpr std::uint32_t MARKERS = 8;

        struct Chair
        {
            RE::NiPointer<RE::TESObjectREFR> chair;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::string seen;
            // the marker the player took, for the reservation round
            std::uint32_t marker = NONE;
            // the weapon drawn before the sit (which holsters it), read from a settled state
            bool wasDrawn = false;
            bool started = false;
            // the verdict, kept while the weapon is drawn again
            bool passed = false;
            std::string answer;
            // StopInteractingQuick put the player at the chair's exit, at once
            bool movedOut = false;
        };

        bool weaponSettled(RE::Actor& a_actor)
        {
            const auto state = a_actor.GetWeaponState();
            return state == RE::WEAPON_STATE::kSheathed || state == RE::WEAPON_STATE::kDrawn;
        }

        /**
         * The markers 0..MARKERS-1 of a_chair whose user is a_user (ExtraUsedMarkers is searched by marker: any index is
         * safe), with a_ignoreReserved.
         */
        std::vector<std::uint32_t> markersOf(RE::TESObjectREFR& a_chair, const RE::ObjectRefHandle& a_user, const bool a_ignoreReserved, std::uint32_t& a_anyUsers)
        {
            std::vector<std::uint32_t> found;
            a_anyUsers = 0;
            for (std::uint32_t marker = 0; marker < MARKERS; ++marker) {
                const auto user = a_chair.GetMarkerUser(marker, a_ignoreReserved);
                if (user) {
                    ++a_anyUsers;
                }
                if (user && user == a_user) {
                    found.push_back(marker);
                }
            }
            return found;
        }

        /**
         * The engine's AIProcess::InitLoadGameFurniture (not bound in CL), which a loaded game runs to put an actor back
         * on its furniture: SetMarkerUsed(a_marker, actor) when the actor's process occupies a_furniture, else
         * SetMarkerReserved. The smart pointer goes by value (a temporary's address): the callee releases it.
         */
        void initLoadGameFurniture(RE::Actor& a_actor, RE::TESObjectREFR& a_furniture, const std::uint32_t a_marker)
        {
            using func_t = void(RE::AIProcess*, RE::Actor*, RE::NiPointer<RE::TESObjectREFR>, std::uint32_t);
            static REL::Relocation<func_t*> func{ REL::RelocationID(609919, 2231914) };
            func(a_actor.currentProcess, &a_actor, RE::NiPointer<RE::TESObjectREFR>(&a_furniture), a_marker);
        }

        /**
         * The furniture markers the player's middle-high process keeps (current, occupied), NONE without one.
         */
        std::pair<std::uint32_t, std::uint32_t> processMarkers(RE::Actor& a_actor)
        {
            const auto* middle = a_actor.currentProcess ? a_actor.currentProcess->middleHigh : nullptr;
            return middle ? std::pair{ middle->currentFurnitureMarkerID, middle->occupiedFurnitureMarkerID } : std::pair{ NONE, NONE };
        }

        Step finishChair(Context& ctx, Chair& a_run, Step a_answer)
        {
            auto& me = player();
            if (a_run.chair && me.currentProcess && me.currentProcess->GetOccupiedFurniture() == a_run.chair->GetHandle()) {
                me.currentProcess->SetSitSleepState(&me, RE::SIT_SLEEP_STATE::kWantToStand);
                me.StopInteractingQuick(true, true, true);
            }
            if (a_run.wasDrawn && !me.GetWeaponMagicDrawn()) {
                me.DrawWeaponMagicHands(true);
            }
            // the reservation lives in the chair's own extra data and goes with it
            remove(ctx, a_run.chair);
            return a_answer;
        }

        /**
         * The sitting player at exactly one marker, the one its process keeps. VR's TESFurniture::Activate seats the
         * player by the quick path (PlayerCharacter's virtual 0xCD, Actor::InitializeChairBedQuickAnim), which marks no
         * marker: there the engine's load-game restore marks it first, as a loaded save would.
         */
        std::optional<std::string> checkSitting(Context& ctx, Chair& a_run)
        {
            auto& me = player();
            const auto playerHandle = me.GetHandle();
            const auto [current, occupied] = processMarkers(me);
            std::uint32_t users = 0;
            auto taken = markersOf(*a_run.chair, playerHandle, false, users);
            a_run.seen += std::format(" sitting: the player's markers {} ({} users), the process's markers current {} occupied {};",
                taken.size(),
                users,
                static_cast<std::int32_t>(current),
                static_cast<std::int32_t>(occupied));
            if (users == 0 && REL::Module::IsVR()) {
                a_run.marker = occupied != NONE ? occupied : current;
                if (a_run.marker == NONE) {
                    return "VR's quick sit left the player's process without a furniture marker";
                }
                initLoadGameFurniture(me, *a_run.chair, a_run.marker);
                taken = markersOf(*a_run.chair, playerHandle, false, users);
                a_run.seen +=
                    std::format(" VR's quick sit took no marker; after InitLoadGameFurniture({}): the player's markers {} ({} users);", a_run.marker, taken.size(), users);
            }
            std::uint32_t usersIgnoring = 0;
            const auto takenIgnoring = markersOf(*a_run.chair, playerHandle, true, usersIgnoring);
            a_run.seen += std::format(" ignoring reservations {};", takenIgnoring.size());
            ctx.note("marker users", a_run.seen);
            if (taken.size() != 1 || users != 1 || takenIgnoring != taken) {
                return "GetMarkerUser doesn't name the player at exactly one marker of the chair it sits in";
            }
            if (taken[0] != current && taken[0] != occupied) {
                return std::format("GetMarkerUser names the player at marker {}, not the one its process keeps", taken[0]);
            }
            a_run.marker = taken[0];
            return std::nullopt;
        }

        /**
         * After the player stood up: no user; then InitLoadGameFurniture on a chair the player no longer occupies
         * reserves the marker, which GetMarkerUser names unless a_ignoreReserved.
         */
        std::optional<std::string> checkReserved(Context& ctx, Chair& a_run)
        {
            auto& me = player();
            const auto playerHandle = me.GetHandle();
            std::uint32_t users = 0;
            const auto after = markersOf(*a_run.chair, playerHandle, false, users);
            a_run.seen += std::format(" stood up: {} users;", users);
            if (!after.empty() || users != 0) {
                ctx.note("marker users", a_run.seen);
                return "GetMarkerUser still names a user after the player stood up";
            }
            if (me.currentProcess->GetOccupiedFurniture() == a_run.chair->GetHandle()) {
                ctx.note("marker users", a_run.seen);
                return "the player still occupies the chair after StopInteractingQuick: the reservation round can't run";
            }
            initLoadGameFurniture(me, *a_run.chair, a_run.marker);
            const auto reserved = markersOf(*a_run.chair, playerHandle, false, users);
            std::uint32_t usersIgnoring = 0;
            const auto reservedIgnoring = markersOf(*a_run.chair, playerHandle, true, usersIgnoring);
            a_run.seen +=
                std::format(" reserved: the player's markers {} ({} users), ignoring reservations {} ({} users)", reserved.size(), users, reservedIgnoring.size(), usersIgnoring);
            ctx.note("marker users", a_run.seen);
            if (reserved.size() != 1 || reserved[0] != a_run.marker || users != 1) {
                return "GetMarkerUser doesn't name the player at the marker reserved for it";
            }
            if (usersIgnoring != 0) {
                return "GetMarkerUser with a_ignoreReserved names the reserving player";
            }
            return std::nullopt;
        }

        Step chairStep(Context& ctx)
        {
            auto& run = ctx.state<Chair>();
            auto& me = player();
            const auto playerHandle = me.GetHandle();
            std::uint32_t users = 0;
            switch (run.phase) {
            case 0:
                if (!run.started) {
                    if (!weaponSettled(me) && ctx.frame() < 300) {
                        return Step::next();
                    }
                    run.wasDrawn = me.GetWeaponMagicDrawn();
                    run.started = true;
                }
                for (auto* furniture : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESFurniture>()) {
                    if (furniture && containsNoCase(furniture->GetFullName() ? furniture->GetFullName() : "", "Chair") && furniture->GetModel() && *furniture->GetModel()) {
                        run.chair = place(ctx, *furniture, 0.0f, 100.0f, me.data.angle.z);
                        break;
                    }
                }
                if (!run.chair) {
                    return Step::fail("no chair was placed");
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            case 1: {
                if (!run.chair->Get3D()) {
                    return ctx.frame() < run.since + 600 ? Step::next() : finishChair(ctx, run, Step::fail("the chair has no 3D"));
                }
                const auto before = markersOf(*run.chair, playerHandle, false, users);
                run.seen += std::format("free: {} users;", users);
                if (users != 0) {
                    return finishChair(ctx, run, Step::fail("GetMarkerUser names a user of a chair nobody sits in"));
                }
                run.chair->ActivateRef(&me, nullptr, 1, false, false, false);
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            }
            case 2: {
                if (!me.currentProcess) {
                    return finishChair(ctx, run, Step::fail("the player has no AI process"));
                }
                if (me.currentProcess->GetOccupiedFurniture() != run.chair->GetHandle()) {
                    return ctx.frame() < run.since + 600 ? Step::next() : finishChair(ctx, run, Step::skip("the player didn't sit down: GetMarkerUser not judged with a user"));
                }
                // a few frames for the sit to take its marker
                if (ctx.frame() < run.since + 30) {
                    return Step::next();
                }
                if (const auto why = checkSitting(ctx, run)) {
                    return finishChair(ctx, run, Step::fail(*why));
                }
                me.currentProcess->SetSitSleepState(&me, RE::SIT_SLEEP_STATE::kWantToStand);
                // without a_instant neither the move nor the 3D's update happens; with it both do, in the same frame
                const auto seat = me.data.location;
                me.StopInteractingQuick(false, true, true);
                const float slow = (me.data.location - seat).Length();
                me.StopInteractingQuick(true, true, true);
                const float instant = (me.data.location - seat).Length();
                ctx.note("moved by StopInteractingQuick", std::format("{:.1f} without a_instant, {:.1f} with it", slow, instant));
                if (slow > 0.1f) {
                    return finishChair(ctx, run, Step::fail("StopInteractingQuick moves the player without a_instant"));
                }
                run.movedOut = instant > 1.0f;
                run.since = ctx.frame();
                run.phase = 3;
                return Step::next();
            }
            case 3: {
                if (ctx.frame() < run.since + 30) {
                    return Step::next();
                }
                auto why = checkReserved(ctx, run);
                if (!why && !run.movedOut) {
                    why = "StopInteractingQuick with a_instant and a_moveActor left the player on the seat";
                }
                run.passed = !why;
                run.answer = why ? *why : "no user, the player at the marker its process keeps while it sits, none after, then its reservation unless ignored";
                run.since = ctx.frame();
                run.phase = 4;
                return Step::next();
            }
            default: {
                // the sit holstered the weapon: drawn again from a settled state, as it was before
                if (run.wasDrawn && !me.GetWeaponMagicDrawn() && ctx.frame() < run.since + 300) {
                    if (weaponSettled(me)) {
                        me.DrawWeaponMagicHands(true);
                    }
                    return Step::next();
                }
                if (!weaponSettled(me) && ctx.frame() < run.since + 400) {
                    return Step::next();
                }
                return finishChair(ctx, run, run.passed ? Step::pass(run.answer) : Step::fail(run.answer));
            }
            }
        }
    }

    REBENCH_PROBE("R16a", "worldb-marker-user", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 2100,
            .description = "TESObjectREFR::GetMarkerUser on a chair of the probe's own: no user; the player at exactly the marker its process keeps while "
                           "AIProcess::GetOccupiedFurniture (tested) says it sits there (VR: after the engine's InitLoadGameFurniture, as VR's quick sit marks "
                           "none); none after StopInteractingQuick; then the player's reservation by InitLoadGameFurniture, unless a_ignoreReserved",
        },
        chairStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-materials: ApplyMaterials on a toolbox's 3D, judged by the engine's ApplyMaterialData calls it reaches

    namespace
    {
        /**
         * Every call of BSShaderData::ApplyMaterialData (its start, `test rdx, rdx; je rel32`, can't take a hook); one of
         * them is in LoadAndApplyMaterialData, which the material walk of ApplyMaterials calls for each geometry.
         */
        re::WatchSpec materialDataSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(108626, 2316352) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ { { 0x53589, 0x38f693, 0x27c451b, 0x289af1f },
                { 0x201c82, 0x453ff7, 0x2014322, 0x20198e2, 0x20dba7f },
                { 0x256672, 0x4a8147, 0x21714c2, 0x2176a82, 0x2238b9f },
                { 0x541d9, 0x375d83, 0x279849b, 0x28b385f } } };
            return { .binding = "BSShaderData::ApplyMaterialData", .function = at.address(), .sites = sitesOf(SITES) };
        }

        struct Materials
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        /**
         * The geometries under a_root whose shader property names a material file: what LoadAndApplyMaterialData loads.
         */
        std::uint32_t namedGeometries(RE::NiAVObject* a_root)
        {
            std::uint32_t count = 0;
            forEachObject(a_root, [&](RE::NiAVObject& a_object) {
                auto* geometry = a_object.IsGeometry();
                auto* property = geometry ? geometry->properties[1].get() : nullptr;
                if (property && !property->name.empty()) {
                    ++count;
                }
            });
            return count;
        }

        Step materialsStep(Context& ctx)
        {
            auto& run = ctx.state<Materials>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, run.box);
                return a_answer;
            };
            if (run.phase == 0) {
                run.box = placeForm(ctx, TOOLBOX, 0.0f);
                if (!run.box) {
                    return Step::fail("the toolbox wasn't placed");
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            }
            auto* root = run.box->Get3D();
            if (!root) {
                return ctx.frame() < run.since + PLACING_FRAMES ? Step::next() : finish(Step::fail("the toolbox got no 3D"));
            }
            const auto spec = materialDataSpec();
            auto& watch = *installAll(ctx, { spec })[0];
            if (!watch.written()) {
                return finish(Step::fail("no ApplyMaterialData watch: " + watch.failure()));
            }
            watch.clear();
            // each call: is the geometry under the toolbox's root, and what class is it
            keepText(watch, [root](const re::WatchCall& a_call) {
                auto* object = reinterpret_cast<RE::NiAVObject*>(a_call.args[1]);
                const bool under = isUnder(object, root);
                const bool geometry = object && object->IsGeometry();
                return std::format("{}{}{}", under ? "under " : "elsewhere ", geometry ? "" : "not geometry ", className(object));
            });
            const auto expected = namedGeometries(root);
            const auto thread = GetCurrentThreadId();
            RE::BSShaderData::ApplyMaterials(root);
            std::uint32_t ours = 0;
            std::string seen;
            for (const auto& call : watch.recent()) {
                if (call.thread != thread) {
                    continue;
                }
                const auto text = keptText(watch, call);
                seen += " " + text;
                if (text.find("not geometry") != std::string::npos) {
                    ctx.note("ApplyMaterialData calls", seen);
                    return finish(Step::fail("ApplyMaterialData got something other than a geometry: " + text));
                }
                if (text.starts_with("under")) {
                    ++ours;
                }
            }
            ctx.note("ApplyMaterialData calls", seen);
            ctx.note("geometries with a material name / ApplyMaterialData on them", std::format("{} / {}", expected, ours));
            if (expected == 0) {
                return finish(Step::skip("the toolbox's geometries name no material: the walk has nothing to apply"));
            }
            if (ours == 0) {
                return finish(Step::fail("ApplyMaterials on the toolbox's 3D reached no ApplyMaterialData of its geometries"));
            }
            return finish(Step::pass(std::format("ApplyMaterials walked the toolbox: ApplyMaterialData on {} of its geometries", ours)));
        }
    }

    REBENCH_PROBE("R16a", "worldb-materials", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "BSShaderData::ApplyMaterials on a toolbox's 3D: watches on every call of ApplyMaterialData see the engine's "
                           "material walk apply each material-named geometry under that root (a BSGeometry by RTTI)",
        },
        materialsStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-inventory-add: BGSInventoryList::AddItem watched while one toolbox of the probe's own copies its inventory
    // into another

    namespace
    {
        // bobby pins: an item every runtime has, which stacks
        constexpr RE::TESFormID BOBBY_PIN = 0xA;

        re::WatchSpec addItemSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(29892, 2194161) };
            return { .binding = "BGSInventoryList::AddItem", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        struct Added
        {
            const void* list = nullptr;
            const RE::TESBoundObject* object = nullptr;
            std::uint32_t thread = 0;
        };

        struct Inventory
        {
            RE::NiPointer<RE::TESObjectREFR> source;
            RE::NiPointer<RE::TESObjectREFR> target;
            std::shared_ptr<std::mutex> lock = std::make_shared<std::mutex>();
            std::shared_ptr<std::vector<Added>> added = std::make_shared<std::vector<Added>>();
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        /**
         * The objects of a_reference's inventory list (none without one).
         */
        std::vector<const RE::TESBoundObject*> objectsOf(const RE::TESObjectREFR& a_reference)
        {
            std::vector<const RE::TESBoundObject*> objects;
            if (const auto* list = a_reference.inventoryList) {
                for (const auto& item : list->data) {
                    objects.push_back(item.object);
                }
            }
            return objects;
        }

        /**
         * TESObjectREFR::CopyInventoryList (tested) hands each item of the source's list to the target list's
         * AddItem(BGSInventoryItem&) (VR 0x3E4D74 in CopyInventoryList(BGSInventoryList&, bool)): with a pistol and bobby
         * pins in the source, the watch sees two calls on the target's list, each object then in it. A container
         * building its list from its base doesn't call it (no call seen in a full run).
         */
        Step inventoryStep(Context& ctx)
        {
            auto& run = ctx.state<Inventory>();
            const auto finish = [&](Step a_answer) {
                remove(ctx, run.target);
                remove(ctx, run.source);
                return a_answer;
            };
            switch (run.phase) {
            case 0:
                run.source = placeForm(ctx, TOOLBOX, -60.0f);
                run.target = placeForm(ctx, TOOLBOX, 60.0f);
                if (!run.source || !run.target) {
                    return finish(Step::fail("the toolboxes weren't placed"));
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            case 1: {
                if (!run.source->extraList || !run.target->extraList) {
                    return ctx.frame() < run.since + PLACING_FRAMES ? Step::next() : finish(Step::fail("the toolboxes got no extra data"));
                }
                auto* pistol = RE::TESForm::GetFormByID<RE::TESBoundObject>(PISTOL);
                auto* pins = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
                if (!pistol || !pins) {
                    return finish(Step::fail("no 10mm pistol or bobby pin form"));
                }
                run.source->AddObjectToContainer(pistol, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                run.source->AddObjectToContainer(pins, nullptr, 3, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                const auto given = objectsOf(*run.source);
                ctx.note("source's objects", std::to_string(given.size()));
                // a toolbox's base can bring items of its own (VR's install gives it one): the two must be among them
                if (std::ranges::find(given, pistol) == given.end() || std::ranges::find(given, pins) == given.end()) {
                    return finish(Step::fail("AddObjectToContainer didn't give the source toolbox its two items"));
                }
                auto& watch = *installAll(ctx, { addItemSpec() })[0];
                if (!watch.written()) {
                    return finish(Step::fail("no AddItem watch: " + watch.failure()));
                }
                watch.clear();
                auto lock = run.lock;
                auto added = run.added;
                // the item is the caller's: its object is read while the call runs
                watch.setAfter([lock, added](const re::WatchCall& a_call) {
                    const auto* item = reinterpret_cast<const RE::BGSInventoryItem*>(a_call.args[1]);
                    const std::scoped_lock hold(*lock);
                    added->push_back({ reinterpret_cast<const void*>(a_call.args[0]), item ? item->object : nullptr, a_call.thread });
                });
                const auto thread = GetCurrentThreadId();
                run.source->CopyInventoryList(run.target.get(), true, false);
                watch.setAfter({});
                std::vector<Added> calls;
                {
                    const std::scoped_lock hold(*run.lock);
                    calls = *run.added;
                    run.added->clear();
                }
                const auto* list = run.target->inventoryList;
                const auto copied = objectsOf(*run.target);
                std::uint32_t ours = 0;
                std::uint32_t found = 0;
                std::uint32_t fromSource = 0;
                for (const auto& call : calls) {
                    if (call.thread != thread || !list || call.list != list) {
                        continue;
                    }
                    if (!call.object) {
                        return finish(Step::fail("AddItem got an item with no object"));
                    }
                    ++ours;
                    found += std::ranges::find(copied, call.object) != copied.end() ? 1 : 0;
                    fromSource += std::ranges::find(given, call.object) != given.end() ? 1 : 0;
                }
                ctx.note("AddItem calls / on the target's list / their objects in it / from the source", std::format("{} / {} / {} / {}", calls.size(), ours, found, fromSource));
                if (!list) {
                    return finish(Step::fail("CopyInventoryList left the target without an inventory list"));
                }
                if (ours != given.size()) {
                    return finish(Step::fail(std::format("CopyInventoryList of {} items made {} AddItem calls on the target's list", given.size(), ours)));
                }
                if (found != ours || fromSource != ours) {
                    return finish(Step::fail("an object AddItem added isn't in the target's list, or isn't one of the source's"));
                }
                return finish(Step::pass(std::format("{} AddItem calls on the target's list, each a source object now in it", ours)));
            }
            default:
                return finish(Step::fail("no such phase"));
            }
        }
    }

    REBENCH_PROBE("R16a", "worldb-inventory-add", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "a watch on BGSInventoryList::AddItem(BGSInventoryItem&) while TESObjectREFR::CopyInventoryList (tested) copies a toolbox of the "
                           "probe's own (a pistol, bobby pins) into another: one call per item on the target's list, each a source object then in it",
        },
        inventoryStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-cloth: BSClothExtraData::SetWorld and ProcessLists::UpdateClothLOD watched while a settler of the probe's
    // own wears an outfit with Havok cloth

    namespace
    {
        // Fallout4.esm outfits whose male and female meshes both hold BSClothExtraData (read off the meshes archive):
        // ArmorPrestonGarveyOutfit, Clothes_InstituteLabCoat_yellowsleeves, ClothesValentineCoat. No static in
        // Fallout4.esm has cloth: its flags are animated, not cloth.
        constexpr std::array<RE::TESFormID, 3> CLOTH_OUTFITS{ 0x1F17B, 0x1B350A, 0xE2E2C };
        constexpr std::uint32_t OUTFIT_FRAMES = 300;
        constexpr std::size_t LOD_KEPT = 64;

        re::WatchSpec setWorldSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(19064, 2278307) };
            return { .binding = "BSClothExtraData::SetWorld", .function = at.address(), .prologues = { "405356574155", "405356574154", "405356574154", "405356574155" } };
        }

        /**
         * UpdateClothLOD(this, Actor&, float distSq, float, uint32_t& count, float& timing): the floats in xmm2 and
         * xmm3, the references in the fifth and sixth slots (on the stack). JobListManager's actor update calls it for
         * each high actor with distSq = |camera position - actor's location|^2 (PlayerCamera::GetCameraPosition).
         */
        re::WatchSpec clothLodSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(440241, 2234079) };
            return { .binding = "ProcessLists::UpdateClothLOD",
                .function = at.address(),
                .prologues = { "4053554883EC68", "4055574883EC68", "4055574883EC68", "4053564883EC68" },
                .shape = re::WatchShape::ThisIntTwoFloats };
        }

        // one UpdateClothLOD call on the probe's settler, copied while the call ran
        struct LodCall
        {
            std::uint64_t self = 0;
            float distSq = 0.0f;
            float scale = 0.0f;
            bool references = false;
            std::uint32_t countAfter = 0;
            std::uint32_t thread = 0;
        };

        struct Cloth
        {
            RE::ObjectRefHandle settler;
            std::size_t outfit = 0;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
            std::shared_ptr<std::mutex> lock = std::make_shared<std::mutex>();
            std::shared_ptr<std::vector<LodCall>> lod = std::make_shared<std::vector<LodCall>>();
        };

        /**
         * The BSClothExtraData objects in a_root's subtree (by RTTI).
         */
        std::vector<const void*> clothIn(RE::NiAVObject* a_root)
        {
            std::vector<const void*> found;
            forEachObject(a_root, [&](RE::NiAVObject& a_object) {
                if (!a_object.extra) {
                    return;
                }
                for (auto* extra : *a_object.extra) {
                    if (extra && className(extra) == "BSClothExtraData") {
                        found.push_back(extra);
                    }
                }
            });
            return found;
        }

        /**
         * Gives a_actor outfit a_index of CLOTH_OUTFITS and equips it; false when the form is missing.
         */
        bool wearOutfit(Context& ctx, RE::Actor& a_actor, const std::size_t a_index)
        {
            auto* outfit = RE::TESForm::GetFormByID<RE::TESObjectARMO>(CLOTH_OUTFITS[a_index]);
            if (!outfit) {
                return false;
            }
            a_actor.AddObjectToContainer(outfit, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            RE::ActorEquipManager::GetSingleton()->EquipObject(&a_actor, RE::BGSObjectInstance{ outfit, nullptr }, 0, 1, nullptr, false, false, false, true, false);
            ctx.note("outfit", formText(outfit));
            return true;
        }

        /**
         * SetWorld: every call a cloth extra into an hclBSWorld or out (null), the settler's cloth among them.
         */
        std::optional<std::string> judgeSetWorld(Context& ctx, const re::Watch& a_watch, const std::vector<const void*>& a_ours)
        {
            std::uint32_t onOurs = 0;
            std::string seen;
            for (const auto& call : a_watch.recent()) {
                const auto text = keptText(a_watch, call);
                if (seen.size() < 600) {
                    seen += " " + text;
                }
                if (!text.starts_with("BSClothExtraData -> ") || !(text.ends_with("-> null") || text.find("hclBSWorld") != std::string::npos)) {
                    ctx.note("SetWorld calls", seen);
                    return "SetWorld ran on something other than a cloth extra and a cloth world: " + text;
                }
                if (std::ranges::find(a_ours, reinterpret_cast<const void*>(call.args[0])) != a_ours.end()) {
                    ++onOurs;
                }
            }
            ctx.note("SetWorld calls", seen);
            ctx.note("SetWorld calls / the settler's cloth extras / recent calls on them", std::format("{} / {} / {}", a_watch.calls(), a_ours.size(), onOurs));
            if (onOurs == 0) {
                return "the settler's cloth got no SetWorld call";
            }
            return std::nullopt;
        }

        /**
         * UpdateClothLOD: on ProcessLists' singleton, for the settler, with distSq the square of its distance to the
         * camera (now, within 10% or 40 units) and both references given.
         */
        std::optional<std::string> judgeClothLod(Context& ctx, const std::vector<LodCall>& a_calls, RE::Actor& a_actor)
        {
            if (a_calls.empty()) {
                return "UpdateClothLOD never ran for the settler that wears cloth";
            }
            RE::NiPoint3 camera;
            RE::PlayerCamera::GetSingleton()->GetCameraPosition(camera, true);
            const auto offset = a_actor.data.location - camera;
            const float expected = std::sqrt(offset.x * offset.x + offset.y * offset.y + offset.z * offset.z);
            const auto& last = a_calls.back();
            const float given = std::sqrt((std::max)(last.distSq, 0.0f));
            ctx.note("UpdateClothLOD",
                std::format("{} calls for the settler; last: distance {:.1f} (camera to settler now {:.1f}), scale {:.4f}, count after {}, on the game thread {}",
                    a_calls.size(),
                    given,
                    expected,
                    last.scale,
                    last.countAfter,
                    last.thread == GetCurrentThreadId()));
            const auto singleton = reinterpret_cast<std::uint64_t>(RE::ProcessLists::GetSingleton());
            for (const auto& call : a_calls) {
                if (call.self != singleton) {
                    return "UpdateClothLOD was called on something other than ProcessLists' singleton";
                }
                if (!call.references) {
                    return "UpdateClothLOD got a null count or timing reference";
                }
            }
            if (std::abs(given - expected) > (std::max)(40.0f, expected * 0.1f)) {
                return std::format("UpdateClothLOD's distance {:.1f} isn't the settler's distance to the camera ({:.1f})", given, expected);
            }
            return std::nullopt;
        }

        Step clothStep(Context& ctx)
        {
            auto& run = ctx.state<Cloth>();
            auto& setWorld = *installAll(ctx, { setWorldSpec() })[0];
            auto& clothLod = *installAll(ctx, { clothLodSpec() })[0];
            const auto finish = [&](Step a_answer) {
                clothLod.setAfter({});
                removeSettler(ctx, run.settler);
                return a_answer;
            };
            if (!setWorld.written() || !clothLod.written()) {
                return finish(Step::fail("no watch: SetWorld " + setWorld.failure() + "; UpdateClothLOD " + clothLod.failure()));
            }
            if (run.phase == 0) {
                run.settler = placeSettler(ctx);
                if (!run.settler) {
                    return Step::fail("the settler wasn't placed");
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor) {
                return finish(Step::fail("the settler is gone"));
            }
            if (run.phase == 1) {
                if (!actor->Get3D() || !actor->currentProcess || !actor->currentProcess->middleHigh) {
                    return ctx.frame() < run.since + PLACING_FRAMES ? Step::next() : finish(Step::fail("the settler got no 3D or high process"));
                }
                setWorld.clear();
                // each call while it runs: the extra's class, and the world's (null when the cloth leaves its world)
                keepText(setWorld, [](const re::WatchCall& a_call) {
                    const auto* world = reinterpret_cast<const void*>(a_call.args[1]);
                    return std::format("{} -> {}", className(reinterpret_cast<const void*>(a_call.args[0])), world ? className(world) : "null");
                });
                clothLod.clear();
                {
                    const std::scoped_lock hold(*run.lock);
                    run.lod->clear();
                }
                const auto mine = reinterpret_cast<std::uint64_t>(actor);
                auto lock = run.lock;
                auto lod = run.lod;
                // the count and timing are the caller's locals: read while the call runs
                clothLod.setAfter([mine, lock, lod](const re::WatchCall& a_call) {
                    if (a_call.args[1] != mine) {
                        return;
                    }
                    const auto* count = reinterpret_cast<const std::uint32_t*>(a_call.args[4]);
                    LodCall call{ .self = a_call.args[0],
                        .distSq = a_call.floats[0],
                        .scale = a_call.floats[1],
                        .references = count && a_call.args[5],
                        .countAfter = count ? *count : 0,
                        .thread = a_call.thread };
                    const std::scoped_lock hold(*lock);
                    if (lod->size() >= LOD_KEPT) {
                        lod->erase(lod->begin());
                    }
                    lod->push_back(call);
                });
                if (!wearOutfit(ctx, *actor, run.outfit)) {
                    return finish(Step::fail(std::format("no outfit form {:08X}", CLOTH_OUTFITS[run.outfit])));
                }
                run.since = ctx.frame();
                run.phase = 2;
                return Step::next();
            }
            // the outfit's cloth in the settler's 3D, and the engine's calls on it for a while
            const auto ours = clothIn(actor->Get3D());
            std::vector<LodCall> lod;
            {
                const std::scoped_lock hold(*run.lock);
                lod = *run.lod;
            }
            if (ours.empty() || lod.size() < 3) {
                if (ctx.frame() < run.since + OUTFIT_FRAMES) {
                    return Step::next();
                }
                if (ours.empty() && run.outfit + 1 < CLOTH_OUTFITS.size()) {
                    ctx.note(std::format("outfit {:08X}", CLOTH_OUTFITS[run.outfit]), "no BSClothExtraData in the settler's 3D");
                    ++run.outfit;
                    run.phase = 1;
                    return Step::next();
                }
                if (ours.empty()) {
                    return finish(Step::skip("none of the cloth outfits put a BSClothExtraData in the settler's 3D (a mesh replaced?): not judged"));
                }
            }
            if (const auto why = firstOf({ judgeSetWorld(ctx, setWorld, ours), judgeClothLod(ctx, lod, *actor) })) {
                return finish(Step::fail(*why));
            }
            return finish(
                Step::pass(std::format("the settler's cloth into a cloth world by SetWorld; UpdateClothLOD on ProcessLists for it at its camera distance ({} calls)", lod.size())));
        }
    }

    REBENCH_PROBE("R16a", "worldb-cloth", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 3 * OUTFIT_FRAMES + 60,
            .description = "a settler of the probe's own in an outfit with Havok cloth (Preston's, by form ID): watches see BSClothExtraData::SetWorld on its "
                           "cloth extras (RTTI) into an hclBSWorld or out, and ProcessLists::UpdateClothLOD on the singleton for it with distSq its squared "
                           "distance to PlayerCamera::GetCameraPosition (tested)",
        },
        clothStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-travel-command: FindTravelCommandLocation with no commanded actor, then with a settler of the probe's own

    namespace
    {
        struct Travel
        {
            RE::ObjectRefHandle settler;
            std::uint32_t phase = 0;
            std::uint32_t since = 0;
        };

        Step travelStep(Context& ctx)
        {
            auto& run = ctx.state<Travel>();
            auto& me = player();
            const auto finish = [&](Step a_answer) {
                me.actorDoingPlayerCommand = RE::ActorHandle{};
                removeSettler(ctx, run.settler);
                return a_answer;
            };
            if (run.phase == 0) {
                if (me.actorDoingPlayerCommand) {
                    return Step::skip("the player commands a companion already");
                }
                // no commanded actor: the search returns at once with the (cleared) wait marker
                const auto none = me.FindTravelCommandLocation();
                ctx.note("no commanded actor", std::format("{:X} (wait marker {:X})", none.native_handle(), me.commandWaitMarker.native_handle()));
                if (none || none != me.commandWaitMarker) {
                    return Step::fail("FindTravelCommandLocation without a commanded actor gives a location, or not the wait marker");
                }
                run.settler = placeSettler(ctx);
                if (!run.settler) {
                    return Step::fail("the settler wasn't placed");
                }
                run.since = ctx.frame();
                run.phase = 1;
                return Step::next();
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            if (!actor || !actor->currentProcess || !actor->Get3D()) {
                return ctx.frame() < run.since + PLACING_FRAMES ? Step::next() : finish(Step::fail("the settler got no AI or 3D"));
            }
            me.actorDoingPlayerCommand = RE::ActorHandle(actor);
            const bool commanding = me.GetActorDoingPlayerCommand() == actor;
            const auto found = me.FindTravelCommandLocation();
            const auto marker = me.commandWaitMarker;
            const auto location = found ? found.get() : RE::NiPointer<RE::TESObjectREFR>();
            std::string where = "none";
            bool ahead = false;
            if (location) {
                const auto offset = location->data.location - me.data.location;
                ahead = offset.x * std::sin(me.data.angle.z) + offset.y * std::cos(me.data.angle.z) > 0.0f;
                where = std::format("{} at ({:.0f}, {:.0f}, {:.0f}), base {}, in the player's cell {}, ahead {}",
                    formText(location.get()),
                    location->data.location.x,
                    location->data.location.y,
                    location->data.location.z,
                    formText(location->GetObjectReference()),
                    location->GetParentCell() == me.GetParentCell(),
                    ahead);
            }
            ctx.note("commanding the settler",
                std::format("GetActorDoingPlayerCommand is it {}; location {:X} = {} (wait marker {:X})", commanding, found.native_handle(), where, marker.native_handle()));
            if (!commanding) {
                return finish(Step::fail("the tested GetActorDoingPlayerCommand doesn't give the settler set as commanded"));
            }
            if (found != marker) {
                return finish(Step::fail("FindTravelCommandLocation's handle isn't the wait marker it keeps"));
            }
            if (!location) {
                return finish(Step::skip("the search found no location in front of the player: not judged with one"));
            }
            if (location->GetParentCell() != me.GetParentCell()) {
                return finish(Step::fail("the travel location isn't in the player's cell"));
            }
            return finish(Step::pass("no location without a commanded actor; with one, a marker in the player's cell, the handle kept"));
        }
    }

    REBENCH_PROBE("R16a", "worldb-travel-command", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 20,
            .description = "PlayerCharacter::FindTravelCommandLocation: empty with no commanded actor; with a settler of the probe's own as "
                           "actorDoingPlayerCommand (seen by the tested GetActorDoingPlayerCommand), the wait marker it keeps, a reference in "
                           "the player's cell",
        },
        travelStep);

    // ------------------------------------------------------------------------------------------------------------------
    // worldb-camera-cell (byName): the camera body's move to the new cell's world, watched across coc Vault81Entry and back

    namespace
    {
        /**
         * The call of MovePhysicsBodyToWorld in PlayerCharacter::SetParentCell (vtable slot BF), its one caller: its start,
         * `test r8, r8; je rel32`, can't take a hook.
         */
        re::WatchSpec moveBodySpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(758667, 2248395, 0x12CE290) };
            static const std::array<std::vector<std::uintptr_t>, 4> SITES{ { { 0xea0490 }, { 0xcd671c }, { 0xd5c73c }, { 0xf098ac } } };
            return { .binding = "PlayerCamera::MovePhysicsBodyToWorld", .function = at.address(), .sites = sitesOf(SITES) };
        }

        re::WatchSpec bodyPosSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(516861, 2248396) };
            return { .binding = "PlayerCamera::UpdateCameraRigidBodyPos",
                .function = at.address(),
                .prologues = { "488BC4554881EC80000000", "488BC4564157", "488BC4564157", "488BC4554881EC80000000" } };
        }

        bool loading()
        {
            const auto* ui = RE::UI::GetSingleton();
            return ui && ui->GetMenuOpen("LoadingMenu");
        }

        struct CellMove
        {
            RE::TESObjectCELL* start = nullptr;
            RE::TESObjectCELL* there = nullptr;
            std::vector<re::Watch*> watches;
            std::uint32_t phase = 0;
            std::uint32_t mark = 0;
            std::string outcome;
            bool failed = false;
        };

        /**
         * The watches' calls over one coc: MovePhysicsBodyToWorld on the player camera into a_to (from a_from), and
         * UpdateCameraRigidBodyPos on the camera; the camera's world then a_to's when the camera has a body.
         */
        std::optional<std::string> judgeMove(Context& ctx, CellMove& a_move, RE::TESObjectCELL* a_from, RE::TESObjectCELL* a_to, const char* a_leg)
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto calls = a_move.watches[0]->recent();
            const bool intoTo = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(camera) && a_call.args[2] == reinterpret_cast<std::uint64_t>(a_to);
            });
            const bool fromFrom = std::ranges::any_of(calls, [&](const re::WatchCall& a_call) {
                return a_call.args[1] == reinterpret_cast<std::uint64_t>(a_from);
            });
            const auto positions = a_move.watches[1]->recent();
            const bool onCamera = !positions.empty() && std::ranges::all_of(positions, [&](const re::WatchCall& a_call) {
                return a_call.args[0] == reinterpret_cast<std::uint64_t>(camera);
            });
            const auto* world = a_to && a_to->GetbhkWorld() ? RE::hknpBSWorld::FromBhkWorld(a_to->GetbhkWorld()) : nullptr;
            const bool cameraWorld = camera && camera->physicsWorld.get() == world;
            ctx.note(a_leg,
                std::format("MovePhysicsBodyToWorld {} calls, into the new cell {}, from the old {}; UpdateCameraRigidBodyPos {} calls, all on the camera {}; "
                            "the camera's world the new cell's {}",
                    a_move.watches[0]->calls(),
                    intoTo,
                    fromFrom,
                    a_move.watches[1]->calls(),
                    onCamera,
                    cameraWorld));
            if (positions.empty()) {
                ctx.note("PlayerCamera::UpdateCameraRigidBodyPos", std::format("{}: 0 calls, not judged on this leg", a_leg));
            }
            if (!intoTo) {
                return std::format("{}: SetParentCell's MovePhysicsBodyToWorld call didn't carry the camera and the new cell", a_leg);
            }
            if (!positions.empty() && !onCamera) {
                return std::format("{}: UpdateCameraRigidBodyPos ran on something other than the player camera", a_leg);
            }
            return std::nullopt;
        }

        Step cellStep(Context& ctx)
        {
            auto& move = ctx.state<CellMove>();
            auto* cell = player().GetParentCell();
            switch (move.phase) {
            case 0:
                if (!cell || !cell->IsInterior() || !cell->GetbhkWorld()) {
                    return Step::skip("needs an interior cell with a physics world to start from (qasmoke)");
                }
                move.start = cell;
                move.watches = installAll(ctx, { moveBodySpec(), bodyPosSpec() });
                for (auto* watch : move.watches) {
                    if (!watch->written()) {
                        return Step::fail("a camera watch wasn't written: " + watch->failure());
                    }
                    watch->clear();
                }
                RE::Console::ExecuteCommand("coc Vault81Entry");
                move.mark = ctx.frame();
                move.phase = 1;
                return Step::next();
            case 1:
                if (loading() || cell == move.start || !cell || !cell->GetbhkWorld()) {
                    return ctx.frame() < move.mark + 3000 ? Step::next() : Step::fail("coc Vault81Entry didn't arrive");
                }
                move.there = cell;
                move.mark = ctx.frame();
                move.phase = 2;
                return Step::next();
            case 2:
                if (ctx.frame() < move.mark + 60) {
                    return Step::next();
                }
                if (const auto why = judgeMove(ctx, move, move.start, move.there, "there")) {
                    move.outcome = *why;
                    move.failed = true;
                }
                for (auto* watch : move.watches) {
                    watch->clear();
                }
                RE::Console::ExecuteCommand("coc qasmoke");
                move.mark = ctx.frame();
                move.phase = 3;
                return Step::next();
            case 3:
                if (loading() || cell == move.there || !cell || !cell->GetbhkWorld()) {
                    return ctx.frame() < move.mark + 3000 ? Step::next() : Step::fail("coc qasmoke didn't arrive");
                }
                move.mark = ctx.frame();
                move.phase = 4;
                return Step::next();
            default:
                if (ctx.frame() < move.mark + 60) {
                    return Step::next();
                }
                if (const auto why = judgeMove(ctx, move, move.there, cell, "back")) {
                    move.outcome = move.failed ? move.outcome : *why;
                    move.failed = true;
                }
                return move.failed ? Step::fail(move.outcome) : Step::pass("SetParentCell moved the camera body into each new cell's world and placed it");
            }
        }
    }

    REBENCH_PROBE("R16a", "worldb-camera-cell", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 6400,
            .byName = true,
            .description = "coc Vault81Entry and back to qasmoke: a watch on SetParentCell's call of PlayerCamera::MovePhysicsBodyToWorld "
                           "(the camera, the old and the new cell) and on UpdateCameraRigidBodyPos (the camera); the camera's world after",
        },
        cellStep);
}
