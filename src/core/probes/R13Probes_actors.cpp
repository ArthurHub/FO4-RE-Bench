// r13 actors: the actor, extra data, camera, effect and reference bindings r9..r12 left checked, each judged through
// the engine's own reader of what it sets, an event, a watch on the engine's call or RTTI.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <d3d11.h>
#include <format>
#include <functional>
#include <mutex>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/MenuTopicManager.h"
#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/re/MenuScene.h"
#include "core/re/Rtti.h"
#include "core/re/Watch.h"

// Windows.h (through CommonUtils.h) defines near and far as empty macros: NiFrustum has members of those names.
#undef near
#undef far

// ---- actors: extra (the r9 ExtraDataList getters judged by the engine's own readers and writers)
namespace re_bench::probe::r13_actors_extra
{
    namespace
    {
        using Type = RE::EXTRA_DATA_TYPE;

        // a toolbox without items, scripts or respawn; the 10mm pistol; WorkshopNPC, a settler every runtime has
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr RE::TESFormID SETTLER = 0x20593;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        // TESForm flags the engine's enable code writes: disabled (bit 11), deleted (bit 5), "pop in" (bit 27: Enable /
        // Disable set it from ShouldPopInWhenEnabledByParent, TESObjectREFR::Load3D reads and clears it)
        constexpr std::uint32_t DISABLED = 1u << 11;
        constexpr std::uint32_t DELETED = 1u << 5;
        constexpr std::uint32_t POP_IN = 1u << 27;
        // AIProcess::lowProcessFlags bits Save/LoadPackageFromExtraData move to and from ExtraPackage on all four exes:
        // 0x01 activate (byte 0x29), 0x02 complete (0x28), 0x20 done once (0x2A)
        constexpr std::uint8_t ACTIVATE = 0x01;
        constexpr std::uint8_t COMPLETE = 0x02;
        constexpr std::uint8_t DONE_ONCE = 0x20;

        std::string className(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        template <class T>
        T* formAt(const std::uint32_t a_index)
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<T>();
            return a_index < forms.size() ? forms[a_index] : nullptr;
        }

        template <class T>
        T& at(void* a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
        }

        /**
         * An extra of class T made as the engine's constructors make one: zeroed, T's vtable, the type byte at 0x12. The
         * list it is added to owns it.
         */
        template <class T>
        T* makeExtra(const Type a_type)
        {
            auto* memory = static_cast<std::byte*>(RE::malloc(sizeof(T)));
            if (!memory) {
                return nullptr;
            }
            std::memset(memory, 0, sizeof(T));
            auto* extra = reinterpret_cast<T*>(memory);
            RE::stl::emplace_vtable(extra);
            memory[0x12] = static_cast<std::byte>(a_type);
            return extra;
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

        // ---- the engine's own functions the probes call (none bound in CL); IDs checked on the four exes

        void setCachedScale(RE::ExtraDataList& a_list, const float a_3D, const float a_ref)
        {
            using func_t = void(RE::ExtraDataList*, float, float);
            static REL::Relocation<func_t*> func{ REL::RelocationID(541790, 2190129) };
            func(&a_list, a_3D, a_ref);
        }

        void setGlobal(RE::ExtraDataList& a_list, RE::TESGlobal* a_global)
        {
            using func_t = void(RE::ExtraDataList*, RE::TESGlobal*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1356088, 2190118) };
            func(&a_list, a_global);
        }

        RE::TESGlobal* ownershipGlobal(RE::TESObjectREFR& a_ref)
        {
            using func_t = RE::TESGlobal*(RE::TESObjectREFR*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(511857, 2202620) };
            return func(&a_ref);
        }

        void setRoomImageSpace(RE::ExtraDataList& a_list, RE::TESImageSpace* a_imageSpace)
        {
            using func_t = void(RE::ExtraDataList*, RE::TESImageSpace*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(405966, 2190395) };
            func(&a_list, a_imageSpace);
        }

        // the RoomRefData, whose first member is the portal list AddRoomLinkedPortalRef adds to; null without one
        const void* roomPortalList(RE::ExtraDataList& a_list)
        {
            using func_t = const void*(RE::ExtraDataList*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(35850, 2190384) };
            return func(&a_list);
        }

        // the master room of a room marker's linked rooms (recursively); empty when the list's own room is the master
        RE::ObjectRefHandle masterRoom(RE::ExtraDataList& a_list)
        {
            using func_t = RE::ObjectRefHandle*(RE::ExtraDataList*, RE::ObjectRefHandle*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1577275, 2190391) };
            RE::ObjectRefHandle handle;
            func(&a_list, &handle);
            return handle;
        }

        bool isNotAliased(RE::BGSInventoryItem::Stack& a_stack)
        {
            using func_t = bool(RE::BGSInventoryItem::Stack&);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1424385, 2194194) };
            return func(a_stack);
        }

        void savePackageToExtraData(RE::AIProcess& a_process, RE::Actor& a_actor)
        {
            using func_t = void(RE::AIProcess*, RE::Actor*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1389446, 2231620) };
            func(&a_process, &a_actor);
        }

        void loadPackageFromExtraData(RE::AIProcess& a_process, RE::Actor& a_actor)
        {
            using func_t = void(RE::AIProcess*, RE::Actor*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1375676, 2231621) };
            func(&a_process, &a_actor);
        }

        void hideDroppedItems(RE::Actor& a_actor)
        {
            using func_t = void(RE::Actor*);
            static REL::Relocation<func_t*> func{ REL::RelocationID(1503812, 2229689) };
            func(&a_actor);
        }

        // ---- placing and removing

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID a_base, const float a_side, const float a_ahead = 150.0f)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            if (!base) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            const auto handle = f4cf::game::placeInWorld(*base, position, a_base == SETTLER ? heading + std::numbers::pi_v<float> : 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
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

        // ------------------------------------------------------------------------------------------- the settler

        struct SettlerRun
        {
            RE::NiPointer<RE::TESObjectREFR> settler;
            RE::NiPointer<RE::TESObjectREFR> pistol;
            std::uint32_t waited = 0;
        };

        RE::BGSRefAlias* findAlias(const bool a_essential, const bool a_protected, RE::TESQuest*& a_quest)
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            for (auto* quest : handler->GetFormArray<RE::TESQuest>()) {
                if (!quest) {
                    continue;
                }
                for (auto* alias : quest->aliases) {
                    if (alias && className(alias) == "BGSRefAlias" && alias->flags.any(RE::BGSBaseAlias::FLAGS::kEssential) == a_essential &&
                        alias->flags.any(RE::BGSBaseAlias::FLAGS::kProtected) == a_protected) {
                        a_quest = quest;
                        return static_cast<RE::BGSRefAlias*>(alias);
                    }
                }
            }
            return nullptr;
        }

        /**
         * Actor::CalculateEssentialProtected (tested) reads the two overrides through the getters and writes the flags
         * the tested GetEssential reads: the override decides when the getter says overridden, the fallback (the base, the
         * aliases) otherwise. Run without and with an essential and a protected-only alias, so both values show.
         */
        std::optional<std::string> checkEssential(Context& ctx, RE::Actor& a_actor)
        {
            auto& list = *a_actor.extraList;
            RE::TESQuest* essentialQuest = nullptr;
            RE::TESQuest* protectedQuest = nullptr;
            auto* essentialAlias = findAlias(true, false, essentialQuest);
            if (!essentialAlias) {
                essentialAlias = findAlias(true, true, essentialQuest);
            }
            auto* protectedAlias = findAlias(false, true, protectedQuest);
            std::string seen;
            for (int phase = 0; phase < 2; ++phase) {
                if (phase == 1) {
                    if (!essentialAlias || !protectedAlias) {
                        seen += " (no essential or protected-only alias: phase 2 skipped)";
                        break;
                    }
                    list.AddAliasToExtraInstanceArray(essentialQuest, essentialAlias, nullptr);
                    list.AddAliasToExtraInstanceArray(protectedQuest, protectedAlias, nullptr);
                }
                list.RemoveExtra(Type::kEssentialProtected);
                a_actor.CalculateEssentialProtected();
                const bool fallbackEssential = a_actor.GetEssential(false);
                // GetEssential(true) is the protected flag only where the actor isn't essential: read it under an override "no"
                bool fallbackProtected = false;
                seen += std::format(" phase {}: fallback essential {}", phase, fallbackEssential);
                for (const auto& [e, p] : std::array<std::pair<std::uint8_t, std::uint8_t>, 6>{ { { 2, 0 }, { 1, 0 }, { 2, 1 }, { 2, 2 }, { 1, 2 }, { 0, 1 } } }) {
                    auto* extra = makeExtra<RE::ExtraEssentialProtected>(Type::kEssentialProtected);
                    if (!extra) {
                        return "no memory for an ExtraEssentialProtected";
                    }
                    at<std::uint8_t>(extra, 0x18) = e;
                    at<std::uint8_t>(extra, 0x19) = p;
                    list.AddExtra(extra);
                    bool essentialValue = false;
                    bool protectedValue = false;
                    const bool essentialOverridden = list.GetEssentialOverridden(essentialValue);
                    const bool protectedOverridden = list.GetProtectedOverridden(protectedValue);
                    a_actor.CalculateEssentialProtected();
                    const bool essential = a_actor.GetEssential(false);
                    const bool orProtected = a_actor.GetEssential(true);
                    list.RemoveExtra(Type::kEssentialProtected);
                    if (e == 2 && p == 0) {
                        fallbackProtected = orProtected;
                    }
                    const bool expectEssential = essentialOverridden ? essentialValue : fallbackEssential;
                    const bool expectProtected = protectedOverridden ? protectedValue : fallbackProtected;
                    seen += std::format(" [{}{}: getters {}{}/{}{} -> essential {} or-protected {}]",
                        e,
                        p,
                        essentialOverridden ? 1 : 0,
                        essentialValue ? 1 : 0,
                        protectedOverridden ? 1 : 0,
                        protectedValue ? 1 : 0,
                        essential,
                        orProtected);
                    if (essential != expectEssential || (!essential && orProtected != expectProtected)) {
                        ctx.note("essential, protected", seen);
                        return "CalculateEssentialProtected's flags don't follow what GetEssentialOverridden / GetProtectedOverridden answer";
                    }
                }
            }
            list.RemoveExtra(Type::kAliasInstanceArray);
            a_actor.CalculateEssentialProtected();
            ctx.note("essential, protected", seen);
            return std::nullopt;
        }

        /**
         * The process's package flags (activate 0x01, complete 0x02, done once 0x20 of lowProcessFlags) go into
         * ExtraPackage through the engine's SavePackageToExtraData and come back through LoadPackageFromExtraData, which
         * reads them with the three getters: each getter must answer its bit, and the load must set exactly what they say.
         */
        std::optional<std::string> checkPackageFlags(Context& ctx, RE::Actor& a_actor)
        {
            auto* process = a_actor.currentProcess;
            auto* package = process ? process->currentPackage.package : nullptr;
            if (!process || !package) {
                return "the settler runs no package";
            }
            auto& list = *a_actor.extraList;
            auto& flags = reinterpret_cast<std::uint8_t&>(process->lowProcessFlags);
            const auto saved = flags;
            std::string seen = std::format("package {}:", formText(package));
            std::optional<std::string> error;
            for (const std::uint8_t pattern : std::array<std::uint8_t, 5>{ COMPLETE, ACTIVATE, DONE_ONCE, 0, ACTIVATE | COMPLETE | DONE_ONCE }) {
                constexpr std::uint8_t mask = ACTIVATE | COMPLETE | DONE_ONCE;
                flags = static_cast<std::uint8_t>((saved & ~mask) | pattern);
                savePackageToExtraData(*process, a_actor);
                const auto* extraPackage = list.GetPackageExtra();
                const bool complete = list.GetPackageExtraComplete();
                const bool activate = list.GetPackageExtraActivate();
                const bool doneOnce = list.GetPackageExtraDoneOnce();
                const std::uint8_t answered = static_cast<std::uint8_t>((complete ? COMPLETE : 0) | (activate ? ACTIVATE : 0) | (doneOnce ? DONE_ONCE : 0));
                // the load must put back what the getters answer: start from the opposite bits
                flags = static_cast<std::uint8_t>((saved & ~mask) | (~answered & mask));
                loadPackageFromExtraData(*process, a_actor);
                const std::uint8_t loaded = flags & mask;
                seen += std::format(" {:02X}: saved {} getters {:02X}, loaded {:02X};", pattern, formText(extraPackage), answered, loaded);
                list.RemoveExtra(Type::kPackage);
                if (extraPackage != package) {
                    error = "SavePackageToExtraData didn't make an ExtraPackage of the running package (the tested GetPackageExtra)";
                } else if (answered != pattern) {
                    error = "GetPackageExtraComplete / Activate / DoneOnce don't answer the process flags SavePackageToExtraData stored";
                } else if (loaded != answered) {
                    error = "LoadPackageFromExtraData didn't set the process flags the getters answer";
                }
                if (error) {
                    break;
                }
            }
            flags = saved;
            ctx.note("package flags", seen);
            return error;
        }

        /**
         * A pistol of the probe's own in the settler's dropped item list (the tested AddDroppedItem): GetDroppedItemList
         * names it, then Actor::HideDroppedItems walks the list the same way, marks the pistol deleted (TESForm flag 0x20)
         * and drops the list.
         */
        std::optional<std::string> checkDropped(Context& ctx, RE::Actor& a_actor, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_actor.extraList;
            const auto handle = a_pistol.GetHandle();
            list.AddDroppedItem(&a_pistol);
            const bool listed = listsHandle(list.GetDroppedItemList(), handle);
            const bool deletedBefore = a_pistol.IsDeleted();
            hideDroppedItems(a_actor);
            const bool deleted = a_pistol.IsDeleted();
            const bool listGone = list.GetDroppedItemList() == nullptr && !list.HasType(Type::kDroppedItemList);
            ctx.note("dropped items", std::format("listed {}; HideDroppedItems: deleted {} (before {}), list gone {}", listed, deleted, deletedBefore, listGone));
            if (!listed) {
                return "GetDroppedItemList doesn't name the item the tested AddDroppedItem added";
            }
            if (deletedBefore || !deleted || !listGone) {
                return "HideDroppedItems didn't delete the item GetDroppedItemList names, or left the list";
            }
            return std::nullopt;
        }

        Step settlerSteps(Context& ctx, SettlerRun& a_run)
        {
            const auto finish = [&](Step a_answer) {
                remove(ctx, a_run.pistol);
                remove(ctx, a_run.settler);
                return a_answer;
            };
            if (ctx.step() == 0) {
                a_run.settler = place(ctx, SETTLER, 0.0f, 250.0f);
                a_run.pistol = place(ctx, PISTOL, 60.0f);
                return a_run.settler && a_run.pistol ? Step::next() : finish(Step::fail("the settler or the pistol wasn't placed"));
            }
            auto* actor = a_run.settler->As<RE::Actor>();
            const auto* process = actor ? actor->currentProcess : nullptr;
            const bool ready = actor && actor->extraList && process && process->currentPackage.package && a_run.pistol->extraList;
            if (!ready) {
                return ++a_run.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("the settler got no extra data or package"));
            }
            ctx.note("settler", std::format("{} after {} frames", formText(actor), a_run.waited));
            auto error = checkEssential(ctx, *actor);
            error = error ? error : checkPackageFlags(ctx, *actor);
            error = error ? error : checkDropped(ctx, *actor, *a_run.pistol);
            return finish(error ? Step::fail(*error) : Step::pass("as the engine's readers say"));
        }

        // ------------------------------------------------------------------------------------------- toolbox and pistol

        struct Placed
        {
            RE::NiPointer<RE::TESObjectREFR> box;
            RE::NiPointer<RE::TESObjectREFR> pistol;
            std::uint32_t waited = 0;
            // enable-state rounds: the flags byte under test, and the phase in it (0 disable the parent, 1 enable it,
            // 2 put the child back)
            std::uint32_t round = 0;
            std::uint32_t phase = 0;
            std::string seen;
        };

        /**
         * The engine's writers against the getters: SetCachedScale (its first scale is the 3D one SetSitSleepState gives
         * StartFurnitureScaleAnim, the second the reference scale), SetGlobal and TESObjectREFR::GetOwnershipGlobal, which
         * answers the list's own global first.
         */
        std::optional<std::string> checkScaleGlobal(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto& list = *a_box.extraList;
            if (list.HasType(Type::kCachedScale)) {
                return "the toolbox has a cached scale already";
            }
            setCachedScale(list, 2.5f, 3.5f);
            const float scale3D = list.GetCached3DScale();
            const float scaleRef = list.GetCachedRefScale();
            const bool made = list.HasType(Type::kCachedScale);
            setCachedScale(list, 0.0f, 0.0f);
            const bool cleared = !list.HasType(Type::kCachedScale) && common::fEqual(list.GetCached3DScale(), 1.0f) && common::fEqual(list.GetCachedRefScale(), 1.0f);
            ctx.note("cached scale", std::format("SetCachedScale(2.5, 3.5): 3D {} reference {} (extra {}); (0, 0) removes it {}", scale3D, scaleRef, made, cleared));
            if (!made || !common::fEqual(scale3D, 2.5f) || !common::fEqual(scaleRef, 3.5f)) {
                return "GetCached3DScale / GetCachedRefScale aren't SetCachedScale's 3D and reference scales";
            }
            if (!cleared) {
                return "SetCachedScale(0, 0) didn't remove the extra, or the getters don't answer 1 without it";
            }

            auto* global = formAt<RE::TESGlobal>(0);
            auto* global2 = formAt<RE::TESGlobal>(1);
            if (!global || !global2) {
                return "fewer than two globals";
            }
            setGlobal(list, global);
            const auto* first = list.GetGlobal();
            const auto* owner = ownershipGlobal(a_box);
            setGlobal(list, global2);
            const auto* second = list.GetGlobal();
            setGlobal(list, nullptr);
            const auto* none = list.GetGlobal();
            const bool gone = !list.HasType(Type::kGlobal);
            ctx.note("global",
                std::format("SetGlobal {} -> GetGlobal {} (GetOwnershipGlobal {}), {} -> {}, null -> {} (extra gone {})",
                    formText(global),
                    formText(first),
                    formText(owner),
                    formText(global2),
                    formText(second),
                    formText(none),
                    gone));
            if (first != global || owner != global || second != global2) {
                return "GetGlobal isn't SetGlobal's global, or GetOwnershipGlobal doesn't read the same";
            }
            if (none || !gone) {
                return "SetGlobal(null) didn't remove ExtraGlobal, or GetGlobal still gives one";
            }
            return std::nullopt;
        }

        /**
         * Room data through the engine's own room functions: SetRoomImageSpace against GetRoomImageSpace; the portal list
         * AddRoomLinkedPortalRef adds to, read by GetRoomLinkedPortalRefList (rooms stay apart: the tested GetRoomIsLinked);
         * GetRoomIsMaster against GetMasterRoom, which answers no master room for a master and the linked room (master
         * itself, having no room data) once one is linked.
         */
        std::optional<std::string> checkRooms(Context& ctx, RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol)
        {
            auto& list = *a_box.extraList;
            const auto pistolHandle = a_pistol.GetHandle();
            const auto playerHandle = RE::PlayerCharacter::GetSingleton()->GetHandle();
            auto* image = formAt<RE::TESImageSpace>(0);
            if (!image) {
                return "no image space";
            }
            const bool masterNone = list.GetRoomIsMaster();
            const auto masterNoneRoom = masterRoom(list);
            setRoomImageSpace(list, image);
            const auto* gotImage = list.GetRoomImageSpace();
            const bool masterAlone = list.GetRoomIsMaster();
            const auto masterAloneRoom = masterRoom(list);

            const bool portalBefore = listsHandle(roomPortalList(list), playerHandle);
            list.AddRoomLinkedPortalRef(playerHandle);
            const bool portalListed = listsHandle(roomPortalList(list), playerHandle);
            const bool portalAsRoom = list.GetRoomIsLinked(playerHandle);

            list.AddRoomLinkedRoomRef(pistolHandle);
            const bool masterLinked = list.GetRoomIsMaster();
            const auto masterLinkedRoom = masterRoom(list);
            const bool roomAsPortal = listsHandle(roomPortalList(list), pistolHandle);
            list.RemoveRoomLinkedRoomRef(pistolHandle);
            const bool masterUnlinked = list.GetRoomIsMaster();
            // SetRoomImageSpace(null) changes nothing (it returns before the store): the extra goes as a whole
            list.RemoveExtra(Type::kRoomRefData);
            const auto* noImage = list.GetRoomImageSpace();
            ctx.note("rooms",
                std::format("no room data: master {} (master room {:X}); SetRoomImageSpace {} -> {}, master {} (room {:X}); portal listed {} -> {} (as a room {}); "
                            "a linked room: master {} (master room {:X}, the pistol {:X}; listed as a portal {}); unlinked master {}; without room data image space {}",
                    masterNone,
                    masterNoneRoom.native_handle(),
                    formText(image),
                    formText(gotImage),
                    masterAlone,
                    masterAloneRoom.native_handle(),
                    portalBefore,
                    portalListed,
                    portalAsRoom,
                    masterLinked,
                    masterLinkedRoom.native_handle(),
                    pistolHandle.native_handle(),
                    roomAsPortal,
                    masterUnlinked,
                    formText(noImage)));
            if (gotImage != image || noImage) {
                return "GetRoomImageSpace isn't SetRoomImageSpace's image space (null without room data)";
            }
            if (portalBefore || !portalListed || portalAsRoom || roomAsPortal) {
                return "AddRoomLinkedPortalRef didn't add to the portal list GetRoomLinkedPortalRefList reads (alone)";
            }
            if (!masterNone || !masterAlone || masterNoneRoom || masterAloneRoom) {
                return "GetRoomIsMaster / GetMasterRoom: a room without linked rooms isn't its own master";
            }
            if (masterLinked || masterLinkedRoom != pistolHandle || !masterUnlinked) {
                return "GetRoomIsMaster doesn't follow GetMasterRoom once a room is linked";
            }
            return std::nullopt;
        }

        /**
         * A pistol stack in the toolbox: StackConditionFunctions::IsNotAliased (the engine's condition on ExtraFromAlias)
         * says no once SetFromAlias added the extra, and yes again after SetFromAlias(null).
         */
        std::optional<std::string> checkFromAlias(Context& ctx, RE::TESObjectREFR& a_box)
        {
            auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(PISTOL);
            auto* quest = formAt<RE::TESQuest>(0);
            if (!gun || !quest) {
                return "no pistol form or quest";
            }
            a_box.AddObjectToContainer(gun, RE::BSTSmartPointer<RE::ExtraDataList>{ new RE::ExtraDataList() }, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            auto* inventory = a_box.inventoryList;
            const auto index = inventory ? inventory->FindItemIndex(gun) : 0;
            auto* item = inventory && index < inventory->data.size() ? &inventory->data[index] : nullptr;
            auto* stack = item ? item->stackData.get() : nullptr;
            if (!stack) {
                return "the pistol has no stack in the toolbox";
            }
            if (!stack->extra) {
                stack->extra.reset(new RE::ExtraDataList());
            }
            const bool before = isNotAliased(*stack);
            stack->extra->SetFromAlias(quest, 1);
            const bool with = isNotAliased(*stack);
            stack->extra->SetFromAlias(nullptr, 0);
            const bool after = isNotAliased(*stack);
            ctx.note("from alias", std::format("IsNotAliased {} -> after SetFromAlias({}, 1) {} -> after SetFromAlias(null) {}", before, formText(quest), with, after));
            if (!before || with || !after) {
                return "IsNotAliased doesn't follow SetFromAlias's extra";
            }
            return std::nullopt;
        }

        Step finishPlaced(Context& ctx, Placed& a_placed, Step a_answer)
        {
            if (a_placed.box && a_placed.box->extraList) {
                a_placed.box->extraList->RemoveEnableStateChild(a_placed.pistol ? a_placed.pistol->GetHandle() : RE::ObjectRefHandle{});
            }
            if (a_placed.pistol && a_placed.pistol->extraList) {
                a_placed.pistol->extraList->RemoveExtra(Type::kEnableStateParent);
                a_placed.pistol->formFlags &= ~POP_IN;
            }
            remove(ctx, a_placed.pistol);
            remove(ctx, a_placed.box);
            return a_answer;
        }

        /**
         * Places a toolbox and a pistol on step 0 and waits for their extra data and 3D; a_check runs on the step after,
         * and a_more on every step after that until it answers. Every exit removes them.
         */
        template <class Check, class More>
        Step withPlaced(Context& ctx, Check&& a_check, More&& a_more)
        {
            auto& placed = ctx.state<Placed>();
            if (ctx.step() == 0) {
                placed.box = place(ctx, TOOLBOX, -60.0f);
                placed.pistol = place(ctx, PISTOL, 60.0f);
                return placed.box && placed.pistol ? Step::next() : finishPlaced(ctx, placed, Step::fail("the references weren't placed"));
            }
            if (placed.round == 0 && placed.phase == 0 && placed.waited < PLACING_FRAMES + 1) {
                const bool ready = placed.box->extraList && placed.pistol->extraList && placed.box->Get3D() && placed.pistol->Get3D();
                if (!ready) {
                    return ++placed.waited < PLACING_FRAMES ? Step::next() : finishPlaced(ctx, placed, Step::fail("the placed references got no extra data or 3D"));
                }
                placed.waited = PLACING_FRAMES + 1;
                if (const auto error = a_check(*placed.box, *placed.pistol)) {
                    return finishPlaced(ctx, placed, Step::fail(*error));
                }
                return Step::next();
            }
            const auto answer = a_more(placed);
            return answer ? finishPlaced(ctx, placed, *answer) : Step::next();
        }

        /**
         * One enable-state round a frame apart, the pistol an enable-state child of the toolbox (the tested
         * SetEnableStateParent / AddEnableStateChild) with the flags byte under test: the toolbox's Disable leaves an
         * inverse child enabled (its Enable, which does nothing to an enabled reference, comes after the pop-in flag is
         * set from ShouldPopInWhenEnabledByParent) and disables another; its Enable then disables an inverse child and
         * enables another. IsEnableStateInverse and ShouldPopInWhenEnabledByParent must say what the engine did.
         */
        std::optional<Step> enableRound(Context& ctx, Placed& a_placed)
        {
            constexpr std::array<std::uint8_t, 8> PATTERNS{ 0, 1, 2, 3, 4, 5, 6, 7 };
            auto& box = *a_placed.box;
            auto& pistol = *a_placed.pistol;
            auto& list = *pistol.extraList;
            if (a_placed.round >= PATTERNS.size()) {
                ctx.note("enable-state rounds", a_placed.seen);
                return Step::pass(a_placed.seen);
            }
            const auto pattern = PATTERNS[a_placed.round];
            switch (a_placed.phase) {
            case 0: {
                if (box.IsDisabled() || pistol.IsDisabled()) {
                    return Step::fail(std::format("round {}: the toolbox or the pistol is disabled before the round", pattern));
                }
                list.SetEnableStateParent(box.GetHandle());
                box.extraList->RemoveEnableStateChild(pistol.GetHandle());
                box.extraList->AddEnableStateChild(pistol.GetHandle());
                auto* parent = list.GetByType(Type::kEnableStateParent);
                if (!parent) {
                    return Step::fail("the tested SetEnableStateParent made no extra");
                }
                at<std::uint8_t>(parent, 0x18) = pattern;
                pistol.formFlags &= ~POP_IN;
                box.Disable();
                const bool inverse = list.IsEnableStateInverse();
                const bool popIn = list.ShouldPopInWhenEnabledByParent();
                const bool childDisabled = pistol.IsDisabled();
                const bool popFlag = (pistol.formFlags & POP_IN) != 0;
                a_placed.seen += std::format(" {}: getters {}{}{}, parent off -> child {}{}",
                    pattern,
                    inverse ? 1 : 0,
                    popIn ? 1 : 0,
                    list.ShouldPopOutWhenDisabledByParent() ? 1 : 0,
                    childDisabled ? "off" : "on",
                    popFlag ? " pop" : "");
                if (!box.IsDisabled()) {
                    return Step::fail(std::format("round {}: the toolbox's Disable didn't disable it", pattern));
                }
                if (inverse != ((pattern & 1) != 0) || popIn != ((pattern & 2) != 0)) {
                    ctx.note("enable-state rounds", a_placed.seen);
                    return Step::fail(std::format("round {}: the getters don't answer the flags byte the engine's ExtraEnableStateParent holds", pattern));
                }
                if (childDisabled == inverse || popFlag != (inverse && popIn)) {
                    ctx.note("enable-state rounds", a_placed.seen);
                    return Step::fail(std::format("round {}: the parent's Disable didn't treat the child as IsEnableStateInverse / ShouldPopIn say", pattern));
                }
                pistol.formFlags &= ~POP_IN;
                ++a_placed.phase;
                return std::nullopt;
            }
            case 1: {
                box.Enable(false);
                const bool inverse = list.IsEnableStateInverse();
                const bool childDisabled = pistol.IsDisabled();
                a_placed.seen += std::format(", parent on -> child {};", childDisabled ? "off" : "on");
                if (box.IsDisabled()) {
                    return Step::fail(std::format("round {}: the toolbox's Enable didn't enable it", pattern));
                }
                if (childDisabled != inverse) {
                    ctx.note("enable-state rounds", a_placed.seen);
                    return Step::fail(std::format("round {}: the parent's Enable didn't treat the child as IsEnableStateInverse says", pattern));
                }
                pistol.formFlags &= ~POP_IN;
                ++a_placed.phase;
                return std::nullopt;
            }
            default: {
                // the child back on, a frame after its disable; the next round starts a frame later still
                if (pistol.IsDisabled()) {
                    pistol.Enable(false);
                    if (a_placed.phase++ < 6) {
                        return std::nullopt;
                    }
                }
                pistol.formFlags &= ~POP_IN;
                a_placed.phase = 0;
                ++a_placed.round;
                return std::nullopt;
            }
            }
        }
    }

    REBENCH_PROBE("R13", "actors-extra-settler", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "On a settler of the probe's own: the essential / protected override getters against "
                           "Actor::CalculateEssentialProtected's flags; the package flag getters between the engine's "
                           "SavePackageToExtraData and LoadPackageFromExtraData; GetDroppedItemList against Actor::HideDroppedItems",
        },
        [](Context& ctx) {
            return settlerSteps(ctx, ctx.state<SettlerRun>());
        });

    REBENCH_PROBE("R13", "actors-extra-refs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1200,
            .description = "On a toolbox and pistol of the probe's own: cached scale, global, room data and from-alias against "
                           "the engine's own setters and readers (SetCachedScale, SetGlobal, GetOwnershipGlobal, SetRoomImageSpace, "
                           "GetRoomLinkedPortalRefList, GetMasterRoom, IsNotAliased); the enable-state flags against the toolbox's "
                           "Disable and Enable acting on its child",
        },
        [](Context& ctx) {
            return withPlaced(
                ctx,
                [&](RE::TESObjectREFR& a_box, RE::TESObjectREFR& a_pistol) -> std::optional<std::string> {
                    auto error = checkScaleGlobal(ctx, a_box);
                    error = error ? error : checkRooms(ctx, a_box, a_pistol);
                    return error ? error : checkFromAlias(ctx, a_box);
                },
                [&](Placed& a_placed) {
                    return enableRound(ctx, a_placed);
                });
        });
}

namespace re_bench::probe::r13_actors_actor
{
    namespace
    {
        using namespace d_common;

        constexpr std::uint32_t PLACING_FRAMES = 900;
        // the settler's graph variable cache index StopSprinting reads (VR 0xDC2E40 `mov edx, 0xE`, the same on og, ng, ae):
        // entry 14 of the cache's name table on all four exes (VR 0x2ADF610 builds it) is iSyncSprintState
        constexpr std::uint32_t SPRINT_CACHE_INDEX = 0xE;
        // the default object StopSprinting performs (ActionSprintStop)
        constexpr std::uint32_t SPRINT_STOP_ACTION = 0x37;

        // ---- the engine functions the probes watch (prologues read off og, ng, ae, vr)

        re::WatchSpec performActionSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(445541, 2231176) };
            return { .binding = "Actor::PerformAction", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        re::WatchSpec transitionToExpressionSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(288458, 2232478) };
            return { .binding = "AIProcess::TransitionToExpression", .function = at.address(), .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } };
        }

        re::WatchSpec visitProcedureTreeSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(226277, 2231536) };
            return { .binding = "AIProcess::VisitProcedureTree",
                .function = at.address(),
                .prologues = { "488BC44C894820", "488BC44C894820", "488BC44C894820", "488BC44C894820" } };
        }

        re::WatchSpec notifyAnimationGraphSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1379025, 2214561) };
            return { .binding = "IAnimationGraphManagerHolder::NotifyAnimationGraph",
                .function = at.address(),
                .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } };
        }

        /**
         * AIProcess::QFarGeometry / SetFarGeometry: MiddleHighProcessData's byte 0x587 on all four exes (OG 565872 /
         * 1270525, VR 0xE9C610 / 0xE9C5F0), which UpdateSkyCellSkin sets and RemoveFarSkinObject reads and clears.
         */
        bool queryFarGeometry(RE::AIProcess& a_process)
        {
            using func_t = bool (*)(RE::AIProcess*);
            static const REL::Relocation<func_t> func{ REL::RelocationID(565872, 2232038) };
            return func(&a_process);
        }

        void setFarGeometry(RE::AIProcess& a_process, const bool a_far)
        {
            using func_t = void (*)(RE::AIProcess*, bool);
            static const REL::Relocation<func_t> func{ REL::RelocationID(1270525, 2232037) };
            func(&a_process, a_far);
        }

        /**
         * What a watch's after-check saw on the probe's target: the calls' argument, a text read while the call ran and
         * the result's low byte. Static: the after-check outlives the step.
         */
        struct Seen
        {
            std::atomic<const void*> target{ nullptr };
            std::mutex lock;
            std::vector<std::tuple<std::uint64_t, std::string, bool>> calls;

            void reset(const void* a_target)
            {
                const std::scoped_lock guard(lock);
                calls.clear();
                target = a_target;
            }

            std::vector<std::tuple<std::uint64_t, std::string, bool>> take()
            {
                const std::scoped_lock guard(lock);
                target = nullptr;
                return std::move(calls);
            }

            void add(const std::uint64_t a_value, std::string a_text, const bool a_result)
            {
                const std::scoped_lock guard(lock);
                calls.emplace_back(a_value, std::move(a_text), a_result);
            }
        };

        const char* fixedText(const std::uint64_t a_string)
        {
            const auto* string = reinterpret_cast<const RE::BSFixedString*>(a_string);
            return string && string->c_str() ? string->c_str() : "";
        }

        /**
         * Registers a handler with an event source for as long as the listener lives.
         */
        template <class Event>
        class Listener final : public RE::BSTEventSink<Event>
        {
        public:
            Listener(RE::BSTEventSource<Event>& a_source, std::function<void(const Event&)> a_handler)
                : _source(a_source),
                  _handler(std::move(a_handler))
            {
                _source.RegisterSink(this);
            }

            Listener(const Listener&) = delete;
            Listener& operator=(const Listener&) = delete;

            ~Listener() override
            {
                _source.UnregisterSink(this);
            }

            RE::BSEventNotifyControl ProcessEvent(const Event& a_event, RE::BSTEventSource<Event>*) override
            {
                _handler(a_event);
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            RE::BSTEventSource<Event>& _source;
            std::function<void(const Event&)> _handler;
        };

        struct Run
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
            std::uint32_t candidate = 0;
            std::uint32_t packageWait = 0;
        };

        // a placed settler's AI picks its first package some frames after its process and 3D are there
        constexpr std::uint32_t PACKAGE_FRAMES = 600;

        using Check = std::function<Step(Context&, RE::Actor&, RE::AIProcess&, Run&)>;

        /**
         * Places a settler of the probe's own on step 0, waits (up to PLACING_FRAMES) for its AI and 3D, then runs
         * a_check once and removes it. A check may answer Step::next() after placing another reference in a_run.
         */
        Step withSettler(Context& ctx, const Check& a_check)
        {
            auto& run = ctx.state<Run>();
            if (ctx.step() == 0) {
                run.handle = placeSettler(ctx);
                return run.handle ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.handle ? run.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* process = actor ? actor->currentProcess : nullptr;
            if (!process || !process->high || !process->middleHigh || !actor->Get3D()) {
                if (++run.waited < PLACING_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, run.handle);
                return Step::fail(std::format("the actor got no AI or 3D in {} frames", PLACING_FRAMES));
            }
            const auto answer = a_check(ctx, *actor, *process, run);
            if (answer.outcome != Step::Outcome::Next) {
                removeSettler(ctx, run.handle);
            } else {
                run.waited = 0;
            }
            return answer;
        }

        /**
         * Waits (up to PACKAGE_FRAMES, through withSettler's next steps) for the settler's process to run a package.
         * Empty once it does, with the frames it took in a note; else the step to answer.
         */
        std::optional<Step> awaitPackage(Context& ctx, RE::AIProcess& a_process, Run& a_run)
        {
            if (a_process.currentPackage.package) {
                ctx.note("package wait", std::format("{} frames after the AI and 3D", a_run.packageWait));
                return std::nullopt;
            }
            if (++a_run.packageWait < PACKAGE_FRAMES) {
                return Step::next();
            }
            return Step::fail(std::format("set up: the settler ran no package in {} frames", PACKAGE_FRAMES));
        }

        // ---- R13/actors-stop-sprinting

        Seen& performActions()
        {
            static Seen seen;
            return seen;
        }

        /**
         * StopSprinting performs ActionSprintStop (default object 0x37) only while the graph's cached iSyncSprintState is
         * above 0: none on the settler as placed, one after the probe sets the variable through the graph (read back by
         * the engine's cached and named getters). Actor::PerformAction is watched for the settler's calls.
         */
        Step stopSprintingCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess&, Run&)
        {
            auto& watch = re::installWatch(performActionSpec());
            if (!watch.written()) {
                return Step::fail("the watch on Actor::PerformAction wasn't written: " + watch.failure());
            }
            auto& seen = performActions();
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& seen = performActions();
                if (reinterpret_cast<const void*>(a_call.args[0]) == seen.target.load()) {
                    seen.add(a_call.args[1] & 0xFFFFFFFF, {}, (a_call.result & 0xFF) != 0);
                }
            });
            auto& holder = static_cast<RE::IAnimationGraphManagerHolder&>(a_actor);
            const RE::BSFixedString name{ "iSyncSprintState" };
            std::int32_t before = -1;
            const bool cached = holder.GetGraphVariableImpl(SPRINT_CACHE_INDEX, before);

            seen.reset(&a_actor);
            a_actor.StopSprinting();
            const auto idle = seen.take();

            const bool set = holder.SetGraphVariableInt(name, 1);
            std::int32_t byIndex = -1;
            std::int32_t byName = -1;
            holder.GetGraphVariableImpl(SPRINT_CACHE_INDEX, byIndex);
            holder.GetGraphVariableImplInt(name, byName);
            seen.reset(&a_actor);
            a_actor.StopSprinting();
            const auto sprinting = seen.take();
            holder.SetGraphVariableInt(name, before > 0 ? before : 0);

            const auto stops = [](const auto& a_calls) {
                return std::ranges::count_if(a_calls, [](const auto& a_entry) {
                    return std::get<0>(a_entry) == SPRINT_STOP_ACTION;
                });
            };
            ctx.note("iSyncSprintState",
                std::format("cached {} ({}), set {} -> cache {}, by name {}", before, cached ? "found" : "not cached", set ? "yes" : "no", byIndex, byName));
            ctx.note("PerformAction calls",
                std::format("as placed {} ({} sprint stops), sprinting {} ({} sprint stops)", idle.size(), stops(idle), sprinting.size(), stops(sprinting)));
            if (!set || byIndex != 1 || byName != 1) {
                return Step::fail("set up: the settler's graph didn't take iSyncSprintState = 1 at cache index 0xE");
            }
            if (before <= 0 && stops(idle) != 0) {
                return Step::fail("StopSprinting performed the sprint stop on a settler that doesn't sprint");
            }
            return stops(sprinting) == 1 ? Step::pass() : Step::fail("StopSprinting didn't perform ActionSprintStop once while iSyncSprintState was 1");
        }

        // ---- R13/actors-face-archetype

        Seen& expressions()
        {
            static Seen seen;
            return seen;
        }

        /**
         * SetFaceToArchetypeExpression has the settler's process transition to an expression named after each face
         * archetype keyword it has, else after the default archetype (VR 0xE0A2D0, AIProcess::TransitionToExpression
         * with the name the body formats): the watch on TransitionToExpression sees the settler's calls and their names.
         */
        Step faceArchetypeCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess& a_process, Run&)
        {
            auto& watch = re::installWatch(transitionToExpressionSpec());
            if (!watch.written()) {
                return Step::fail("the watch on AIProcess::TransitionToExpression wasn't written: " + watch.failure());
            }
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& seen = expressions();
                if (reinterpret_cast<const void*>(a_call.args[1]) == seen.target.load()) {
                    seen.add(a_call.args[0], fixedText(a_call.args[2]), (a_call.result & 0xFF) != 0);
                }
            });
            auto& seen = expressions();
            seen.reset(&a_actor);
            a_actor.SetFaceToArchetypeExpression();
            const auto calls = seen.take();
            std::string names;
            bool own = true;
            bool named = true;
            for (const auto& [process, name, result] : calls) {
                names += std::format(" '{}' -> {};", name, result);
                own = own && process == reinterpret_cast<std::uint64_t>(&a_process);
                named = named && !name.empty();
            }
            ctx.note("TransitionToExpression", std::format("{} calls:{}", calls.size(), names));
            if (calls.empty()) {
                return Step::fail("SetFaceToArchetypeExpression made no TransitionToExpression call for the settler");
            }
            return own && named ? Step::pass(names) : Step::fail("a TransitionToExpression call wasn't on the settler's process, or had no name");
        }

        // ---- R13/actors-anim-pose

        Seen& visits()
        {
            static Seen seen;
            return seen;
        }

        /**
         * InitActorAnimPose visits the running package's procedure tree with a BGSVisitProceduresInitActorAnimPose (VR
         * 0xE7CFE0 -> AIProcess::VisitProcedureTree): the watch on VisitProcedureTree reads the visitor's class by RTTI
         * while the call runs, for the settler's calls.
         */
        Step animPoseCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess& a_process, Run& a_run)
        {
            if (const auto wait = awaitPackage(ctx, a_process, a_run)) {
                return *wait;
            }
            auto& watch = re::installWatch(visitProcedureTreeSpec());
            if (!watch.written()) {
                return Step::fail("the watch on AIProcess::VisitProcedureTree wasn't written: " + watch.failure());
            }
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& seen = visits();
                if (reinterpret_cast<const void*>(a_call.args[1]) == seen.target.load()) {
                    seen.add(a_call.args[0], className(reinterpret_cast<const void*>(a_call.args[3])), false);
                }
            });
            auto& seen = visits();
            seen.reset(&a_actor);
            a_process.InitActorAnimPose(&a_actor);
            const auto calls = seen.take();
            std::string classes;
            std::size_t matching = 0;
            for (const auto& [process, visitor, result] : calls) {
                classes += " " + visitor;
                if (visitor == "BGSVisitProceduresInitActorAnimPose" && process == reinterpret_cast<std::uint64_t>(&a_process)) {
                    ++matching;
                }
            }
            ctx.note("VisitProcedureTree", std::format("{} calls for the settler, visitors:{}", calls.size(), classes.empty() ? " none" : classes));
            ctx.note("package", std::format("{:08X}", a_process.currentPackage.package->GetFormID()));
            return matching == 1 ? Step::pass() : Step::fail("InitActorAnimPose didn't visit the procedure tree once with BGSVisitProceduresInitActorAnimPose");
        }

        // ---- R13/actors-package-done

        /**
         * PackageDone first sends TESPackageEvent (reference, package form ID, type 1) for the actor and package
         * (TESObjectREFR_Events::SendPackage, VR 0xE97E38 and the same on og, ng, ae); a listener on the tested event
         * source sees the settler's event for its running package.
         */
        Step packageDoneCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess& a_process, Run& a_run)
        {
            auto* source = RE::TESPackageEvent::GetEventSource();
            if (!source) {
                return Step::fail("set up: there is no TESPackageEvent source");
            }
            if (const auto wait = awaitPackage(ctx, a_process, a_run)) {
                return *wait;
            }
            auto* package = a_process.currentPackage.package;
            std::mutex lock;
            std::vector<std::pair<std::uint32_t, std::uint32_t>> events;
            {
                const Listener<RE::TESPackageEvent> listener{ *source, [&](const RE::TESPackageEvent& a_event) {
                                                                 if (a_event.ref.get() == &a_actor) {
                                                                     const std::scoped_lock guard(lock);
                                                                     events.emplace_back(a_event.packageID, a_event.type.underlying());
                                                                 }
                                                             } };
                a_process.PackageDone(&a_actor, package);
            }
            std::string seen;
            std::size_t ended = 0;
            for (const auto& [id, type] : events) {
                seen += std::format(" {:08X}:{}", id, type);
                if (id == package->GetFormID() && type == 1) {
                    ++ended;
                }
            }
            ctx.note("package events", std::format("package {:08X};{}", package->GetFormID(), seen.empty() ? " none" : seen));
            return ended == 1 ? Step::pass() : Step::fail("PackageDone didn't send one TESPackageEvent (type 1) for the settler's package");
        }

        // ---- R13/actors-special-callback

        /**
         * SPECIALModifiedCallback notifies the actor's ActorValueChangedEvent source for the SPECIAL and then for each
         * of its dependent values (VR 0xE499B0 -> Actor::NotifyOfActorValueChanged); with a positive delta it changes
         * nothing else for a settler. A listener on the settler's own source sees the events in that order.
         */
        Step specialCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess&, Run&)
        {
            auto* values = RE::ActorValue::GetSingleton();
            const auto* info = values ? values->endurance : nullptr;
            if (!info) {
                return Step::fail("set up: no Endurance actor value");
            }
            std::vector<const RE::ActorValueInfo*> expected{ info };
            for (const auto* dependent : info->GetDependentActorValues()) {
                if (dependent) {
                    expected.push_back(dependent);
                }
            }
            using Event = RE::ActorValueEvents::ActorValueChangedEvent;
            std::mutex lock;
            std::vector<const RE::ActorValueInfo*> seen;
            const float original = a_actor.GetBaseActorValue(*info);
            {
                const Listener<Event> listener{ static_cast<RE::BSTEventSource<Event>&>(a_actor), [&](const Event& a_event) {
                                                   if (a_event.owner == &a_actor) {
                                                       const std::scoped_lock guard(lock);
                                                       seen.push_back(&a_event.actorValue);
                                                   }
                                               } };
                RE::Actor::SPECIALModifiedCallback(&a_actor, *info, original, 1.0f, nullptr);
            }
            const auto names = [](const std::vector<const RE::ActorValueInfo*>& a_list) {
                std::string text;
                for (const auto* each : a_list) {
                    text += std::format(" {:08X}", each ? each->GetFormID() : 0);
                }
                return text.empty() ? std::string(" none") : text;
            };
            ctx.note("events", std::format("expected{}, seen{}", names(expected), names(seen)));
            return seen == expected ? Step::pass() : Step::fail("SPECIALModifiedCallback didn't notify Endurance and its dependents, in order, for the settler");
        }

        // ---- R13/actors-far-skin

        /**
         * An armor the settler doesn't carry, to stand in as its base's far skin.
         */
        RE::TESObjectARMO* spareArmor(RE::Actor& a_actor)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            for (auto* armor : handler->GetFormArray<RE::TESObjectARMO>()) {
                if (armor && a_actor.GetInventoryObjectCount(armor) == 0) {
                    return armor;
                }
            }
            return nullptr;
        }

        /**
         * RemoveFarSkinObject acts only while the process has far geometry (QFarGeometry): it clears it, and when the
         * base TESNPC has a far skin (farSkin, +0x2A0) it removes one of that armor from the actor (vtable RemoveItem)
         * and, with 3D, queues the model again and sets the 3D updates kModel | kSkyCellSkin (VR 0xDC5450, AE 2229681).
         * Three calls: a far skin without far geometry (nothing), far geometry without a far skin (cleared, no
         * update), both (cleared, one armor gone, the update queued). Far geometry by the engine's SetFarGeometry.
         */
        Step farSkinCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess& a_process, Run&)
        {
            auto* npc = a_actor.GetNPC();
            auto* armor = spareArmor(a_actor);
            if (!npc || !armor) {
                return Step::fail("set up: the settler has no TESNPC base, or there is no armor it doesn't carry");
            }
            const auto flag = [&] {
                return a_process.Get3DUpdateFlag(RE::RESET_3D_FLAGS::kSkyCellSkin);
            };
            auto* const savedSkin = npc->farSkin;
            a_actor.AddObjectToContainer(armor, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
            const auto carried = a_actor.GetInventoryObjectCount(armor);

            const bool farBefore = queryFarGeometry(a_process);
            const bool flagBefore = flag();
            npc->farSkin = armor;
            a_actor.RemoveFarSkinObject();
            const bool farIdle = queryFarGeometry(a_process);
            const bool flagIdle = flag();
            const auto countIdle = a_actor.GetInventoryObjectCount(armor);

            npc->farSkin = nullptr;
            setFarGeometry(a_process, true);
            const bool farSetBare = queryFarGeometry(a_process);
            a_actor.RemoveFarSkinObject();
            const bool farBare = queryFarGeometry(a_process);
            const bool flagBare = flag();

            npc->farSkin = armor;
            setFarGeometry(a_process, true);
            const bool farSet = queryFarGeometry(a_process);
            a_actor.RemoveFarSkinObject();
            const bool farAfter = queryFarGeometry(a_process);
            const bool flagAfter = flag();
            const auto countAfter = a_actor.GetInventoryObjectCount(armor);
            npc->farSkin = savedSkin;

            ctx.note("far skin",
                std::format("{:08X} (the base's own {:08X}), carried {}: after the idle call {}, after the last {}",
                    armor->GetFormID(),
                    savedSkin ? savedSkin->GetFormID() : 0,
                    carried,
                    countIdle,
                    countAfter));
            ctx.note("far geometry",
                std::format("as placed {}, after the idle call {}; set {} without a far skin, after {}; set {} with it, after {}",
                    farBefore,
                    farIdle,
                    farSetBare,
                    farBare,
                    farSet,
                    farAfter));
            ctx.note("kSkyCellSkin update", std::format("as placed {}, after the idle call {}, without a far skin {}, with it {}", flagBefore, flagIdle, flagBare, flagAfter));
            if (farBefore || !farSetBare || !farSet || carried == 0) {
                return Step::fail("set up: the settler had far geometry, SetFarGeometry didn't give it any, or the armor wasn't added");
            }
            if ((!flagBefore && flagIdle) || countIdle != carried) {
                return Step::fail("RemoveFarSkinObject acted without far geometry");
            }
            if (farBare || farAfter) {
                return Step::fail("RemoveFarSkinObject left the far geometry flag set");
            }
            if (!flagBefore && flagBare) {
                return Step::fail("RemoveFarSkinObject queued the 3D update for a base without a far skin");
            }
            if (countAfter + 1 != carried) {
                return Step::fail("RemoveFarSkinObject didn't remove one of the base's far skin armor from the settler");
            }
            return flagAfter ? Step::pass() : Step::fail("RemoveFarSkinObject didn't set the kSkyCellSkin 3D update on a settler with 3D and a far skin");
        }

        // ---- R13/actors-recalc-leveled

        /**
         * The next base to try after WorkshopNPC: an NPC whose base template is a leveled character list, from the
         * a_index-th on.
         */
        RE::TESNPC* leveledCandidate(std::uint32_t& a_index)
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            const auto& npcs = handler->GetFormArray<RE::TESNPC>();
            for (; a_index < npcs.size(); ++a_index) {
                auto* npc = npcs[a_index];
                const auto* base = npc ? npc->baseTemplateForm : nullptr;
                if (base && base->GetFormType() == RE::ENUM_FORM_ID::kLVLN && npc->GetFormID() != 0x20593) {
                    ++a_index;
                    return npc;
                }
            }
            return nullptr;
        }

        constexpr std::uint32_t MAX_CANDIDATES = 6;

        /**
         * RecalcLeveledActor(-1) on an actor whose ExtraLeveledCreature names an original base other than its own: the
         * body drops the 3D, sets the original as base, defers the old base's deletion and lets CalcTemplateForRef make
         * a new one (VR 0xDC9B30). The base (TESNPC by RTTI) is new, the extra's original base stays, the 3D is gone,
         * and it answers true; the player (no extra) answers false. The settler is tried first, then templated NPCs.
         */
        Step recalcCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess&, Run& a_run)
        {
            auto* extra = a_actor.extraList ? a_actor.extraList->GetByType<RE::ExtraLeveledCreature>() : nullptr;
            auto* original = extra ? extra->originalBase : nullptr;
            auto* base = a_actor.GetObjectReference();
            if (!original || original == base) {
                ctx.note(std::format("candidate {}", a_run.candidate),
                    std::format("{:08X}: no leveled original base ({})", base ? base->GetFormID() : 0, original ? "the same" : "no extra"));
                if (++a_run.candidate > MAX_CANDIDATES) {
                    return Step::fail("set up: no placed actor had a leveled original base");
                }
                removeSettler(ctx, a_run.handle);
                static std::uint32_t index = 0;
                if (a_run.candidate == 1) {
                    index = 0;
                }
                auto* next = leveledCandidate(index);
                const auto* player = RE::PlayerCharacter::GetSingleton();
                if (!next || !player) {
                    return Step::fail("set up: no NPC with a leveled base template");
                }
                auto position = player->data.location;
                position.x += std::sin(player->data.angle.z) * 250.0f;
                position.y += std::cos(player->data.angle.z) * 250.0f;
                a_run.handle = f4cf::game::placeInWorld(*next, position, player->data.angle.z);
                if (const auto placed = a_run.handle ? a_run.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.ownRef(placed->GetFormID());
                    return Step::next();
                }
                return Step::fail("set up: a templated NPC wasn't placed");
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const bool playerAnswer = player->RecalcLeveledActor(0xFFFFFFFF);
            const auto oldBaseID = base->GetFormID();
            const bool answer = a_actor.RecalcLeveledActor(0xFFFFFFFF);
            auto* after = a_actor.GetObjectReference();
            const auto* extraAfter = a_actor.extraList->GetByType<RE::ExtraLeveledCreature>();
            const bool dropped = a_actor.Get3D() == nullptr;
            ctx.note("bases",
                std::format("original {:08X}, before {:08X}, after {:08X} ({}), extra keeps the original {}",
                    original->GetFormID(),
                    oldBaseID,
                    after ? after->GetFormID() : 0,
                    className(after),
                    extraAfter && extraAfter->originalBase == original));
            ctx.note("answers", std::format("the actor {}, the player {}; 3D dropped {}", answer, playerAnswer, dropped));
            if (playerAnswer) {
                return Step::fail("RecalcLeveledActor answered true for the player, who has no leveled base");
            }
            if (!answer || !after || after == base || className(after) != "TESNPC") {
                return Step::fail("RecalcLeveledActor didn't give the leveled actor a new TESNPC base");
            }
            if (!extraAfter || extraAfter->originalBase != original) {
                return Step::fail("RecalcLeveledActor lost the extra's original base");
            }
            return dropped ? Step::pass() : Step::fail("RecalcLeveledActor kept the old 3D");
        }

        // ---- R13/actors-run-event

        Seen& graphNotifies()
        {
            static Seen seen;
            return seen;
        }

        /**
         * DoActionRunEvent sends the event DoActionGetEvent (tested) found to the subject's graph
         * (AnimationGraph::ProcessEvent: the holder's NotifyAnimationGraphImpl, which for an actor is
         * IAnimationGraphManagerHolder::NotifyAnimationGraph) when the synchronized animation manager lets it through,
         * and answers the graph's result. The watch on NotifyAnimationGraph sees the settler's event and its answer.
         */
        Step runEventCheck(Context& ctx, RE::Actor& a_actor, RE::AIProcess&, Run&)
        {
            auto* mediator = RE::ActorMediator::GetSingleton();
            auto* objects = RE::BGSDefaultObjectManager::GetSingleton();
            if (!mediator || !objects) {
                return Step::fail("set up: no ActorMediator or default objects");
            }
            auto& watch = re::installWatch(notifyAnimationGraphSpec());
            if (!watch.written()) {
                return Step::fail("the watch on IAnimationGraphManagerHolder::NotifyAnimationGraph wasn't written: " + watch.failure());
            }
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& seen = graphNotifies();
                if (reinterpret_cast<const void*>(a_call.args[0]) == seen.target.load()) {
                    seen.add(0, fixedText(a_call.args[1]), (a_call.result & 0xFF) != 0);
                }
            });
            const auto* holder = static_cast<RE::IAnimationGraphManagerHolder*>(&a_actor);
            std::string tried;
            for (const auto object : { RE::DEFAULT_OBJECT::kActionDraw,
                     RE::DEFAULT_OBJECT::kActionSneak,
                     RE::DEFAULT_OBJECT::kActionIdle,
                     RE::DEFAULT_OBJECT::kActionJump,
                     RE::DEFAULT_OBJECT::kActionSheath,
                     RE::DEFAULT_OBJECT::kActionLook }) {
                auto* action = objects->GetDefaultObject<RE::BGSAction>(object);
                if (!action) {
                    continue;
                }
                RE::ScopedActionData run(RE::ActionInput::ACTIONPRIORITY::kTry, &a_actor, action);
                if (!mediator->DoActionGetEvent(*run.get())) {
                    tried += std::format(" {:08X}: no event;", action->GetFormID());
                    continue;
                }
                const std::string event = run->animEvent.c_str() ? run->animEvent.c_str() : "";
                graphNotifies().reset(holder);
                const bool answer = mediator->DoActionRunEvent(*run.get());
                const auto calls = graphNotifies().take();
                tried += std::format(" {:08X}: event '{}', answer {}, graph calls {};", action->GetFormID(), event, answer, calls.size());
                if (calls.empty()) {
                    continue;
                }
                ctx.note("actions", tried);
                const auto& name = std::get<1>(calls.front());
                const bool result = std::get<2>(calls.front());
                ctx.note("graph", std::format("'{}' -> {}", name, result));
                if (calls.size() != 1 || name != event) {
                    return Step::fail("DoActionRunEvent didn't send the action's event to the settler's graph once");
                }
                return answer == result ? Step::pass() : Step::fail("DoActionRunEvent's answer isn't the graph's");
            }
            ctx.note("actions", tried);
            return Step::skip("no action of the settler's reached its graph (each was refused before the graph)");
        }
    }

    REBENCH_PROBE("R13", "actors-stop-sprinting", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "Actor::StopSprinting on a settler of the probe's own performs ActionSprintStop (Actor::PerformAction "
                           "watched) only while its graph's iSyncSprintState is above 0",
        },
        [](Context& ctx) {
            return withSettler(ctx, stopSprintingCheck);
        });

    REBENCH_PROBE("R13", "actors-face-archetype", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "Actor::SetFaceToArchetypeExpression has a settler's process transition to its archetype expression "
                           "(AIProcess::TransitionToExpression watched)",
        },
        [](Context& ctx) {
            return withSettler(ctx, faceArchetypeCheck);
        });

    REBENCH_PROBE("R13", "actors-anim-pose", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + PACKAGE_FRAMES + 60,
            .description = "AIProcess::InitActorAnimPose visits a settler's package procedures with the InitActorAnimPose "
                           "visitor (AIProcess::VisitProcedureTree watched, the visitor by RTTI)",
        },
        [](Context& ctx) {
            return withSettler(ctx, animPoseCheck);
        });

    REBENCH_PROBE("R13", "actors-package-done", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + PACKAGE_FRAMES + 60,
            .description = "AIProcess::PackageDone sends the TESPackageEvent (type 1) of a settler's running package",
        },
        [](Context& ctx) {
            return withSettler(ctx, packageDoneCheck);
        });

    REBENCH_PROBE("R13", "actors-special-callback", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "Actor::SPECIALModifiedCallback notifies a settler's ActorValueChangedEvent for Endurance and each "
                           "of its dependents",
        },
        [](Context& ctx) {
            return withSettler(ctx, specialCheck);
        });

    REBENCH_PROBE("R13", "actors-far-skin", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "Actor::RemoveFarSkinObject clears a settler's far geometry (given by the engine's SetFarGeometry), and with "
                           "its base's far skin removes that armor and queues the kSkyCellSkin 3D update; nothing without far geometry",
        },
        [](Context& ctx) {
            return withSettler(ctx, farSkinCheck);
        });

    REBENCH_PROBE("R13", "actors-recalc-leveled", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = (MAX_CANDIDATES + 2) * PLACING_FRAMES,
            .description = "Actor::RecalcLeveledActor gives a leveled actor (a settler, else a templated NPC) a new TESNPC "
                           "base and drops its 3D; false for the player",
        },
        [](Context& ctx) {
            return withSettler(ctx, recalcCheck);
        });

    REBENCH_PROBE("R13", "actors-run-event", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = PLACING_FRAMES + 60,
            .description = "ActorMediator::DoActionRunEvent sends the event DoActionGetEvent found to a settler's graph and "
                           "answers the graph's result (NotifyAnimationGraph watched)",
        },
        [](Context& ctx) {
            return withSettler(ctx, runEventCheck);
        });
}

namespace re_bench::probe::r13_actors_camera
{
    namespace
    {
        using namespace d_common;

        template <class T>
        T& at(void* a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
        }

        /**
         * a_angle wrapped into [-pi, pi].
         */
        float wrapAngle(float a_angle)
        {
            constexpr float TWO_PI = 2.0f * std::numbers::pi_v<float>;
            a_angle = std::fmod(a_angle, TWO_PI);
            if (a_angle > std::numbers::pi_v<float>) {
                a_angle -= TWO_PI;
            } else if (a_angle < -std::numbers::pi_v<float>) {
                a_angle += TWO_PI;
            }
            return a_angle;
        }

        /**
         * VR only: clears the game's IVRSystem pointer (0x5BBEAB0, written once by its OpenVR start-up at 0x1BAB9B6) for
         * this object's life and puts it back after. VR's PlayerCamera::PushState, PopState and Set1stPerson return at
         * once while it is set. Every other reader null-checks it or runs on the main thread, where this object lives
         * within one probe step, so nothing else sees the null (50 functions read it).
         */
        class OpenVRGateOff
        {
        public:
            OpenVRGateOff()
            {
#ifdef ENABLE_FALLOUT_VR
                if (REL::Module::IsVR()) {
                    static REL::Relocation<std::uintptr_t> system{ REL::VariantOffset(0, 0, 0x5BBEAB0) };
                    _slot = reinterpret_cast<void**>(system.address());
                    _saved = *_slot;
                    *_slot = nullptr;
                }
#endif
            }

            ~OpenVRGateOff()
            {
                if (_slot) {
                    *_slot = _saved;
                }
            }

            OpenVRGateOff(const OpenVRGateOff&) = delete;
            OpenVRGateOff& operator=(const OpenVRGateOff&) = delete;

            [[nodiscard]] bool cleared() const
            {
                return _slot && _saved;
            }

        private:
            void** _slot = nullptr;
            void* _saved = nullptr;
        };

        /**
         * Forces the POV switch user event and the POV change other event on (BSInputEnableManager's forced flags, which
         * QAllowChangePOV's two input checks read as enabled) for this object's life; a bit already forced stays as it was.
         */
        class PovForced
        {
        public:
            PovForced()
            {
                _manager = RE::BSInputEnableManager::GetSingleton();
                if (!_manager) {
                    return;
                }
                _user = !_manager->forceEnableInputUserEventsFlags.any(RE::UEFlag::kPOVSwitch);
                _other = !_manager->forceOtherInputEventsFlags.any(RE::OEFlag::kPOVChange);
                if (_user) {
                    _manager->ForceUserEventEnabled(RE::UEFlag::kPOVSwitch, true);
                }
                if (_other) {
                    _manager->ForceOtherEventEnabled(RE::OEFlag::kPOVChange, true);
                }
            }

            ~PovForced()
            {
                if (_user) {
                    _manager->ForceUserEventEnabled(RE::UEFlag::kPOVSwitch, false);
                }
                if (_other) {
                    _manager->ForceOtherEventEnabled(RE::OEFlag::kPOVChange, false);
                }
            }

            PovForced(const PovForced&) = delete;
            PovForced& operator=(const PovForced&) = delete;

        private:
            RE::BSInputEnableManager* _manager = nullptr;
            bool _user = false;
            bool _other = false;
        };

        /**
         * Why QAllowChangePOV refuses, by the checks its body makes: the two input events, the player's sit state 6 or 8,
         * an open menu (UI::menuMode).
         */
        std::string povRefusal()
        {
            std::string why;
            if (auto* manager = RE::BSInputEnableManager::GetSingleton()) {
                const bool user = manager->cachedInputUserEventsFlags.all(RE::UEFlag::kPOVSwitch) || manager->forceEnableInputUserEventsFlags.any(RE::UEFlag::kPOVSwitch);
                const bool other = manager->cachedOtherInputEventsFlags.all(RE::OEFlag::kPOVChange) || manager->forceOtherInputEventsFlags.any(RE::OEFlag::kPOVChange);
                why += std::format("POV switch {}, POV change {}; ", user, other);
            }
            if (const auto* ui = RE::UI::GetSingleton()) {
                why += std::format("menuMode {}; ", ui->GetMember(&RE::UI::menuMode));
            }
            return why;
        }

        /**
         * Pops the camera's return states back to a_depth (PopState: the engine's own pop, which on VR needs the OpenVR
         * gate off) and makes a_original current again.
         */
        void restoreCamera(RE::PlayerCamera& a_camera, RE::TESCameraState* a_original, const std::uint32_t a_depth)
        {
            while (a_camera.tempReturnStates.size() > a_depth) {
                a_camera.PopState();
            }
            if (a_original) {
                a_camera.SetState(a_original);
            }
        }

        RE::TESCameraState* topReturnState(RE::PlayerCamera& a_camera)
        {
            const auto size = a_camera.tempReturnStates.size();
            return size ? a_camera.tempReturnStates[size - 1].get() : nullptr;
        }

        std::string stateText(const RE::TESCameraState* a_state)
        {
            return className(a_state);
        }

        // ------------------------------------------------------------------------- R13/actors-camera-pov

        /**
         * In one step, with VR's OpenVR gate off: StartAutoVanityMode pushes the auto vanity state (the original on top
         * of the return states), Set1stPerson then sets the first person state, each cameraStates' own entry by RTTI;
         * PopState and SetState put the original back before the step returns, so no frame draws with them.
         */
        Step povStep(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!camera || !camera->currentState || !player) {
                return Step::fail("no camera, current state or player");
            }
            auto* autoVanity = camera->cameraStates[RE::CameraStates::kAutoVanity].get();
            auto* firstPerson = camera->cameraStates[RE::CameraStates::kFirstPerson].get();
            if (!autoVanity || !firstPerson) {
                return Step::fail("the camera has no auto vanity or first person state");
            }
            if (player->IsOnMount()) {
                return Step::skip("the player is on a mount: both calls change the camera target first");
            }
            auto* original = camera->currentState.get();
            const auto depth = camera->tempReturnStates.size();
            ctx.note("original", std::format("{}, {} return states", stateText(original), depth));
            if (original == autoVanity) {
                return Step::skip("the auto vanity state is current already");
            }

            const OpenVRGateOff gate;
            ctx.note("OpenVR gate", REL::Module::IsVR() ? (gate.cleared() ? "cleared for the step" : "the pointer was null already") : "flat: none");
            std::optional<PovForced> forced;
            bool pov = RE::PlayerControls::QAllowChangePOV();
            if (!pov) {
                ctx.note("QAllowChangePOV", "false: " + povRefusal() + "the POV events forced on");
                forced.emplace();
                pov = RE::PlayerControls::QAllowChangePOV();
            }
            if (!pov) {
                return Step::skip("QAllowChangePOV refuses with the POV events forced on (" + povRefusal() + "a sit state or the graph's variable): both calls return at its gate");
            }

            camera->StartAutoVanityMode();
            auto* afterVanity = camera->currentState.get();
            const auto depthVanity = camera->tempReturnStates.size();
            auto* top = topReturnState(*camera);
            camera->Set1stPerson();
            auto* afterFirst = camera->currentState.get();
            const auto depthFirst = camera->tempReturnStates.size();
            restoreCamera(*camera, original, depth);
            auto* restored = camera->currentState.get();
            const auto depthRestored = camera->tempReturnStates.size();
            forced.reset();

            ctx.note("StartAutoVanityMode", std::format("{} ({}), {} return states, the top {}", stateText(afterVanity), afterVanity == autoVanity, depthVanity, stateText(top)));
            ctx.note("Set1stPerson", std::format("{} ({}), {} return states", stateText(afterFirst), afterFirst == firstPerson, depthFirst));
            ctx.note("restored", std::format("{}, {} return states", stateText(restored), depthRestored));
            if (afterVanity != autoVanity || stateText(afterVanity) != "AutoVanityState" || depthVanity != depth + 1 || top != original) {
                return Step::fail("StartAutoVanityMode didn't push the auto vanity state over the original");
            }
            if (afterFirst != firstPerson || stateText(afterFirst) != "FirstPersonState" || depthFirst != depthVanity) {
                return Step::fail("Set1stPerson didn't set the first person state (without a push)");
            }
            if (restored != original || depthRestored != depth) {
                return Step::fail("PopState / SetState didn't bring the original state back");
            }
            return Step::pass("auto vanity pushed, first person set, the original back in the same step");
        }

        /**
         * Each input enable layer's user events, by layer ID.
         */
        std::vector<std::uint32_t> layerMasks()
        {
            std::vector<std::uint32_t> masks;
            if (auto* manager = RE::BSInputEnableManager::GetSingleton()) {
                for (const auto& layer : manager->layers) {
                    masks.push_back(layer.inputUserEvents.underlying());
                }
            }
            return masks;
        }

        /**
         * DialogueCameraState::Begin disables user events 0xD40 on its "DialogueCamera Input Layer" (EnableUserEvent(id,
         * 0xD40, false, 2), VR 0x829D00) and End leaves them; only its ClearData releases the layer. Enables again what a
         * layer lost of those since a_before (a layer made since counts as all enabled), as Begin's own call with true.
         */
        std::string reenableDialogueEvents(const std::vector<std::uint32_t>& a_before)
        {
            constexpr std::uint32_t BEGIN_DISABLES = 0xD40;
            std::string done;
            auto* manager = RE::BSInputEnableManager::GetSingleton();
            if (!manager) {
                return done;
            }
            const auto now = layerMasks();
            for (std::uint32_t id = 0; id < now.size(); ++id) {
                const auto before = id < a_before.size() ? a_before[id] : 0xFFFFFFFFu;
                if (const auto lost = before & ~now[id] & BEGIN_DISABLES) {
                    manager->EnableUserEvent(id, static_cast<RE::UEFlag>(lost), true, RE::UserEvents::SENDER_ID::kMenu);
                    done += std::format(" layer {} {:X} -> {:X}", id, lost, layerMasks()[id] & BEGIN_DISABLES);
                }
            }
            return done;
        }

        // ------------------------------------------------------------------------- R13/actors-camera-dialogue

        // DialogueCameraState: the speaker UpdateActorsAndAction keeps, and the target (CL's, 0x188 / 0x190 on all four)
        constexpr std::size_t DIALOGUE_SPEAKER = offsetof(RE::DialogueCameraState, speaker);
        constexpr std::size_t DIALOGUE_TARGET = offsetof(RE::DialogueCameraState, target);

        /**
         * A scene with a parent quest (GetLastSpeaker reads the quest's alias for an ID other than the player's).
         */
        RE::BGSScene* sceneWithQuest()
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            for (auto* scene : handler->GetFormArray<RE::BGSScene>()) {
                if (scene && scene->parentQuest) {
                    return scene;
                }
            }
            return nullptr;
        }

        /**
         * In one step, with VR's OpenVR gate off: StartDialogueMode pushes the dialogue state (all four exes; 1.10.163
         * inlines PushState). On it, UpdateActorsAndAction with a scene whose last speaker the tested GetLastSpeaker says is
         * nobody leaves the state's speaker alone, and with the player as speaker (ID 0xFFFFFFFE) keeps the player at
         * 0x188. The scene's fields, the camera's states and allowAutoVanityMode are put back before the step returns.
         */
        Step dialogueStep(Context& ctx)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!camera || !camera->currentState || !player) {
                return Step::fail("no camera, current state or player");
            }
            auto* dialogueState = camera->cameraStates[RE::CameraStates::kDialogue].get();
            if (!dialogueState || stateText(dialogueState) != "DialogueCameraState") {
                return Step::fail("cameraStates has no DialogueCameraState at kDialogue: " + stateText(dialogueState));
            }
            auto* dialogue = static_cast<RE::DialogueCameraState*>(dialogueState);
            if (camera->cameraTarget.native_handle() != player->GetHandle().native_handle()) {
                return Step::skip("the camera target isn't the player: StartDialogueMode returns at once");
            }
            if (auto* topics = RE::MenuTopicManager::GetSingleton(); topics && topics->allowInput) {
                return Step::skip("MenuTopicManager +0x55 is set (a conversation): UpdateActorsAndAction takes its speaker, not the scene's");
            }
            auto* scene = sceneWithQuest();
            if (!scene) {
                return Step::fail("no scene with a parent quest");
            }
            auto* state = static_cast<void*>(dialogue);
            if (at<RE::TESObjectREFR*>(state, DIALOGUE_SPEAKER) == player) {
                return Step::skip("the dialogue state's speaker is the player already (an earlier run): run it in a fresh session");
            }

            auto* original = camera->currentState.get();
            const auto depth = camera->tempReturnStates.size();
            const bool allowVanity = camera->allowAutoVanityMode;
            const auto savedSpeaker = scene->speakerID;
            const auto savedTarget = scene->targetRef;
            std::string why;
            const auto masks = layerMasks();
            {
                const OpenVRGateOff gate;
                camera->StartDialogueMode(false);
                auto* afterDialogue = camera->currentState.get();
                const auto depthDialogue = camera->tempReturnStates.size();
                ctx.note("StartDialogueMode",
                    std::format("{} ({}), {} return states (from {}), the top {}",
                        stateText(afterDialogue),
                        afterDialogue == dialogue,
                        depthDialogue,
                        depth,
                        stateText(topReturnState(*camera))));
                if (afterDialogue != dialogue || depthDialogue != depth + 1) {
                    why = "StartDialogueMode didn't push the dialogue state";
                }

                // nobody speaks: an alias ID the quest doesn't have
                scene->speakerID = 0x7FFFFFF0;
                scene->targetRef = player->GetHandle();
                RE::ObjectRefHandle got;
                scene->GetLastSpeaker(&got);
                auto* before = at<RE::TESObjectREFR*>(state, DIALOGUE_SPEAKER);
                auto* beforeTarget = at<RE::TESObjectREFR*>(state, DIALOGUE_TARGET);
                if (!got) {
                    dialogue->UpdateActorsAndAction(scene);
                }
                const bool untouched = at<RE::TESObjectREFR*>(state, DIALOGUE_SPEAKER) == before && at<RE::TESObjectREFR*>(state, DIALOGUE_TARGET) == beforeTarget;

                // the player speaks, to the player (a target equal to the speaker becomes the player or the state's own +0x180)
                scene->speakerID = 0xFFFFFFFE;
                RE::ObjectRefHandle speaker;
                scene->GetLastSpeaker(&speaker);
                dialogue->UpdateActorsAndAction(scene);
                auto* kept = at<RE::TESObjectREFR*>(state, DIALOGUE_SPEAKER);
                auto* target = at<RE::TESObjectREFR*>(state, DIALOGUE_TARGET);
                ctx.note("UpdateActorsAndAction",
                    std::format("scene {:08X}: no speaker (GetLastSpeaker empty {}) -> unchanged {}; the player (GetLastSpeaker {:08X}) -> speaker {:08X}, target {:08X}",
                        scene->GetFormID(),
                        !got,
                        untouched,
                        speaker ? speaker.get()->GetFormID() : 0,
                        kept ? kept->GetFormID() : 0,
                        target ? target->GetFormID() : 0));
                if (why.empty() && (got || !untouched)) {
                    why = "UpdateActorsAndAction changed the state with no speaker in the scene";
                }
                if (why.empty() && (speaker.get().get() != player || kept != player)) {
                    why = "UpdateActorsAndAction didn't keep the scene's last speaker (the player) at +0x188";
                }
                scene->speakerID = savedSpeaker;
                scene->targetRef = savedTarget;
                restoreCamera(*camera, original, depth);
                camera->allowAutoVanityMode = allowVanity;
            }
            const auto reenabled = reenableDialogueEvents(masks);
            ctx.note("input layers", reenabled.empty() ? "no user event left disabled" : "enabled again:" + reenabled);
            const bool restored = camera->currentState.get() == original && camera->tempReturnStates.size() == depth;
            ctx.note("restored", std::format("{}, {} return states", stateText(camera->currentState.get()), camera->tempReturnStates.size()));
            if (why.empty() && !restored) {
                why = "PopState / SetState didn't bring the original state back";
            }
            return why.empty() ? Step::pass("dialogue state current, speaker kept from the scene") : Step::fail(why);
        }

        // ------------------------------------------------------------------------- R13/actors-blend-out

        struct BlendRun
        {
            int phase = 0;
            std::uint32_t since = 0;
            float maxTimer = 0.0f;
            float limit = 0.0f;
            std::uint8_t savedFlags = 0;
            float savedTimer = 0.0f;
        };

        std::size_t blendFlagsOffset()
        {
            return REL::Module::IsVR() ? 0x12A1 : 0xE01;
        }

        std::size_t blendTimerOffset()
        {
            return REL::Module::IsVR() ? 0x11C4 : 0xD54;
        }

        /**
         * SetBlendingOutFirstPersonRotationOffset judged by the engine's reader, PlayerCharacter::UpdateActor3DPosition
         * (VR 0xF2D240, OG 566261): while bit 5 is set it adds the frame's time to the timer and clears the bit once the
         * timer reaches fSecondsToBlendOut1stPersonRotationOffset. Phase 0: true; phase 1: false on the clear bit (which sets
         * it); phase 2: true then false (the bit stays clear, the timer at 0). The player's bit and timer come back.
         */
        Step blendStep(Context& ctx, BlendRun& a_run)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::fail("no player");
            }
            auto& flags = at<std::uint8_t>(player, blendFlagsOffset());
            auto& timer = at<float>(player, blendTimerOffset());
            const auto finish = [&](Step a_answer) {
                flags = static_cast<std::uint8_t>((flags & ~0x20) | (a_run.savedFlags & 0x20));
                timer = a_run.savedTimer;
                return a_answer;
            };
            const auto frames = [&] {
                return static_cast<std::uint32_t>(a_run.limit * 90.0f * 3.0f) + 240;
            };
            if (ctx.step() == 0) {
                if (player->IsOnMount()) {
                    return Step::skip("the player is on a mount: the call does nothing");
                }
                // an INI setting with no section (SettingT<INISettingCollection>, VR 0x37D0890, AE 0x2F34980; 0.6 by default),
                // not a game setting
                auto* settings = RE::INISettingCollection::GetSingleton();
                auto* setting = settings ? settings->GetSetting("fSecondsToBlendOut1stPersonRotationOffset") : nullptr;
                if (!setting || setting->GetType() != RE::Setting::SETTING_TYPE::kFloat) {
                    return Step::fail("no fSecondsToBlendOut1stPersonRotationOffset INI setting");
                }
                a_run.limit = setting->GetFloat();
                a_run.savedFlags = flags;
                a_run.savedTimer = timer;
                ctx.note("fSecondsToBlendOut1stPersonRotationOffset", std::format("{}", a_run.limit));
                if (a_run.limit <= 0.0f) {
                    return Step::skip("the blend-out time is 0: the reader clears the bit on its first frame");
                }
                player->SetBlendingOutFirstPersonRotationOffset(true);
                a_run.since = 0;
                a_run.maxTimer = 0.0f;
                return Step::next();
            }
            ++a_run.since;
            if (a_run.phase < 2) {
                if ((flags & 0x20) != 0) {
                    a_run.maxTimer = (std::max)(a_run.maxTimer, timer);
                    if (a_run.since < frames()) {
                        return Step::next();
                    }
                    if (a_run.maxTimer <= 0.0f) {
                        return finish(Step::skip(std::format("phase {}: UpdateActor3DPosition never advanced the timer (it didn't run on the player)", a_run.phase)));
                    }
                    return finish(Step::fail(std::format("phase {}: the engine's reader advanced the timer to {} but never cleared bit 5", a_run.phase, timer)));
                }
                ctx.note(std::format("phase {}", a_run.phase), std::format("bit 5 cleared after {} frames, timer {} (largest seen {})", a_run.since, timer, a_run.maxTimer));
                if (timer + 1e-4f < a_run.limit) {
                    return finish(Step::fail(std::format("phase {}: bit 5 cleared before the timer reached the blend-out time", a_run.phase)));
                }
                ++a_run.phase;
                a_run.since = 0;
                a_run.maxTimer = 0.0f;
                if (a_run.phase == 1) {
                    player->SetBlendingOutFirstPersonRotationOffset(false);
                    if ((flags & 0x20) == 0) {
                        return finish(Step::fail("false on a clear bit didn't set it"));
                    }
                } else {
                    player->SetBlendingOutFirstPersonRotationOffset(true);
                    player->SetBlendingOutFirstPersonRotationOffset(false);
                }
                return Step::next();
            }
            if ((flags & 0x20) != 0 || !common::fEqual(timer, 0.0f)) {
                return finish(Step::fail(std::format("phase 2: after true then false the bit is {} and the timer {}", (flags & 0x20) != 0, timer)));
            }
            return a_run.since < 30 ? Step::next() : finish(Step::pass("the engine's reader advanced and cleared the bit both times, and left it clear after true then false"));
        }

#ifdef ENABLE_FALLOUT_VR
        // ------------------------------------------------------------------------- R13/actors-update-vrui (VR)

        constexpr float OWN_DELTA = 0.0123f;
        // PlayerCharacter (VR): the yaw the world-space UI is anchored to, the head's yaw, both written by UpdateVRUI
        constexpr std::size_t UI_ANCHOR_YAW = 0x890;
        constexpr std::size_t UI_HEAD_YAW = 0x894;
        constexpr std::size_t UI_RECENTER_FLAGS = 0x12A3;

        /**
         * The game's three calls of UpdateVRUI (VR 0xEF7180), at their E8 sites: XDI.dll patches the function's start,
         * not its callers. ThisFloatInts keeps the delta (xmm1) and passes the bool (r8) on.
         */
        re::WatchSpec updateVRUISites()
        {
            const auto base = REL::Module::get().base();
            static const REL::Relocation<std::uintptr_t> function{ REL::VariantID(0, 0, 0xEF7180) };
            return { .binding = "PlayerCharacter::UpdateVRUI",
                .function = function.address(),
                .shape = re::WatchShape::ThisFloatInts,
                .sites = { base + 0xEF1A04, base + 0xEF79D0, base + 0xF2C471 } };
        }

        float lagMaxDistance()
        {
            constexpr auto name = "fHmdRotationLagMaxDistance:VRUI";
            RE::Setting* setting = nullptr;
            if (auto* ini = RE::INISettingCollection::GetSingleton()) {
                setting = ini->GetSetting(name);
            }
            if (!setting) {
                if (auto* prefs = RE::INIPrefSettingCollection::GetSingleton()) {
                    setting = prefs->GetSetting(name);
                }
            }
            return setting && setting->GetType() == RE::Setting::SETTING_TYPE::kFloat ? setting->GetFloat() : -1.0f;
        }

        /**
         * The game's calls of UpdateVRUI over 60 frames are on the player with a frame's delta. Then the binding's own
         * call through XDI's hook runs the game's body: with the anchor yaw put half a turn from the head's, UpdateVRUI(d,
         * true) clamps it to fHmdRotationLagMaxDistance:VRUI from the head yaw it writes; UpdateVRUI(d, false) only
         * rebuilds the UI roots and leaves the yaw. The anchor and head yaw come back.
         */
        Step updateVRUIStep(Context& ctx)
        {
            const auto spec = updateVRUISites();
            auto& watch = re::installWatch(spec);
            if (ctx.step() == 0) {
                watch.clear();
                return Step::next();
            }
            if (ctx.frame() < 60) {
                return Step::next();
            }
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto why = judge(ctx, spec, watch, [&](const re::WatchCall& a_call) -> std::optional<std::string> {
                if (a_call.args[0] != reinterpret_cast<std::uint64_t>(player)) {
                    return "a call not on the player";
                }
                if (a_call.floats[0] < 0.0f || a_call.floats[0] >= 1.0f) {
                    return std::format("a delta of {} s", a_call.floats[0]);
                }
                return std::nullopt;
            });
            if (why) {
                return Step::fail(*why);
            }
            const auto* ui = RE::UI::GetSingleton();
            if (ui && ui->GetMember(&RE::UI::menuMode) > 0) {
                return Step::skip("a menu is open (UI::menuMode): UpdateVRUI keeps the anchor yaw as it is");
            }
            if ((at<std::uint8_t>(player, UI_RECENTER_FLAGS) & 2) != 0) {
                return Step::skip("the recenter flag (0x12A3 bit 1) is set: UpdateVRUI recenters instead of clamping");
            }
            const float maxDegrees = lagMaxDistance();
            if (maxDegrees <= 0.0f || maxDegrees >= 170.0f) {
                return Step::fail(std::format("fHmdRotationLagMaxDistance:VRUI is {}: no clamp to see", maxDegrees));
            }
            const float maxRadians = maxDegrees * std::numbers::pi_v<float> / 180.0f;
            float saved[4];
            std::memcpy(saved, &at<float>(player, UI_ANCHOR_YAW), sizeof(saved));
            at<float>(player, UI_ANCHOR_YAW) = wrapAngle(at<float>(player, UI_HEAD_YAW) + std::numbers::pi_v<float>);
            player->UpdateVRUI(OWN_DELTA, true);
            const float anchor = at<float>(player, UI_ANCHOR_YAW);
            const float head = at<float>(player, UI_HEAD_YAW);
            const float distance = std::fabs(wrapAngle(head - anchor));
            std::memcpy(&at<float>(player, UI_ANCHOR_YAW), saved, sizeof(saved));
            player->UpdateVRUI(OWN_DELTA, false);
            const bool yawKept = common::fEqual(at<float>(player, UI_ANCHOR_YAW), saved[0]);
            ctx.note("UpdateVRUI(d, true)", std::format("anchor {} from the head {}: {} rad, the clamp {} rad ({} degrees)", anchor, head, distance, maxRadians, maxDegrees));
            ctx.note("UpdateVRUI(d, false)", std::format("the anchor yaw left alone {}", yawKept));
            if (std::fabs(distance - maxRadians) > 1e-3f) {
                return Step::fail("UpdateVRUI(d, true) didn't clamp the anchor yaw to fHmdRotationLagMaxDistance from the head");
            }
            return yawKept ? Step::pass("the game's calls seen at their sites; the binding's call ran the game's body") : Step::fail("UpdateVRUI(d, false) changed the anchor yaw");
        }
#endif
    }

    REBENCH_PROBE("R13", "actors-camera-pov", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .byName = true, // clears VR's IVRSystem pointer for one step: run alone
            .description = "PlayerCamera::StartAutoVanityMode pushes the auto vanity state and Set1stPerson sets the first person state "
                           "(VR: with the OpenVR gate off for the one step); PopState / SetState bring the original back in the same step",
        },
        povStep);

    REBENCH_PROBE("R13", "actors-camera-dialogue", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .byName = true, // clears VR's IVRSystem pointer for one step: run alone
            .description = "PlayerCamera::StartDialogueMode pushes the dialogue state (VR: with the OpenVR gate off for the "
                           "step); DialogueCameraState::UpdateActorsAndAction keeps a scene's last speaker; all put back in the step",
        },
        dialogueStep);

    REBENCH_PROBE("R13", "actors-blend-out", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3000,
            .description = "PlayerCharacter::SetBlendingOutFirstPersonRotationOffset judged by the engine's reader "
                           "(UpdateActor3DPosition advances the timer and clears the bit at fSecondsToBlendOut1stPersonRotationOffset)",
        },
        [](Context& ctx) {
            return blendStep(ctx, ctx.state<BlendRun>());
        });

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("R13", "actors-update-vrui", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 120,
            .description = "VR: PlayerCharacter::UpdateVRUI's game calls watched at their sites (XDI.dll patches its start); the "
                           "binding's call clamps a far anchor yaw to fHmdRotationLagMaxDistance:VRUI from the head (true), "
                           "leaves it with false",
        },
        updateVRUIStep);
#endif
}

// ---- part fx: material swaps, decals, temp effects (debris, terrain), addon queueing, the LooksMenu's bone regions
// and face customization
namespace re_bench::probe::r13_actors_fx
{
    namespace
    {
        using namespace d_common;

        // a toolbox without items, scripts or respawn; the 10mm pistol and the pipe gun
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr std::array<RE::TESFormID, 2> GUNS{ 0x4822, 0x24F55 };
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::uint32_t NO_BODY = 0x7FFFFFFF;
        constexpr auto NONE = static_cast<std::uint32_t>(-1);

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        RE::PlayerCharacter& player()
        {
            return *RE::PlayerCharacter::GetSingleton();
        }

        /**
         * A reference of a_base the probe owns, a_ahead units in front of the player and a_side to its right.
         */
        RE::ObjectRefHandle placeAhead(Context& ctx, RE::TESBoundObject& a_base, const float a_ahead, const float a_side = 0.0f)
        {
            const auto& me = player();
            const float heading = me.data.angle.z;
            auto position = me.data.location;
            position.x += std::sin(heading) * a_ahead + std::cos(heading) * a_side;
            position.y += std::cos(heading) * a_ahead - std::sin(heading) * a_side;
            const auto handle = game::placeInWorld(a_base, position, 0.0f);
            if (const auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.ownRef(reference->GetFormID());
            }
            return handle;
        }

        void removeOwn(Context& ctx, RE::ObjectRefHandle& a_handle)
        {
            if (const auto reference = a_handle ? a_handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                ctx.destroyRef(reference->GetFormID(), [&] {
                    game::deleteReference(*reference);
                });
            }
            a_handle = {};
        }

        template <class T>
        T& at(void* a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
        }

        RE::bhkWorld* cellWorld(RE::TESObjectREFR& a_reference)
        {
            auto* cell = a_reference.GetParentCell();
            return cell ? cell->GetbhkWorld() : nullptr;
        }

        // ------------------------------------------------------------------------------------------- watch specs

        // BSTempEffectDebris::InitHavok (VR 0x71D9B0; int3 padding before it on all four)
        re::WatchSpec initHavokSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(1459473, 2212061) };
            return { .binding = "BSTempEffectDebris::InitHavok", .function = at.address(), .prologues = { "4056574154", "4889742420", "4889742420", "4056574154" } };
        }

        // BGSDecalManager::InitializeNonSkinnedDecal(data, force): AddDecal's world-decal call, the decal's index or -1
        re::WatchSpec nonSkinnedDecalSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1228078, 2193650, 0x186F80) };
            return { .binding = "BGSDecalManager::InitializeNonSkinnedDecal",
                .function = at.address(),
                .prologues = { "405553564154", "405553564155", "405553564155", "405553564154" } };
        }

        // TESModel::QueueAddons (VR 0x167460)
        re::WatchSpec queueAddonsSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::RelocationID(573534, 2193307) };
            return { .binding = "TESModel::QueueAddons", .function = at.address(), .prologues = { "4C8BDC554156", "4C8BDC4154", "4C8BDC4154", "4C8BDC554156" } };
        }

        // TESModelDB::TESQueuedHandles::AddRequest(handles, model, args): QueueAddons' request of each addon's model
        re::WatchSpec addRequestSpec()
        {
            static const REL::Relocation<std::uintptr_t> at{ REL::VariantID(1227170, 2192612, 0x13E2E0) };
            return { .binding = "TESModelDB::TESQueuedHandles::AddRequest", .function = at.address(), .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } };
        }

        // ------------------------------------------------------------------------------------------- engine functions the probes read with

        /**
         * TESDataHandler::GetAddonNode: the addon node of an index, the lookup QueueAddons itself makes (VR 0x11A5D0).
         */
        RE::BGSAddonNode* addonNode(const std::uint32_t a_index)
        {
            using func_t = RE::BGSAddonNode* (*)(RE::TESDataHandler*, std::uint32_t);
            static const REL::Relocation<func_t> func{ REL::VariantID(177954, 2192284, 0x11A5D0) };
            return func(RE::TESDataHandler::GetSingleton(), a_index);
        }

        /**
         * BSTextureArray::StaticTexture::PollLoadSlices: whether the texture array's slices have loaded, the engine's own
         * wait in GenerateFaceCustomizationForNPC (VR 0x1D68410).
         */
        bool pollLoadSlices(RE::NiTexture* a_texture)
        {
            using func_t = bool (*)(RE::NiTexture*);
            static const REL::Relocation<func_t> func{ REL::VariantID(742955, 2276278, 0x1D68410) };
            return func(a_texture);
        }

        /**
         * BGSChargenUtils::GetFacialBoneRegionCount: the edited NPC's race's facial bone regions (VR 0xCF51E0), the count
         * InitializeBoneRegions loops over.
         */
        std::uint32_t facialBoneRegionCount(RE::BGSChargenUtils* a_utils)
        {
            using func_t = std::uint32_t (*)(RE::BGSChargenUtils*);
            static const REL::Relocation<func_t> func{ REL::VariantID(942059, 2227295, 0xCF51E0) };
            return func(a_utils);
        }

        /**
         * BSTerrainEffect's constructor (VR 0x728F70; 0xB8 bytes on all four, as PlayTerrainEffect allocates).
         */
        RE::BSTerrainEffect* makeTerrainEffect()
        {
            using func_t = RE::BSTerrainEffect* (*)(void*);
            static const REL::Relocation<func_t> ctor{ REL::VariantID(202004, 2212176, 0x728F70) };
            void* memory = RE::malloc(sizeof(RE::BSTerrainEffect));
            if (!memory) {
                return nullptr;
            }
            std::memset(memory, 0, sizeof(RE::BSTerrainEffect));
            return ctor(memory);
        }

        // ------------------------------------------------------------------------------------------- R13/actors-material-swap-fn

        std::string normal(std::string_view a_path)
        {
            std::string text{ a_path };
            std::ranges::transform(text, text.begin(), [](unsigned char a_char) {
                return a_char == '/' ? '\\' : static_cast<char>(std::tolower(a_char));
            });
            constexpr std::string_view prefix = "materials\\";
            if (text.starts_with(prefix)) {
                text.erase(0, prefix.size());
            }
            return text;
        }

        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < 60000; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        RE::BSShaderProperty* lightingOf(RE::BSGeometry* a_shape)
        {
            auto* property = a_shape ? a_shape->GetRuntimeData().properties[1].get() : nullptr;
            return property && className(property) == "BSLightingShaderProperty" ? static_cast<RE::BSShaderProperty*>(static_cast<RE::NiProperty*>(property)) : nullptr;
        }

        struct SwapCopy
        {
            RE::NiPointer<RE::NiObject> copy;
            RE::BSGeometry* shape = nullptr;
            RE::BSShaderProperty* property = nullptr;
        };

        SwapCopy cloneShape(RE::BSGeometry& a_shape)
        {
            SwapCopy made;
            made.copy.reset(a_shape.Clone());
            made.shape = made.copy ? static_cast<RE::NiAVObject*>(made.copy.get())->IsGeometry() : nullptr;
            made.property = lightingOf(made.shape);
            return made;
        }

        /**
         * A world shape whose lighting material a game swap replaces, cloned four times (NiObject::Clone gives each its
         * own property): the tested Apply with the swap on the first; SwapMaterials with the swap, with a component of the
         * probe's own whose swapForm is the swap (a_swap null: VR 0x53D42 reads +0x30), and with a component without one
         * on the others. The swapped clones' materials are copies of Apply's (tested IsCopy); the last keeps its own.
         */
        Step materialSwapStep(Context& ctx)
        {
            std::map<std::string, RE::BGSMaterialSwap*> swaps;
            for (auto* swap : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSMaterialSwap>()) {
                if (!swap) {
                    continue;
                }
                for (const auto& [original, entry] : swap->swapMap) {
                    if (!original.empty() && !entry.swapMaterial.empty() && normal(original.c_str()) != normal(entry.swapMaterial.c_str())) {
                        swaps.try_emplace(normal(original.c_str()), swap);
                    }
                }
            }
            RE::BSGeometry* shape = nullptr;
            RE::BGSMaterialSwap* swap = nullptr;
            walk(RE::Main::GetWorldRootNode(), [&](RE::NiAVObject& a_object) {
                auto* geometry = shape ? nullptr : a_object.IsGeometry();
                if (auto* property = lightingOf(geometry)) {
                    if (const auto found = swaps.find(normal(property->name.c_str())); found != swaps.end()) {
                        shape = geometry;
                        swap = found->second;
                    }
                }
            });
            if (!shape || !swap) {
                return Step::fail("no world shape uses a material a swap replaces");
            }
            std::array<SwapCopy, 4> copies{ cloneShape(*shape), cloneShape(*shape), cloneShape(*shape), cloneShape(*shape) };
            for (const auto& made : copies) {
                if (!made.property || made.property == lightingOf(shape)) {
                    return Step::fail("a clone has no lighting property of its own");
                }
            }
            std::array<const RE::BSShaderMaterial*, 4> before{};
            for (std::size_t i = 0; i < copies.size(); ++i) {
                before[i] = copies[i].property->material;
            }

            // a component of the probe's own: the body reads only swapForm (+0x30) and colorRemappingIndex (+0x38)
            alignas(RE::BGSModelMaterialSwap) std::array<std::byte, sizeof(RE::BGSModelMaterialSwap)> storage{};
            auto& component = *reinterpret_cast<RE::BGSModelMaterialSwap*>(storage.data());
            component.swapForm = swap;
            component.colorRemappingIndex = FLT_MAX;
            alignas(RE::BGSModelMaterialSwap) std::array<std::byte, sizeof(RE::BGSModelMaterialSwap)> emptyStorage{};
            auto& empty = *reinterpret_cast<RE::BGSModelMaterialSwap*>(emptyStorage.data());
            empty.swapForm = nullptr;
            empty.colorRemappingIndex = FLT_MAX;

            RE::BGSModelMaterialSwap::Apply(copies[0].shape, swap, FLT_MAX, FLT_MAX, nullptr);
            RE::BGSModelMaterialSwap::SwapMaterials(copies[1].shape, nullptr, swap, nullptr, nullptr);
            RE::BGSModelMaterialSwap::SwapMaterials(copies[2].shape, &component, nullptr, nullptr, nullptr);
            RE::BGSModelMaterialSwap::SwapMaterials(copies[3].shape, &empty, nullptr, nullptr, nullptr);

            const auto* applied = copies[0].property->material;
            std::string seen;
            for (std::size_t i = 0; i < copies.size(); ++i) {
                const auto* now = copies[i].property->material;
                seen += std::format(" {}: {} -> {} (copy of Apply's {})",
                    i,
                    static_cast<const void*>(before[i]),
                    static_cast<const void*>(now),
                    now && applied && now->IsCopy(applied));
            }
            ctx.note("shape", std::format("'{}' by {}", shape->name.c_str(), formText(swap)));
            ctx.note("materials", seen);
            if (applied == before[0]) {
                return Step::fail("the tested Apply didn't change the first clone's material (set up)");
            }
            for (const std::size_t i : { 1, 2 }) {
                const auto* now = copies[i].property->material;
                if (now == before[i] || !now || !now->IsCopy(applied)) {
                    return Step::fail(i == 1 ? "SwapMaterials with a swap didn't give the clone the material Apply gives"
                                             : "SwapMaterials with the component's swapForm didn't give the clone the material Apply gives");
                }
            }
            if (copies[3].property->material != before[3]) {
                return Step::fail("SwapMaterials with a component without a swap changed the material");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R13/actors-decal

        /**
         * A world decal's creation data as DECAL_CREATION_DATA's constructor (VR 0x18D2D0, OG 78669, alike) leaves it,
         * with a downward projection at a_origin as SCISSORS writes one: rows across, along, into; the impact's textures
         * and sizes; no merging (placement radius 0).
         */
        void fillDecal(RE::DECAL_CREATION_DATA& a_data, const RE::BGSImpactData& a_impact, const RE::NiPoint3& a_origin, RE::TESObjectCELL* a_cell)
        {
            const float heading = player().data.angle.z;
            const RE::NiPoint3 along{ std::sin(heading), std::cos(heading), 0.0f };
            const RE::NiPoint3 into{ 0.0f, 0.0f, -1.0f };
            const RE::NiPoint3 across{ along.y * into.z - along.z * into.y, along.z * into.x - along.x * into.z, along.x * into.y - along.y * into.x };
            a_data.projection.entry[0] = RE::NiPoint4(across.x, across.y, across.z, 0.0f);
            a_data.projection.entry[1] = RE::NiPoint4(along.x, along.y, along.z, 0.0f);
            a_data.projection.entry[2] = RE::NiPoint4(into.x, into.y, into.z, 0.0f);
            a_data.origin = RE::NiPoint3A{ a_origin.x, a_origin.y, a_origin.z };
            a_data.direction = RE::NiPoint3A{ into.x, into.y, into.z };
            a_data.surfaceNormal = RE::NiPoint3A{ 0.0f, 0.0f, 1.0f };
            a_data.objRef = {};
            a_data.avObj = nullptr;
            a_data.clone = nullptr;
            a_data.texSet = a_impact.decalTextureSet;
            a_data.texSet2 = a_impact.decalTextureSet2;
            a_data.index = -1;
            const auto& sizes = a_impact.decalData.data;
            a_data.decalWidth = (std::max)(sizes.decalMaxWidth, 16.0f);
            a_data.decalHeight = (std::max)(sizes.decalMaxHeight, 16.0f);
            a_data.decalDepth = (std::max)(sizes.depth, 16.0f);
            a_data.parentCell = a_cell;
            a_data.parallaxOcclusionScale = 0.0f;
            a_data.skinnedDecalNode = nullptr;
            a_data.specular = 4.0f;
            a_data.decalEpsilon = 15.0f;
            a_data.placementRadius = 0.0f;
            a_data.vertexColor.r = 1.0f;
            a_data.vertexColor.g = 1.0f;
            a_data.vertexColor.b = 1.0f;
            a_data.bodyParts = 0;
            a_data.subTex = 0;
            a_data.permanent = false;
            a_data.parallaxOcclusionShadows = true;
            a_data.alphaTesting = true;
            a_data.alphaBlending = false;
            a_data.multiplicativeBlending = false;
            a_data.parallaxOcclusionMaxPasses = 0;
            a_data.modelSpace = false;
            a_data.forceFade = false;
            a_data.twoSided = false;
            a_data.preprocessed = false;
            a_data.manualSaveLoad = false;
            a_data.sceneGraphIndex = 0;
            a_data.decalLifetime = 10.0f;
            a_data.dynamic = false;
            a_data.useGbufferNormal = true;
        }

        struct DecalCall
        {
            bool called = false;
            std::uint32_t index = NONE;
            std::uint64_t force = 0;
        };

        /**
         * The InitializeNonSkinnedDecal call a_before..now on this thread made for a_data, if any.
         */
        DecalCall decalCallFor(const re::Watch& a_watch, const std::uint32_t a_before, const void* a_data)
        {
            DecalCall found;
            if (a_watch.calls() == a_before) {
                return found;
            }
            for (const auto& call : a_watch.recent()) {
                if (call.args[1] == reinterpret_cast<std::uint64_t>(a_data)) {
                    found = { true, static_cast<std::uint32_t>(call.result), call.args[2] & 0xFF };
                }
            }
            return found;
        }

        /**
         * AddDecal with world decals of the probe's own, judged by the engine's own world-decal call
         * (InitializeNonSkinnedDecal, watched: the data, the force flag and the index it gives) and by the group's IDs
         * (BGSDecalGroup::AddDecalID, VR 0x18EBB0, appends to decalGroup): one 100000 units away isn't added without
         * a_force (the fDecalLOD0 distance) and is with it; one at the player's feet is added unless bDecals is off or the
         * frame's iMaxDecalsPerFrame is reached (noted); only a call with a group puts its index in the group.
         */
        Step decalStep(Context& ctx)
        {
            auto& watch = re::installWatch(nonSkinnedDecalSpec());
            if (!watch.written()) {
                return Step::fail("no hook on InitializeNonSkinnedDecal: " + watch.failure());
            }
            auto* manager = RE::BGSDecalManager::GetSingleton();
            auto* cell = player().GetParentCell();
            const RE::BGSImpactData* impact = nullptr;
            for (auto* each : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSImpactData>()) {
                if (each && each->decalTextureSet) {
                    impact = each;
                    break;
                }
            }
            if (!manager || !cell || !impact) {
                return Step::fail("no decal manager, player cell or impact data with a decal texture set");
            }
            const auto& me = player().data.location;
            const float heading = player().data.angle.z;
            const RE::NiPoint3 near{ me.x + std::sin(heading) * 120.0f, me.y + std::cos(heading) * 120.0f, me.z + 20.0f };
            const RE::NiPoint3 other{ near.x + 60.0f, near.y, near.z };
            const RE::NiPoint3 far{ me.x + 100000.0f, me.y, me.z };
            alignas(16) RE::DECAL_CREATION_DATA nearData{};
            alignas(16) RE::DECAL_CREATION_DATA otherData{};
            alignas(16) RE::DECAL_CREATION_DATA farData{};
            alignas(16) RE::DECAL_CREATION_DATA farForced{};
            fillDecal(nearData, *impact, near, cell);
            fillDecal(otherData, *impact, other, cell);
            fillDecal(farData, *impact, far, cell);
            fillDecal(farForced, *impact, far, cell);
            RE::BGSDecalGroup group{};

            auto before = watch.calls();
            manager->AddDecal(nearData, false, &group);
            const auto nearCall = decalCallFor(watch, before, &nearData);
            const auto groupAfterNear = group.decalGroup.size();
            before = watch.calls();
            manager->AddDecal(otherData, false, nullptr);
            const auto otherCall = decalCallFor(watch, before, &otherData);
            before = watch.calls();
            manager->AddDecal(farData, false, &group);
            const auto farCall = decalCallFor(watch, before, &farData);
            before = watch.calls();
            manager->AddDecal(farForced, true, &group);
            const auto forcedCall = decalCallFor(watch, before, &farForced);

            std::string ids;
            for (const auto id : group.decalGroup) {
                ids += std::format(" {}", id);
            }
            ctx.note("impact", formText(impact));
            ctx.note("calls",
                std::format("near {} (index {}), near without a group {} (index {}), far {}, far forced {} (index {}, force {}); group IDs{}",
                    nearCall.called,
                    nearCall.index,
                    otherCall.called,
                    otherCall.index,
                    farCall.called,
                    forcedCall.called,
                    forcedCall.index,
                    forcedCall.force,
                    ids));
            if (farCall.called) {
                return Step::fail("AddDecal added a decal past fDecalLOD0 without a_force");
            }
            if (!forcedCall.called || forcedCall.force != 1 || forcedCall.index == NONE) {
                return Step::fail("AddDecal with a_force didn't make the engine's world decal (or passed another force)");
            }
            const auto inGroup = [&](const std::uint32_t a_id) {
                return std::ranges::find(group.decalGroup, a_id) != group.decalGroup.end();
            };
            if (!inGroup(forcedCall.index)) {
                return Step::fail("the forced decal's index isn't in the group AddDecal was given");
            }
            if (nearCall.called && nearCall.index != NONE && (groupAfterNear != 1 || !inGroup(nearCall.index))) {
                return Step::fail("the near decal's index isn't in its group");
            }
            if (otherCall.called && otherCall.index != NONE && inGroup(otherCall.index)) {
                return Step::fail("a decal added without a group has its index in the group");
            }
            if (!nearCall.called) {
                ctx.note("near", "not added without a_force: bDecals:Decals off or iMaxDecalsPerFrame reached this frame");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R13/actors-debris-havok

        // what InitHavok's watch kept of the engine's call during EjectShellCasing (game thread only)
        struct DebrisSeen
        {
            bool capturing = false;
            bool own = false;
            std::thread::id thread;
            RE::NiPointer<RE::BSTempEffect> debris;
            std::uint64_t source = 0;
            std::string debrisClass;
        };

        DebrisSeen& debrisSeen()
        {
            static DebrisSeen seen;
            return seen;
        }

        struct DebrisRun
        {
            RE::TESObjectWEAP* gun = nullptr;
            std::uint32_t inHand = 0;
            // what the player held before the probe, given back at the end
            RE::BGSObjectInstance before{ nullptr, nullptr };
        };

        struct BodyState
        {
            bool inWorld = false;
            std::uint32_t id = NO_BODY;
            std::uint32_t group = 0;
        };

        BodyState bodyOf(RE::NiAVObject* a_root, RE::bhkWorld* a_world)
        {
            BodyState state;
            auto* collision = a_root ? RE::bhkUtilFunctions::FindFirstCollisionObject(a_root) : nullptr;
            auto* havok = a_world ? RE::hknpBSWorld::FromBhkWorld(a_world) : nullptr;
            if (!collision || !havok) {
                return state;
            }
            state.id = collision->GetBodyId().value;
            state.inWorld = state.id != NO_BODY && a_world->IsBodyAdded(RE::hknpBodyId{ state.id }) && collision->AccessWorld() == havok;
            state.group = state.inWorld ? RE::CFilter{ collision->GetCollisionFilterInfo() }.GetSystemGroup() : 0;
            return state;
        }

        std::string bodyText(const BodyState& a_state)
        {
            return a_state.inWorld ? std::format("body {:X} group {:X}", a_state.id, a_state.group) : std::format("not in the world (id {:X})", a_state.id);
        }

        // NiAVObject flags bit InitHavok tests on the casing's root (VR 0x71D9D9; og, ng, ae alike)
        constexpr std::uint64_t INIT_HAVOK_CHILD_FLAG = 1ull << 14;

        /**
         * The node InitHavok hands to bhkWorld::SetCollisionGroup (VR 0x71D9D9 .. 0x71DA76, AE 2212061 alike): with flags
         * bit 14 on a fade node its first child (none without children: InitHavok then does nothing); else the root when
         * it has a collision object, else its first child, or its second when the first has none.
         */
        RE::NiAVObject* initHavokGroupNode(RE::NiAVObject* a_root)
        {
            if (!a_root) {
                return nullptr;
            }
            if ((a_root->GetFlags() & INIT_HAVOK_CHILD_FLAG) != 0 && a_root->IsFadeNode()) {
                auto& children = a_root->IsNode()->GetRuntimeData().children;
                return children.empty() ? nullptr : children[0].get();
            }
            auto* node = a_root->IsNode();
            if (RE::bhkNPCollisionObject::GetbhkNPCollisionObject(a_root) || !node) {
                return a_root;
            }
            auto& children = node->GetRuntimeData().children;
            auto* first = children.empty() ? nullptr : children[0].get();
            if (!first) {
                return a_root;
            }
            if (RE::bhkNPCollisionObject::GetbhkNPCollisionObject(first) || children.size() < 2 || !children[1]) {
                return first;
            }
            return children[1].get();
        }

        /**
         * Whether a_object is a_top or under it.
         */
        bool inSubtree(RE::NiAVObject* a_top, const RE::NiAVObject* a_object)
        {
            for (auto* at = a_object; at; at = at->parent) {
                if (at == a_top) {
                    return true;
                }
            }
            return false;
        }

        /**
         * The node whose collision object FindFirstCollisionObject finds under a_root (bodyOf's body).
         */
        RE::NiAVObject* collisionNode(RE::NiAVObject* a_root)
        {
            auto* collision = a_root ? RE::bhkUtilFunctions::FindFirstCollisionObject(a_root) : nullptr;
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; collision && i < queue.size() && i < 64; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                if (RE::bhkNPCollisionObject::GetbhkNPCollisionObject(object) == collision) {
                    return object;
                }
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        queue.push_back(child.get());
                    }
                }
            }
            return nullptr;
        }

        std::string nodeText(const RE::NiAVObject* a_object, const RE::NiAVObject* a_root)
        {
            if (!a_object) {
                return "none";
            }
            const char* name = a_object->name.c_str();
            return std::format("{} '{}'{}", className(a_object), name ? name : "", a_object == a_root ? " (the root)" : "");
        }

        /**
         * Every collision object's body under a_root, breadth first, as "id:group" (or "id:out" when not in a_world).
         */
        std::string bodiesText(RE::NiAVObject* a_root, RE::bhkWorld* a_world)
        {
            std::string text;
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < 64; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                if (auto* collision = RE::bhkNPCollisionObject::GetbhkNPCollisionObject(object)) {
                    const auto id = collision->GetBodyId().value;
                    const bool in = a_world && id != NO_BODY && a_world->IsBodyAdded(RE::hknpBodyId{ id });
                    text += in ? std::format(" {:X}:{:X}", id, RE::CFilter{ collision->GetCollisionFilterInfo() }.GetSystemGroup()) : std::format(" {:X}:out", id);
                }
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
            return text.empty() ? std::string(" none") : text;
        }

        /**
         * A gun in the player's hand (one of the probe's own when the player has none of them) casts a casing through the
         * tested EjectShellCasing: its BSTempEffectDebris constructor calls InitHavok (watched) with the player. InitHavok
         * (VR 0x71D9B0, AE 2212061) adds every collision object under the casing's root to the cell's world
         * (AddObjectsAndMoveController walks the root), then for an actor source gives Actor::GetCollisionFilter's system
         * group only to the subtree of initHavokGroupNode (bhkWorld::SetCollisionGroup, recursive): a body outside it keeps
         * the group it had. On that casing: the tested RemoveObjects takes the body out, InitHavok(null) puts it back, the
         * tested AddObjects and RemoveObjects give it a group of the probe's own, and InitHavok(player) puts it back with
         * the player's group when the node covers the body, else with the probe's group. When flags bit 14 keeps the body
         * out, a last call with the bit cleared on the root (put back after) must give the player's group.
         */
        Step debrisStep(Context& ctx, DebrisRun& a_run)
        {
            auto& me = player();
            const RE::BGSEquipIndex index{ 0 };
            if (ctx.step() == 0) {
                for (const auto id : GUNS) {
                    auto* gun = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                    if (gun && gun->weaponData.ammo) {
                        a_run.gun = gun;
                        break;
                    }
                }
                if (!a_run.gun) {
                    return Step::fail("no 10mm pistol or pipe gun");
                }
                if (me.GetInventoryObjectCount(a_run.gun) == 0) {
                    me.AddObjectToContainer(a_run.gun, nullptr, 1, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                }
                if (me.GetInventoryObjectCount(a_run.gun->weaponData.ammo) == 0) {
                    me.AddObjectToContainer(a_run.gun->weaponData.ammo, nullptr, 10, nullptr, RE::ITEM_REMOVE_REASON::kNone);
                }
                a_run.before = me.GetCurrentWeapon(index);
                RE::ActorEquipManager::GetSingleton()->EquipObject(&me, RE::BGSObjectInstance{ a_run.gun, nullptr }, 0, 1, nullptr, false, false, false, true, false);
                ctx.note("gun", formText(a_run.gun));
                return Step::next();
            }
            const auto held = me.GetCurrentWeapon(index);
            if (held.object != a_run.gun) {
                return ctx.step() < 600 ? Step::next() : Step::fail("the gun doesn't get into the player's hand");
            }
            if (++a_run.inHand < 60) {
                return Step::next();
            }
            // the player's own weapon back: the gun stays when it was theirs, else it goes and what they held comes back
            const auto finish = [&](Step a_answer) {
                if (a_run.before.object != a_run.gun) {
                    const RE::BGSObjectInstance instance{ a_run.gun, nullptr };
                    RE::ActorEquipManager::GetSingleton()->UnequipObject(&me, &instance, 1, nullptr, NONE, false, true, false, true, nullptr);
                    if (a_run.before.object) {
                        RE::ActorEquipManager::GetSingleton()->EquipObject(&me, a_run.before, 0, 1, nullptr, false, false, false, true, false);
                    }
                }
                debrisSeen().debris = nullptr;
                return a_answer;
            };
            auto& watch = re::installWatch(initHavokSpec());
            if (!watch.written()) {
                return finish(Step::fail("no hook on InitHavok: " + watch.failure()));
            }
            auto& seen = debrisSeen();
            seen = {};
            seen.thread = std::this_thread::get_id();
            watch.setAfter([](const re::WatchCall& a_call) {
                auto& kept = debrisSeen();
                if (!kept.capturing || kept.own || kept.debris || std::this_thread::get_id() != kept.thread) {
                    return;
                }
                auto* effect = reinterpret_cast<RE::BSTempEffect*>(a_call.args[0]);
                kept.debrisClass = className(effect);
                kept.source = a_call.args[1];
                if (kept.debrisClass == "BSTempEffectDebris") {
                    kept.debris.reset(effect);
                }
            });
            if (!me.GetCurrentAmmo(index)) {
                me.SetCurrentAmmo(index, a_run.gun->weaponData.ammo);
            }
            seen.capturing = true;
            RE::TESObjectWEAP::EjectShellCasing(me, held, index);
            seen.capturing = false;
            ctx.note("engine call",
                std::format("class {}, source {}",
                    seen.debrisClass.empty() ? "none" : seen.debrisClass,
                    seen.source == reinterpret_cast<std::uint64_t>(&me) ? "the player" : std::format("{:X}", seen.source)));
            if (!seen.debris) {
                return finish(Step::fail("EjectShellCasing made no casing whose InitHavok the engine called"));
            }
            if (seen.source != reinterpret_cast<std::uint64_t>(&me)) {
                return finish(Step::fail("the engine's InitHavok had another source than the shooter"));
            }
            auto* debris = static_cast<RE::BSTempEffectDebris*>(seen.debris.get());
            auto* root = debris->Get3D();
            auto* world = cellWorld(me);
            const auto playerGroup = me.GetCollisionFilter().GetSystemGroup();
            const auto engine = bodyOf(root, world);
            ctx.note("player group", std::format("{:X}", playerGroup));
            ctx.note("after the engine's call", std::format("{}; every body:{}", bodyText(engine), bodiesText(root, world)));
            if (!engine.inWorld) {
                return finish(Step::skip("the casing has no body in the world after the engine's InitHavok: nothing to judge"));
            }

            constexpr std::uint32_t OWN_GROUP = 0x1234;
            seen.own = true;
            const bool removed = RE::bhkWorld::RemoveObjects(root, true, true) && !bodyOf(root, world).inWorld;
            debris->InitHavok(nullptr);
            const auto withNull = bodyOf(root, world);
            RE::bhkWorld::RemoveObjects(root, true, true);
            world->AddObjects(root, true, false, OWN_GROUP, true);
            const auto withOwn = bodyOf(root, world);
            RE::bhkWorld::RemoveObjects(root, true, true);
            debris->InitHavok(&me);
            const auto withPlayer = bodyOf(root, world);
            seen.own = false;
            ctx.note("calls",
                std::format("removed {}; InitHavok(null): {}; AddObjects: {}; InitHavok(player): {} (every body:{})",
                    removed,
                    bodyText(withNull),
                    bodyText(withOwn),
                    bodyText(withPlayer),
                    bodiesText(root, world)));
            ctx.note("the engine's call vs the probe's", std::format("group {:X} then {:X}, the player's {:X}", engine.group, withPlayer.group, playerGroup));
            if (!removed) {
                return finish(Step::fail("the tested RemoveObjects didn't take the casing out (set up)"));
            }
            if (!withNull.inWorld || !withPlayer.inWorld) {
                return finish(Step::fail("InitHavok didn't put the casing's body back in its cell's world"));
            }
            if (withOwn.group != OWN_GROUP) {
                return finish(Step::fail("the tested AddObjects didn't give the probe's group (set up)"));
            }
            auto* bodyNode = collisionNode(root);
            auto* groupNode = initHavokGroupNode(root);
            const bool covered = bodyNode && inSubtree(groupNode, bodyNode);
            ctx.note("nodes",
                std::format("the body's {}, InitHavok's group node {}, covered {}; root flags bit 14 {}",
                    nodeText(bodyNode, root),
                    nodeText(groupNode, root),
                    covered,
                    (root->GetFlags() & INIT_HAVOK_CHILD_FLAG) != 0));
            if (covered) {
                if (withPlayer.group != playerGroup) {
                    return finish(Step::fail("InitHavok with the player as source didn't give the body under its group node the player's collision group"));
                }
                return finish(Step::pass());
            }
            if (withPlayer.group != withOwn.group) {
                return finish(Step::fail("InitHavok changed the group of a body outside the node it gives the group to"));
            }
            if ((root->GetFlags() & INIT_HAVOK_CHILD_FLAG) == 0) {
                return finish(Step::pass("the casing's body is outside InitHavok's group node: the group stays, as the code says"));
            }
            auto& flags = root->flags.flags;
            const auto savedFlags = flags;
            flags &= ~INIT_HAVOK_CHILD_FLAG;
            const bool coveredNow = bodyNode && inSubtree(initHavokGroupNode(root), bodyNode);
            seen.own = true;
            RE::bhkWorld::RemoveObjects(root, true, true);
            debris->InitHavok(&me);
            seen.own = false;
            flags = savedFlags;
            const auto withBitClear = bodyOf(root, world);
            ctx.note("flags bit 14 cleared", std::format("covered {}; InitHavok(player): {}", coveredNow, bodyText(withBitClear)));
            if (!coveredNow) {
                return finish(Step::pass("the casing's body is outside InitHavok's group node with or without flags bit 14: the group stays"));
            }
            if (!withBitClear.inWorld || withBitClear.group != playerGroup) {
                return finish(Step::fail("with the body under its group node, InitHavok(player) didn't give the player's collision group"));
            }
            return finish(Step::pass("flags bit 14 keeps the casing's body outside the group node (the group stays); without it the player's group"));
        }

        // ------------------------------------------------------------------------------------------- R13/actors-terrain-effect

        struct TerrainRun
        {
            RE::ObjectRefHandle box;
            RE::NiPointer<RE::BSTerrainEffect> effect;
            std::string model;
            std::uint32_t waited = 0;
            int phase = 0; // 0 the box's 3D, 1 the effect's model attached and in the world
        };

        constexpr std::uint32_t TERRAIN_GROUP = 0x2345;

        /**
         * A terrain effect of the probe's own (the engine's constructor, as Papyrus PlayTerrainEffect makes one) set up with
         * the toolbox's model on a toolbox the probe placed: SetupTerrainEffect answers true, and the engine's queued tasks
         * then attach the model under the cell (QueueNodeAttach) and add its body to the target cell's world (QueueHavokAdd),
         * read through the scene graph and the tested Havok calls. a_physGroup isn't the body's group: the attach (VR
         * 0x7291A0, AE 2212178) queues the add with group 0 (the world picks one) and gives a_physGroup only to the
         * PhysicsWorldHandler it installs on the model's particle colliders, which the toolbox has none of. A second call
         * answers true and changes nothing (physGroup and the body's group stay). Releasing the effect queues the removal.
         */
        Step terrainStep(Context& ctx, TerrainRun& a_run)
        {
            const auto finish = [&](Step a_answer) {
                a_run.effect = nullptr;
                removeOwn(ctx, a_run.box);
                return a_answer;
            };
            if (ctx.step() == 0) {
                auto* base = RE::TESForm::GetFormByID<RE::TESObjectCONT>(TOOLBOX);
                if (!base) {
                    return Step::fail("there is no toolbox");
                }
                const char* path = static_cast<const RE::TESModel*>(base)->GetModel();
                a_run.model = path ? path : "";
                a_run.box = placeAhead(ctx, *base, 250.0f);
                return a_run.box && !a_run.model.empty() ? Step::next() : finish(Step::fail("the toolbox wasn't placed, or its base has no model"));
            }
            const auto box = a_run.box ? a_run.box.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!box) {
                return finish(Step::fail("the toolbox is gone"));
            }
            if (a_run.phase == 0) {
                if (!box->Get3D()) {
                    return ++a_run.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("the toolbox got no 3D"));
                }
                auto* effect = makeTerrainEffect();
                if (!effect) {
                    return finish(Step::fail("no memory for a BSTerrainEffect"));
                }
                a_run.effect.reset(effect);
                ctx.note("effect class", className(effect));
                const auto handle = box->GetHandle();
                const bool set = effect->SetupTerrainEffect(a_run.model.c_str(), handle, TERRAIN_GROUP);
                ctx.note("setup",
                    std::format("'{}' -> {}, model {}, target {}, group {:X}", a_run.model, set, className(effect->model.get()), effect->target == handle, effect->physGroup));
                if (!set || !effect->model || effect->target != handle) {
                    return finish(Step::fail("SetupTerrainEffect didn't set the effect up on the target with the model"));
                }
                a_run.phase = 1;
                a_run.waited = 0;
                return Step::next();
            }
            auto* effect = a_run.effect.get();
            auto* model = effect->model.get();
            auto* world = cellWorld(*box);
            const auto body = bodyOf(model, world);
            if (!model->parent || !body.inWorld) {
                return ++a_run.waited < 600 ? Step::next()
                                            : finish(Step::fail(std::format("the effect's model wasn't attached ({}) or its body added ({}) by the engine's queued tasks",
                                                  model->parent != nullptr,
                                                  bodyText(body))));
            }
            const bool again = effect->SetupTerrainEffect(a_run.model.c_str(), box->GetHandle(), TERRAIN_GROUP + 1);
            const auto later = bodyOf(model, world);
            ctx.note("in the world",
                std::format("after {} frames: parent {}, {}; the second call {} keeps group {:X}",
                    a_run.waited,
                    className(model->parent),
                    bodyText(body),
                    again,
                    effect->physGroup));
            if (effect->physWorld.get() != world) {
                return finish(Step::fail("SetupTerrainEffect didn't keep the target cell's world"));
            }
            if (!again || effect->physGroup != TERRAIN_GROUP || !later.inWorld || later.id != body.id || later.group != body.group) {
                return finish(Step::fail("a second SetupTerrainEffect changed the set-up effect, or didn't answer true"));
            }
            return finish(Step::pass());
        }

        // ------------------------------------------------------------------------------------------- R13/actors-queue-addons

        struct AddonsSeen
        {
            std::atomic<bool> armed{ false };
            std::atomic<bool> done{ false };
            std::mutex lock;
            std::string engine; // the engine's call the probe answered
            std::string verdict; // empty when the binding's own call held
        };

        AddonsSeen& addonsSeen()
        {
            static AddonsSeen seen;
            return seen;
        }

        thread_local bool t_inOwnQueue = false;
        thread_local std::vector<std::uint64_t> t_requested;
        // of the last request: its collection's priority and its load level
        thread_local std::uint8_t t_priority = 0;
        thread_local std::uint32_t t_loadLevel = 0;

        /**
         * The priority a queued task was made with: the top byte of its key.
         */
        std::uint8_t priorityOf(const std::uint64_t a_task)
        {
            return at<std::uint8_t>(reinterpret_cast<void*>(a_task), 0xF);
        }

        /**
         * The models QueueAddons requests for a_model: each addon index's node by the engine's own lookup, unless the
         * node's flags byte 0xC2 has bit 1 (VR 0x167531, NG alike), and then its TESModel (+0x68).
         */
        std::vector<std::uint64_t> expectedAddonModels(const RE::TESModel& a_model)
        {
            std::vector<std::uint64_t> models;
            for (std::int8_t i = 0; i < a_model.numAddons; ++i) {
                auto* node = addonNode(a_model.addons[i]);
                if (node && (at<std::uint8_t>(node, 0xC2) & 2) == 0) {
                    models.push_back(reinterpret_cast<std::uint64_t>(node) + 0x68);
                }
            }
            return models;
        }

        /**
         * The engine's first QueueAddons call with addons after the probe armed it: within the call, on its thread,
         * the binding's own call with the same model and parent must make one TESQueuedHandles::AddRequest per eligible
         * addon, of that addon's model, with the load level it was given and at the parent's priority. A load level that
         * equals that priority would show nothing: the call waits for another then.
         */
        void answerQueueAddons(const re::WatchCall& a_call)
        {
            auto& seen = addonsSeen();
            if (t_inOwnQueue || !seen.armed.load() || seen.done.load()) {
                return;
            }
            auto* model = reinterpret_cast<RE::TESModel*>(a_call.args[0]);
            if (!model || model->numAddons <= 0 || !model->addons) {
                return;
            }
            auto* parent = reinterpret_cast<RE::QueuedFile*>(a_call.args[1]);
            const auto loadLevel = static_cast<std::uint32_t>(a_call.args[2]);
            const auto priority = priorityOf(a_call.args[1]);
            bool expected = true;
            if (loadLevel == priority || !seen.armed.compare_exchange_strong(expected, false)) {
                return;
            }
            const auto models = expectedAddonModels(*model);
            t_requested.clear();
            t_inOwnQueue = true;
            model->QueueAddons(parent, loadLevel);
            t_inOwnQueue = false;
            std::string verdict;
            if (t_requested.size() != models.size() || !std::ranges::is_permutation(t_requested, models)) {
                verdict = std::format("the binding's call requested {} models, the addons' eligible models are {}", t_requested.size(), models.size());
            } else if (!models.empty() && (t_loadLevel != loadLevel || t_priority != priority)) {
                verdict = std::format("load level {} and a parent of priority {} gave a request of load level {} and priority {}", loadLevel, priority, t_loadLevel, t_priority);
            }
            const std::lock_guard guard{ seen.lock };
            seen.engine = std::format("'{}' with {} addons ({} eligible), parent {} of priority {}, load level {}",
                model->model.c_str(),
                model->numAddons,
                models.size(),
                className(parent),
                priority,
                loadLevel);
            seen.verdict = verdict;
            seen.done = true;
        }

        struct QueueRun
        {
            RE::ObjectRefHandle placed;
            std::uint32_t waited = 0;
        };

        /**
         * A base whose model has addon nodes the engine finds: a light fixture or such, placed by the probe so a load of
         * its model queues them.
         */
        RE::TESObjectSTAT* staticWithAddons()
        {
            for (auto* stat : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectSTAT>()) {
                const RE::TESModel* model = stat;
                if (stat && model->numAddons > 0 && model->addons && !expectedAddonModels(*model).empty()) {
                    return stat;
                }
            }
            return nullptr;
        }

        /**
         * TESModel::QueueAddons watched as the engine calls it while models load (the probe places a static with addons
         * to make one); in the first such call, on the engine's thread with its parent QueuedFile alive, the binding is
         * called again with the same arguments, and the watched AddRequest shows it requests each eligible addon's model.
         */
        Step queueAddonsStep(Context& ctx, QueueRun& a_run)
        {
            auto& seen = addonsSeen();
            if (ctx.step() == 0) {
                auto& queue = re::installWatch(queueAddonsSpec());
                auto& request = re::installWatch(addRequestSpec());
                if (!queue.written() || !request.written()) {
                    return Step::fail("no hook: " + (queue.written() ? request.failure() : queue.failure()));
                }
                request.setAfter([](const re::WatchCall& a_call) {
                    if (t_inOwnQueue) {
                        t_requested.push_back(a_call.args[1]);
                        t_priority = priorityOf(a_call.args[0]);
                        t_loadLevel = reinterpret_cast<const RE::BSModelDB::DBTraits::ArgsType*>(a_call.args[2])->loadLevel;
                    }
                });
                queue.setAfter(answerQueueAddons);
                {
                    const std::lock_guard guard{ seen.lock };
                    seen.engine.clear();
                    seen.verdict.clear();
                }
                seen.done = false;
                seen.armed = true;
                auto* base = staticWithAddons();
                if (!base) {
                    seen.armed = false;
                    return Step::fail("no static whose model has addon nodes");
                }
                ctx.note("placed", formText(base));
                a_run.placed = placeAhead(ctx, *base, 300.0f);
                return Step::next();
            }
            if (!seen.done.load()) {
                if (++a_run.waited < 1200) {
                    return Step::next();
                }
                seen.armed = false;
                removeOwn(ctx, a_run.placed);
                return Step::skip("the engine queued no model with addons in 1200 frames");
            }
            removeOwn(ctx, a_run.placed);
            const std::lock_guard guard{ seen.lock };
            ctx.note("engine call", seen.engine);
            return seen.verdict.empty() ? Step::pass() : Step::fail(seen.verdict);
        }

        // ------------------------------------------------------------------------------------------- R13/actors-looks-bones

        std::vector<std::string> regionNames(RE::Scaleform::GFx::Value& a_regions)
        {
            std::vector<std::string> names;
            for (std::uint32_t i = 0; a_regions.IsArray() && i < a_regions.GetArraySize(); ++i) {
                RE::Scaleform::GFx::Value element;
                RE::Scaleform::GFx::Value name;
                if (a_regions.GetElement(i, &element) && element.IsObject() && element.GetMember("name", &name) && name.IsString()) {
                    names.emplace_back(name.GetString());
                } else {
                    names.emplace_back();
                }
            }
            return names;
        }

        /**
         * The names in each array FacialBoneRegions holds; an element that isn't an array gives an empty list and clears
         * a_nested.
         */
        std::vector<std::vector<std::string>> regionLists(RE::Scaleform::GFx::Value& a_regions, bool& a_nested)
        {
            std::vector<std::vector<std::string>> lists;
            a_nested = true;
            for (std::uint32_t i = 0; a_regions.IsArray() && i < a_regions.GetArraySize(); ++i) {
                RE::Scaleform::GFx::Value element;
                if (a_regions.GetElement(i, &element) && element.IsArray()) {
                    lists.push_back(regionNames(element));
                } else {
                    lists.emplace_back();
                    a_nested = false;
                }
            }
            return lists;
        }

        /**
         * The game's two character editors (BGSChargenUtils::GetCurrent picks one of them by index), null ones left out.
         */
        std::vector<RE::BGSChargenUtils*> chargenEditors()
        {
            static const REL::Relocation<RE::BGSChargenUtils**> editors{ REL::RelocationID(933771, 2696603, 933771, 4803944) };
            std::vector<RE::BGSChargenUtils*> list;
            for (std::size_t i = 0; i < 2; ++i) {
                if (auto* editor = editors.get()[i]) {
                    list.push_back(editor);
                }
            }
            return list;
        }

        /**
         * With the LooksMenu open on the player: its movie's FacialBoneRegions, emptied by the probe (the tested
         * SetArraySize), is rebuilt by InitializeBoneRegions as one array per character editor the game has (VR 0xB64060,
         * AE 2223356: RemoveElements, then for each non-null editor a new array PushBack'd), each with one named object per
         * facial bone region of that editor's race (the engine's own count, GetFacialBoneRegionCount): the same lists the
         * engine's own call left.
         */
        Step checkBoneRegions(Context& ctx)
        {
            const auto menu = RE::UI::GetSingleton()->GetMenu<RE::LooksMenu>();
            auto* utils = RE::BGSChargenUtils::GetCurrent();
            if (!menu || !utils) {
                return Step::fail("no LooksMenu or editor");
            }
            RE::Scaleform::GFx::Value regions;
            if (!menu->menuObj.GetMember("FacialBoneRegions", &regions) || !regions.IsArray()) {
                return Step::fail("the menu's movie has no FacialBoneRegions array");
            }
            bool engineNested = false;
            const auto engineLists = regionLists(regions, engineNested);
            regions.SetArraySize(0);
            const auto emptied = regions.GetArraySize();
            menu->InitializeBoneRegions();
            RE::Scaleform::GFx::Value rebuilt;
            menu->menuObj.GetMember("FacialBoneRegions", &rebuilt);
            bool nested = false;
            const auto lists = regionLists(rebuilt, nested);
            const auto editors = chargenEditors();
            std::string text;
            bool counted = lists.size() == editors.size();
            bool named = true;
            for (std::size_t i = 0; i < lists.size(); ++i) {
                const auto count = i < editors.size() ? facialBoneRegionCount(editors[i]) : 0;
                counted = counted && count != 0 && lists[i].size() == count;
                named = named && std::ranges::none_of(lists[i], [](const std::string& a_name) {
                    return a_name.empty();
                });
                text += std::format(" [{} of the race's {}: {}{}]",
                    lists[i].size(),
                    count,
                    lists[i].empty() ? std::string("none") : lists[i].front(),
                    lists[i].size() > 1 ? " ... " + lists[i].back() : std::string());
            }
            ctx.note("regions",
                std::format("the engine's {} lists (arrays {}), emptied {}, rebuilt {} (arrays {}) for {} editors (the current one's count {}):{}",
                    engineLists.size(),
                    engineNested,
                    emptied,
                    lists.size(),
                    nested,
                    editors.size(),
                    facialBoneRegionCount(utils),
                    text));
            if (emptied != 0) {
                return Step::fail("SetArraySize(0) didn't empty the array (set up)");
            }
            if (!nested || !counted) {
                return Step::fail("InitializeBoneRegions didn't put, per editor, an array of one object per facial bone region in FacialBoneRegions");
            }
            if (!named) {
                return Step::fail("a rebuilt region has no name");
            }
            if (engineNested && engineLists.size() == lists.size() && engineLists != lists) {
                return Step::fail("the rebuilt regions aren't the ones the engine's own call made");
            }
            return Step::pass();
        }

        // ------------------------------------------------------------------------------------------- R13/actors-facegen

        std::string textureText(RE::NiTexture* a_texture, bool& a_loaded)
        {
            if (!a_texture) {
                a_loaded = false;
                return "null";
            }
            const bool slices = pollLoadSlices(a_texture);
            D3D11_TEXTURE2D_DESC desc{};
            auto* renderer = a_texture->rendererTexture;
            if (renderer && renderer->texture) {
                reinterpret_cast<ID3D11Texture2D*>(renderer->texture)->GetDesc(&desc);
            }
            a_loaded = a_loaded && slices && desc.Width > 0 && desc.ArraySize > 0;
            return std::format("{} {}x{}x{} loaded {}", className(a_texture), desc.Width, desc.Height, desc.ArraySize, slices);
        }

        struct FaceSetup
        {
            RE::BSFaceGenUtils::FaceGenData* data = nullptr;
            RE::TESNPC* npc = nullptr;
            RE::BGSCharacterTint::Entries tints{};
        };

        /**
         * The editor's FaceGenData (customizationData) and a copy of the player's tints (tested CopyFrom), the ones the
         * engine's callers pass (VR 0x6681AA, 0x677C54); empty when the LooksMenu doesn't edit the player.
         */
        std::optional<std::string> faceSetup(FaceSetup& a_setup)
        {
            auto* utils = RE::BGSChargenUtils::GetCurrent();
            auto& me = player();
            a_setup.data = utils ? utils->customizationData.get() : nullptr;
            a_setup.npc = me.GetNPC();
            if (!a_setup.data || !a_setup.npc || utils->targetActor != &me || !me.tintingData) {
                return "no editor of the player with face customization data, or the player has no tints";
            }
            a_setup.tints.CopyFrom(*me.tintingData);
            return std::nullopt;
        }

        /**
         * With the LooksMenu open on the player: StartFaceCustomizationGenerationForNPC on the editor's FaceGenData, called
         * as GenerateFaceCustomizationForNPC calls it (the NPC, the tints, the data, a 0x1400-byte scratch buffer, 0,
         * false), answers true, takes the data's stamp up by one (VR 0x677DCF) and leaves four textures of the
         * BSTextureArray class in the data; the data's reference count is as before.
         */
        Step checkFaceStart(Context& ctx)
        {
            FaceSetup setup;
            if (const auto wrong = faceSetup(setup)) {
                return Step::fail(*wrong);
            }
            auto* data = setup.data;
            alignas(16) static std::array<std::byte, 0x1400> scratch{};
            const auto refs = at<std::uint32_t>(data, 0);
            const auto s0 = data->stamp;
            const bool started = RE::BSFaceGenUtils::StartFaceCustomizationGenerationForNPC(*setup.npc, setup.tints.entriesA, *data, scratch.data(), 0, false);
            const auto s1 = data->stamp;
            bool textured = true;
            std::string classes;
            for (const auto& texture : data->textures) {
                const auto name = className(texture.get());
                classes += " " + name;
                textured = textured && texture && name.contains("StaticTexture");
            }
            const auto refsAfter = at<std::uint32_t>(data, 0);
            ctx.note("calls",
                std::format("{} tints: Start {} (stamp {} -> {}), textures{}; references {} -> {}", setup.tints.entriesA.size(), started, s0, s1, classes, refs, refsAfter));
            setup.tints.Clear();
            if (!started || s1 != s0 + 1 || !textured) {
                return Step::fail("StartFaceCustomizationGenerationForNPC didn't start the data's textures");
            }
            return refsAfter == refs ? Step::pass() : Step::fail("the call left another reference count on the data");
        }

        /**
         * With the LooksMenu open on the player: GenerateFaceCustomizationForNPC on the editor's FaceGenData answers true,
         * its own start takes the stamp up once, and it returns with the four textures loaded (the engine's
         * PollLoadSlices, D3D11's description); with no data it answers true and leaves the editor's data alone. It waits
         * for the loads in a Sleep loop without a timeout (VR 0x677CC5), as the engine's synchronous path does.
         */
        Step checkFaceGenerate(Context& ctx)
        {
            FaceSetup setup;
            if (const auto wrong = faceSetup(setup)) {
                return Step::fail(*wrong);
            }
            auto* data = setup.data;
            const auto refs = at<std::uint32_t>(data, 0);
            const auto s0 = data->stamp;
            const bool generated = RE::BSFaceGenUtils::GenerateFaceCustomizationForNPC(*setup.npc, setup.tints.entriesA, data, false);
            const auto s1 = data->stamp;
            bool loaded = true;
            std::string textures;
            for (auto& texture : data->textures) {
                textures += " " + textureText(texture.get(), loaded);
            }
            const bool ownData = RE::BSFaceGenUtils::GenerateFaceCustomizationForNPC(*setup.npc, setup.tints.entriesA, nullptr, false);
            const auto s2 = data->stamp;
            const auto refsAfter = at<std::uint32_t>(data, 0);
            ctx.note("calls",
                std::format("{} tints: Generate {} (stamp {} -> {}), Generate without data {} (stamp {}); references {} -> {}",
                    setup.tints.entriesA.size(),
                    generated,
                    s0,
                    s1,
                    ownData,
                    s2,
                    refs,
                    refsAfter));
            ctx.note("textures", textures);
            setup.tints.Clear();
            if (!generated || s1 != s0 + 1 || !loaded) {
                return Step::fail("GenerateFaceCustomizationForNPC didn't build the data's textures (loaded, by D3D11)");
            }
            if (!ownData || s2 != s1) {
                return Step::fail("GenerateFaceCustomizationForNPC without data failed, or used the editor's");
            }
            return refsAfter == refs ? Step::pass() : Step::fail("the calls left another reference count on the data");
        }

        std::optional<std::string> openLooksMenu(Context&)
        {
            RE::Console::ExecuteCommand("slm player");
            return std::nullopt;
        }
    }

    REBENCH_PROBE("R13", "actors-material-swap-fn", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BGSModelMaterialSwap::SwapMaterials with a swap, with a component's swap form and with neither, on clones of a "
                           "world shape, against the tested Apply's material (IsCopy)",
        },
        materialSwapStep);

    REBENCH_PROBE("R13", "actors-decal", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 3,
            .description = "BGSDecalManager::AddDecal: world decals of the probe's own against the engine's InitializeNonSkinnedDecal "
                           "(watched) and the group's IDs; the force flag past the decal distance",
        },
        decalStep);

    REBENCH_PROBE("R13", "actors-debris-havok", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 800,
            .description = "BSTempEffectDebris::InitHavok as EjectShellCasing's casing calls it (watched), then on that casing: back in "
                           "the world after RemoveObjects, the shooter's collision group",
        },
        [](Context& ctx) {
            return debrisStep(ctx, ctx.state<DebrisRun>());
        });

    REBENCH_PROBE("R13", "actors-terrain-effect", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1600,
            .description = "BSTerrainEffect::SetupTerrainEffect on an effect of the probe's own on its toolbox: the model attached and "
                           "its body in the cell's world, the group given kept; a second call changes nothing",
        },
        [](Context& ctx) {
            return terrainStep(ctx, ctx.state<TerrainRun>());
        });

    REBENCH_PROBE("R13", "actors-queue-addons", Safety::Mutating,
        {
            .kind = Kind::Hook,
            .needs = { "world" },
            .frameBudget = 1300,
            .description = "TESModel::QueueAddons as the engine calls it while models load; called again inside it, it requests each "
                           "eligible addon node's model, with its load level and at the parent's priority (AddRequest watched)",
        },
        [](Context& ctx) {
            return queueAddonsStep(ctx, ctx.state<QueueRun>());
        });

    REBENCH_PROBE("R13", "actors-looks-bones", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "LooksMenu on the player (slm player): InitializeBoneRegions rebuilds the movie's FacialBoneRegions, per "
                           "character editor an array of one named object per region of its race",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, { .menu = "LooksMenu", .open = openLooksMenu, .check = checkBoneRegions });
        });

    REBENCH_PROBE("R13", "actors-facegen-start", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "LooksMenu on the player (slm player): StartFaceCustomizationGenerationForNPC on the editor's FaceGenData "
                           "as GenerateFaceCustomizationForNPC calls it",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, { .menu = "LooksMenu", .open = openLooksMenu, .check = checkFaceStart });
        });

    // Crashy: the build waits for its texture loads in a Sleep loop with no timeout on the game thread
    REBENCH_PROBE("R13", "actors-facegen-generate", Safety::Crashy,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = re::MENU_SCENE_FRAMES + 10,
            .description = "LooksMenu on the player (slm player): GenerateFaceCustomizationForNPC on the editor's FaceGenData and "
                           "without data, the textures loaded (PollLoadSlices, D3D11)",
        },
        [](Context& ctx) {
            return re::runMenuScene(ctx, { .menu = "LooksMenu", .open = openLooksMenu, .check = checkFaceGenerate });
        });
}

namespace re_bench::probe::r13_actors_refs
{
    namespace
    {
        using d_common::className;

        // a toolbox (its lid has a controller manager with 'Open' and two more sequences), the 10mm pistol
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr RE::TESFormID PISTOL = 0x4822;
        constexpr std::uint32_t PLACING_FRAMES = 900;
        constexpr std::size_t MAX_OBJECTS = 60000;
        // NiAVObject::flags bit DropAddOn3DReplacement asks for (flags +0x108 >> 14 on all four exes)
        constexpr std::uint64_t ADDON_FLAG = 1ull << 14;
        // CL's layouts, read by offset: NiControllerSequence::InterpArrayItem (0x20 on all four exes: ClearTargets,
        // RemoveSequence, PopulatePoseSequence), NiControllerManager::tempBlendSeqs (data +0xB0, size +0xBC:
        // CreateTempBlendSequence), BSAttachRefController's parent reference +0x90 and node +0x98 (SetParent, its constructor)
        constexpr std::size_t ITEM_SIZE = sizeof(RE::NiControllerSequence::InterpArrayItem);
        constexpr std::size_t TEMP_DATA = offsetof(RE::NiControllerManager, tempBlendSeqs) + offsetof(RE::NiControllerManager::TempBlendSequences, data);
        constexpr std::size_t TEMP_SIZE = offsetof(RE::NiControllerManager, tempBlendSeqs) + offsetof(RE::NiControllerManager::TempBlendSequences, size);
        constexpr std::size_t ATTACH_PARENT_REF = offsetof(RE::BSAttachRefController, parentRef);
        constexpr std::size_t ATTACH_PARENT_NODE = offsetof(RE::BSAttachRefController, parentNode);

        template <class T>
        T& at(const void* a_base, const std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(const_cast<std::byte*>(static_cast<const std::byte*>(a_base)) + a_offset);
        }

        std::string formText(const RE::TESForm* a_form)
        {
            return a_form ? std::format("{:08X}", a_form->GetFormID()) : "null";
        }

        /**
         * Calls a_visit on a_root and everything under it, breadth first, at most MAX_OBJECTS objects.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < MAX_OBJECTS; ++i) {
                auto* object = queue[i];
                if (!object) {
                    continue;
                }
                a_visit(*object);
                if (auto* node = object->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        if (child) {
                            queue.push_back(child.get());
                        }
                    }
                }
            }
        }

        bool contains(RE::NiAVObject* a_root, const RE::NiAVObject* a_object)
        {
            bool found = false;
            walk(a_root, [&](RE::NiAVObject& a_each) {
                found = found || &a_each == a_object;
            });
            return found;
        }

        // ------------------------------------------------------------------------------------------- placing

        struct Placed
        {
            std::array<RE::NiPointer<RE::TESObjectREFR>, 3> refs;
            std::uint32_t waited = 0;
        };

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const RE::TESFormID a_base, const float a_side)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(a_base);
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!base || !player) {
                return nullptr;
            }
            const float heading = player->data.angle.z;
            auto position = player->data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = f4cf::game::placeInWorld(*base, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        /**
         * Places a_bases (a toolbox or pistols) on step 0, waits up to PLACING_FRAMES for all of them to have extra data
         * and 3D, then runs a_check once. Every exit removes them, the last placed first (the attached children before
         * their parent).
         */
        template <class F>
        Step withPlaced(Context& ctx, const std::vector<RE::TESFormID>& a_bases, F&& a_check)
        {
            auto& placed = ctx.state<Placed>();
            const auto finish = [&](Step a_answer) {
                for (auto it = placed.refs.rbegin(); it != placed.refs.rend(); ++it) {
                    if (const auto reference = *it) {
                        ctx.destroyRef(reference->GetFormID(), [&] {
                            f4cf::game::deleteReference(*reference);
                        });
                    }
                    *it = nullptr;
                }
                return a_answer;
            };
            if (ctx.step() == 0) {
                for (std::size_t i = 0; i < a_bases.size() && i < placed.refs.size(); ++i) {
                    placed.refs[i] = place(ctx, a_bases[i], -80.0f + 80.0f * static_cast<float>(i));
                    if (!placed.refs[i]) {
                        return finish(Step::fail("a reference wasn't placed"));
                    }
                }
                return Step::next();
            }
            bool ready = true;
            for (std::size_t i = 0; i < a_bases.size(); ++i) {
                ready = ready && placed.refs[i]->extraList && placed.refs[i]->Get3D();
            }
            if (!ready) {
                return ++placed.waited < PLACING_FRAMES ? Step::next() : finish(Step::fail("the placed references got no extra data or 3D"));
            }
            const std::optional<std::string> error = a_check(placed.refs);
            return finish(error ? Step::fail(*error) : Step::pass("as expected"));
        }

        // ------------------------------------------------------------------------------------------- attach refs

        const RE::NiRTTI* attachControllerRTTI()
        {
            static REL::Relocation<const RE::NiRTTI*> rtti{ RE::BSAttachRefController::Ni_RTTI };
            return rtti.get();
        }

        /**
         * How a_child's 3D hangs on a_node after an attach: the engine's BSAttachRefController on it (bUseAttachRefController
         * on: its parent node and reference, its target the child's 3D), else the 3D itself under a_node (the setting
         * off: AttachRef3DToParent3D). Empty when it is attached, else why not.
         */
        std::optional<std::string> attachedVia(Context& ctx, const char* a_what, RE::TESObjectREFR& a_child, RE::TESObjectREFR& a_parent, RE::NiNode* a_node,
            const std::optional<bool> a_useController, RE::NiTimeController*& a_controller)
        {
            auto* child3D = a_child.Get3D();
            a_controller = child3D ? child3D->GetController(attachControllerRTTI()) : nullptr;
            if (a_controller) {
                const auto* node = at<RE::NiAVObject*>(a_controller, ATTACH_PARENT_NODE);
                const auto* reference = at<RE::TESObjectREFR*>(a_controller, ATTACH_PARENT_REF);
                const auto* target = a_controller->target;
                ctx.note(a_what,
                    std::format("{} on the child's 3D: node {} (REF_ATTACH_NODE {}), reference {} (parent {}), target the child's 3D {}",
                        className(a_controller),
                        static_cast<const void*>(node),
                        static_cast<const void*>(a_node),
                        formText(reference),
                        formText(&a_parent),
                        target == child3D));
                if (a_useController == false) {
                    return std::string(a_what) + ": a BSAttachRefController though bUseAttachRefController is off";
                }
                if (className(a_controller) != "BSAttachRefController" || node != a_node || reference != &a_parent || target != child3D) {
                    return std::string(a_what) + ": the controller doesn't hold the parent's REF_ATTACH_NODE, the parent and the child's 3D";
                }
                return std::nullopt;
            }
            const bool under = child3D && contains(a_node, child3D);
            ctx.note(a_what, std::format("no BSAttachRefController; the child's 3D under REF_ATTACH_NODE {}", under));
            if (a_useController == true) {
                return std::string(a_what) + ": no BSAttachRefController on the child's 3D though bUseAttachRefController is on";
            }
            return under ? std::nullopt : std::optional<std::string>(std::string(a_what) + ": the child's 3D isn't under the parent's REF_ATTACH_NODE");
        }

        /**
         * A toolbox (parent) with a REF_ATTACH_NODE of the probe's own under its 3D and two pistols linked to it by the
         * tested SetAttachRef / AddAttachRefChild: the first pistol's AttachToParentRef3D, then the toolbox's
         * AttachAllChildRef3D, attach each to that node (the engine's attach controller, or the 3D itself with
         * bUseAttachRefController off); the first pistol keeps its one controller.
         */
        std::optional<std::string> checkAttach(Context& ctx, std::array<RE::NiPointer<RE::TESObjectREFR>, 3>& a_refs)
        {
            auto& parent = *a_refs[0];
            auto& first = *a_refs[1];
            auto& second = *a_refs[2];
            auto* parentNode = parent.Get3D()->IsNode();
            if (!parentNode) {
                return "the toolbox's 3D isn't a node";
            }
            // the parent's attach node: the model's own, else one of the probe's own
            const RE::BSFixedString attachName{ "REF_ATTACH_NODE" };
            auto* found = parent.Get3D()->GetObjectByName(attachName);
            RE::NiPointer<RE::NiNode> own;
            RE::NiNode* node = found ? found->IsNode() : nullptr;
            if (!node) {
                own.reset(RE::NiNode::Create(0));
                if (!own) {
                    return "NiNode::Create made nothing";
                }
                own->SetName(attachName);
                parentNode->AttachChild(own.get(), true);
                node = own.get();
            }
            ctx.note("REF_ATTACH_NODE", own ? "the probe's own, under the toolbox's root" : "the toolbox model's own");
            if (parent.Get3D()->GetObjectByName(attachName) != node) {
                return "the toolbox's 3D doesn't give the attach node by its name";
            }
            const auto* setting = RE::GetINISetting("bUseAttachRefController:Animation");
            const std::optional<bool> useController =
                setting && setting->GetType() == RE::Setting::SETTING_TYPE::kBinary ? std::optional<bool>(setting->GetBinary()) : std::nullopt;
            ctx.note("bUseAttachRefController:Animation", useController ? (*useController ? "on" : "off") : "not found: either path is accepted");

            if (first.Get3D()->GetController(attachControllerRTTI()) || second.Get3D()->GetController(attachControllerRTTI())) {
                return "a pistol's 3D has an attach controller before the attach (set up)";
            }
            const auto parentHandle = parent.GetHandle();
            first.extraList->SetAttachRef(parentHandle);
            parent.extraList->AddAttachRefChild(first.GetHandle());
            RE::NiPointer<RE::TESObjectREFR> linked;
            first.extraList->GetAttachRef(linked);
            if (linked.get() != &parent) {
                return "the tested SetAttachRef didn't link the pistol to the toolbox (set up)";
            }

            // AttachToParentRef3D on the first pistol
            first.AttachToParentRef3D();
            RE::NiTimeController* firstController = nullptr;
            if (auto why = attachedVia(ctx, "AttachToParentRef3D", first, parent, node, useController, firstController)) {
                return why;
            }

            // AttachAllChildRef3D on the toolbox, with the second pistol linked too
            second.extraList->SetAttachRef(parentHandle);
            parent.extraList->AddAttachRefChild(second.GetHandle());
            std::uint32_t children = 0;
            if (auto* list = parent.extraList->GetAttachRefChildren()) {
                for ([[maybe_unused]] const auto& child : *list) {
                    ++children;
                }
            }
            if (children != 2) {
                return std::format("the toolbox's ExtraAttachRefChildren lists {} children, not 2 (set up)", children);
            }
            parent.AttachAllChildRef3D();
            RE::NiTimeController* secondController = nullptr;
            if (auto why = attachedVia(ctx, "AttachAllChildRef3D", second, parent, node, useController, secondController)) {
                return why;
            }
            auto* firstAgain = first.Get3D()->GetController(attachControllerRTTI());
            ctx.note("the first pistol after AttachAllChildRef3D", std::format("its controller kept {}", firstAgain == firstController));
            if (firstAgain != firstController) {
                return "AttachAllChildRef3D replaced the controller of a child already attached to the node";
            }
            // the links go before the references: the children first, then the parent's list
            first.extraList->SetAttachRef(RE::ObjectRefHandle{});
            second.extraList->SetAttachRef(RE::ObjectRefHandle{});
            return std::nullopt;
        }

        // ------------------------------------------------------------------------------------------- DropAddOn3DReplacement

        /**
         * A fade node of the probe's own handed to a placed pistol: without the add-on flag nothing changes; with it
         * (flags bit 14) the node becomes the pistol's 3D (the tested Get3D, and FindReferenceFor3D reads its user
         * data), is attached to the cell's 3D, and its local transform takes its world one.
         */
        std::optional<std::string> checkDropAddOn(Context& ctx, std::array<RE::NiPointer<RE::TESObjectREFR>, 3>& a_refs)
        {
            auto& pistol = *a_refs[0];
            auto* old3D = pistol.Get3D();
            RE::NiPointer<RE::BSFadeNode> node{ RE::BSFadeNode::Create() };
            if (!node) {
                return "BSFadeNode::Create made nothing";
            }
            node->world = old3D->world;
            node->world.translate.z += 50.0f;
            const auto where = node->world.translate;

            node->flags.flags &= ~ADDON_FLAG;
            pistol.DropAddOn3DReplacement(node.get());
            const bool unchanged = pistol.Get3D() == old3D && !node->parent && node->userData == 0;
            ctx.note("without the add-on flag", std::format("the pistol's 3D kept {}, the node has no parent {}", pistol.Get3D() == old3D, !node->parent));
            if (!unchanged) {
                return "DropAddOn3DReplacement acted on a node without the add-on flag";
            }

            node->flags.flags |= ADDON_FLAG;
            pistol.DropAddOn3DReplacement(node.get());
            auto* now3D = pistol.Get3D();
            auto* owner = RE::TESObjectREFR::FindReferenceFor3D(node.get());
            const auto* cellNode = node->parent;
            const bool local =
                common::fEqual(node->local.translate.x, where.x) && common::fEqual(node->local.translate.y, where.y) && common::fEqual(node->local.translate.z, where.z);
            ctx.note("with the add-on flag",
                std::format("the pistol's 3D the node {}, FindReferenceFor3D {} (the pistol {}), parent {} '{}', local translate ({}, {}, {}) for the world ({}, {}, {})",
                    now3D == node.get(),
                    formText(owner),
                    formText(&pistol),
                    className(cellNode),
                    cellNode ? cellNode->name.c_str() : "",
                    node->local.translate.x,
                    node->local.translate.y,
                    node->local.translate.z,
                    where.x,
                    where.y,
                    where.z));
            if (now3D != node.get() || owner != &pistol) {
                return "DropAddOn3DReplacement didn't make the flagged node the reference's 3D";
            }
            if (!cellNode) {
                return "DropAddOn3DReplacement didn't attach the node to the cell's 3D";
            }
            return local ? std::nullopt : std::optional<std::string>("DropAddOn3DReplacement didn't give the node its world translate as its local one");
        }

        // ------------------------------------------------------------------------------------------- controllers

        /**
         * NiControllerManager::RemoveSequence (not in CL): takes a_sequence out of the manager's arrays and name map,
         * clears its targets and owner, and hands it to a_out.
         */
        void removeSequence(RE::NiControllerManager* a_manager, RE::NiControllerSequence* a_sequence, RE::NiPointer<RE::NiControllerSequence>& a_out)
        {
            using func_t = void(RE::NiControllerManager*, RE::NiControllerSequence*, RE::NiPointer<RE::NiControllerSequence>&);
            static REL::Relocation<func_t*> func{ REL::VariantID(282774, 2271768, 0x1C8D3E0) };
            func(a_manager, a_sequence, a_out);
        }

        RE::NiControllerManager* managerOf(RE::NiAVObject* a_root)
        {
            static REL::Relocation<const RE::NiRTTI*> managerRTTI{ RE::NiControllerManager::Ni_RTTI };
            RE::NiControllerManager* found = nullptr;
            walk(a_root, [&](RE::NiAVObject& a_object) {
                if (!found) {
                    auto* controller = a_object.GetController(managerRTTI.get());
                    if (controller && className(controller) == "NiControllerManager") {
                        auto* manager = static_cast<RE::NiControllerManager*>(controller);
                        found = manager->GetSequenceCount() > 0 ? manager : nullptr;
                    }
                }
            });
            return found;
        }

        std::byte* item(RE::NiControllerSequence& a_sequence, const std::uint32_t a_index)
        {
            return reinterpret_cast<std::byte*>(a_sequence.interpArray) + a_index * ITEM_SIZE;
        }

        // the interpolator controllers a sequence's items hold (+8), by how many items hold each
        std::vector<std::pair<RE::NiObject*, std::uint32_t>> boundControllers(RE::NiControllerSequence& a_sequence)
        {
            std::vector<std::pair<RE::NiObject*, std::uint32_t>> bound;
            for (std::uint32_t i = 0; a_sequence.interpArray && i < a_sequence.arraySize; ++i) {
                if (auto* controller = at<RE::NiObject*>(item(a_sequence, i), 8)) {
                    auto it = std::ranges::find_if(bound, [&](const auto& a_entry) {
                        return a_entry.first == controller;
                    });
                    if (it == bound.end()) {
                        bound.emplace_back(controller, 1);
                    } else {
                        ++it->second;
                    }
                }
            }
            return bound;
        }

        bool inManager(RE::NiControllerManager& a_manager, const RE::NiControllerSequence* a_sequence)
        {
            for (std::uint16_t i = 0; i < a_manager.GetSequenceCount(); ++i) {
                if (a_manager.GetSequenceAt(i) == a_sequence) {
                    return true;
                }
            }
            return false;
        }

        /**
         * On a deep copy of the toolbox's 3D: a sequence the engine's RemoveSequence took out (owner and targets cleared)
         * goes back by AddSequence under a new name with its targets bound (owner, GetSequenceByName, the items'
         * controllers), and a second add of an owned sequence is refused.
         */
        std::optional<std::string> checkAddSequence(Context& ctx, RE::NiControllerManager& a_manager, RE::NiPointer<RE::NiControllerSequence>& a_sequence)
        {
            auto* sequence = a_manager.GetSequenceAt(0);
            const std::string oldName = sequence->name.c_str();
            const auto count = a_manager.GetSequenceCount();
            const auto loaded = boundControllers(*sequence).size();
            removeSequence(&a_manager, sequence, a_sequence);
            const bool removed = a_sequence.get() == sequence && !sequence->owner && a_manager.GetSequenceCount() == count - 1 && !inManager(a_manager, sequence);
            const auto afterRemove = boundControllers(*sequence).size();
            ctx.note("RemoveSequence (set up)", std::format("'{}' of {}: taken out {}, its controllers {} -> {}", oldName, count, removed, loaded, afterRemove));
            if (!removed) {
                return "the engine's RemoveSequence didn't take the sequence out (set up)";
            }

            const RE::BSFixedString newName{ "REBenchR13Sequence" };
            const bool added = a_manager.AddSequence(sequence, newName, true);
            const auto bound = boundControllers(*sequence);
            std::string classes;
            bool controllersRight = !bound.empty();
            for (const auto& [controller, uses] : bound) {
                const auto name = className(controller);
                classes += std::format(" {} x{}", name, uses);
                controllersRight = controllersRight && name.find("Controller") != std::string::npos;
            }
            const bool owned = sequence->owner == &a_manager;
            const bool byName = a_manager.GetSequenceByName(newName) == sequence;
            const bool renamed = std::string_view(sequence->name.c_str()) == "REBenchR13Sequence";
            const bool counted = a_manager.GetSequenceCount() == count && inManager(a_manager, sequence);
            const bool again = a_manager.AddSequence(sequence, sequence->name, true);
            ctx.note("AddSequence",
                std::format("true {}, owner {}, GetSequenceByName {}, renamed {}, in the array {}; targets bound:{}; a second add {} (count {})",
                    added,
                    owned,
                    byName,
                    renamed,
                    counted,
                    classes.empty() ? " none" : classes,
                    again,
                    a_manager.GetSequenceCount()));
            if (!added || !owned || !byName || !renamed || !counted) {
                return "AddSequence didn't put the sequence back under its new name with the manager as owner";
            }
            if (!controllersRight) {
                return "AddSequence(storeTargets) bound no interpolator controllers to the sequence's items";
            }
            if (again || a_manager.GetSequenceCount() != count) {
                return "AddSequence took a sequence a manager owns already";
            }
            return std::nullopt;
        }

        /**
         * ClearTargets on the re-added, activated sequence: it ends inactive, every item's controller and blend
         * interpolator is gone, its interpolator stays, and each controller lost one reference per item that held it.
         */
        std::optional<std::string> checkClearTargets(Context& ctx, RE::NiControllerSequence& a_sequence)
        {
            a_sequence.Activate(0, true, 1.0f, 0.0f, nullptr, false);
            const auto activated = a_sequence.state.get();
            const auto bound = boundControllers(a_sequence);
            std::vector<std::uint32_t> before;
            for (const auto& entry : bound) {
                before.push_back(entry.first->refCount);
            }
            std::vector<RE::NiObject*> interpolators;
            for (std::uint32_t i = 0; i < a_sequence.arraySize; ++i) {
                interpolators.push_back(at<RE::NiObject*>(item(a_sequence, i), 0));
            }
            a_sequence.ClearTargets();
            bool cleared = true;
            bool kept = true;
            for (std::uint32_t i = 0; i < a_sequence.arraySize; ++i) {
                cleared = cleared && !at<void*>(item(a_sequence, i), 8) && !at<void*>(item(a_sequence, i), 0x10);
                kept = kept && at<RE::NiObject*>(item(a_sequence, i), 0) == interpolators[i];
            }
            std::string counts;
            bool released = true;
            for (std::size_t i = 0; i < bound.size(); ++i) {
                const auto now = bound[i].first->refCount;
                counts += std::format(" {}->{} (x{})", before[i], now, bound[i].second);
                released = released && before[i] - now == bound[i].second;
            }
            ctx.note("ClearTargets",
                std::format("state {} after Activate, {} after; controllers and blend interpolators cleared {}, interpolators kept {}; references{}",
                    static_cast<int>(activated),
                    static_cast<int>(a_sequence.state.get()),
                    cleared,
                    kept,
                    counts));
            if (activated == RE::NiControllerSequence::AnimState::kInactive || bound.empty()) {
                return "the sequence wasn't active with bound targets before ClearTargets (set up)";
            }
            if (a_sequence.state.get() != RE::NiControllerSequence::AnimState::kInactive) {
                return "ClearTargets left the sequence animating";
            }
            if (!cleared || !kept) {
                return "ClearTargets didn't clear the items' controllers and blend interpolators, or dropped their interpolators";
            }
            return released ? std::nullopt : std::optional<std::string>("ClearTargets didn't release one controller reference per item");
        }

        /**
         * CreateTempBlendSequence from a sequence with bound targets: a new NiControllerSequence (RTTI) of the source's
         * size, owned by the manager, in its sequence array and appended to tempBlendSeqs; asked again while it is
         * inactive, the same one comes back and the list doesn't grow.
         */
        std::optional<std::string> checkTempBlend(Context& ctx, RE::NiControllerManager& a_manager, RE::NiControllerSequence* a_partner)
        {
            RE::NiControllerSequence* source = nullptr;
            for (std::uint16_t i = 0; i < a_manager.GetSequenceCount() && !source; ++i) {
                auto* each = a_manager.GetSequenceAt(i);
                source = each && each != a_partner && !boundControllers(*each).empty() ? each : nullptr;
            }
            // the copy's other sequences may have no targets bound: the re-added one has (AddSequence's storeTargets)
            source = source ? source : a_partner;
            if (!source || boundControllers(*source).empty()) {
                return "no sequence with bound targets (set up)";
            }
            auto& size = at<std::uint32_t>(&a_manager, TEMP_SIZE);
            const auto sizeBefore = size;
            bool inactiveBefore = false;
            for (std::uint32_t i = 0; i < sizeBefore; ++i) {
                const auto* each = at<RE::NiControllerSequence**>(&a_manager, TEMP_DATA)[i];
                inactiveBefore = inactiveBefore || (each && each->state.get() == RE::NiControllerSequence::AnimState::kInactive);
            }
            auto* made = a_manager.CreateTempBlendSequence(source, a_partner);
            const auto sizeAfter = size;
            const auto* last = sizeAfter ? at<RE::NiControllerSequence**>(&a_manager, TEMP_DATA)[sizeAfter - 1] : nullptr;
            const bool fresh = made && made != source && className(made) == "NiControllerSequence" && made->owner == &a_manager && inManager(a_manager, made) &&
                               made->arraySize == source->arraySize;
            auto* again = a_manager.CreateTempBlendSequence(source, a_partner);
            ctx.note("CreateTempBlendSequence",
                std::format("from '{}' ({} items): {} '{}' of {} items, owner the manager {}, in the array {}; tempBlendSeqs {} -> {} (last the new one {}, "
                            "an inactive one before {}); again while inactive: the same {}, size {}",
                    source->name.c_str(),
                    source->arraySize,
                    className(made),
                    made ? made->name.c_str() : "",
                    made ? made->arraySize : 0,
                    made && made->owner == &a_manager,
                    made && inManager(a_manager, made),
                    sizeBefore,
                    sizeAfter,
                    last == made,
                    inactiveBefore,
                    again == made,
                    size));
            if (inactiveBefore) {
                return "the copy's tempBlendSeqs held an inactive sequence before (set up: the reuse path can't be told from a new one)";
            }
            if (!fresh || sizeAfter != sizeBefore + 1 || last != made) {
                return "CreateTempBlendSequence didn't make a sequence of the source's size, owned by the manager and kept in tempBlendSeqs";
            }
            return again == made && size == sizeAfter ? std::nullopt : std::optional<std::string>("CreateTempBlendSequence didn't reuse its inactive temp sequence");
        }

        std::optional<std::string> checkSequences(Context& ctx, std::array<RE::NiPointer<RE::TESObjectREFR>, 3>& a_refs)
        {
            auto* source = a_refs[0]->Get3D();
            if (!managerOf(source)) {
                return "the toolbox's 3D has no controller manager";
            }
            RE::NiPointer<RE::NiObject> copy;
            source->CreateDeepCopy(copy);
            auto* manager = copy ? managerOf(static_cast<RE::NiAVObject*>(copy.get())) : nullptr;
            if (!manager || manager->GetSequenceCount() < 2) {
                return "the deep copy has no controller manager with two sequences";
            }
            RE::NiPointer<RE::NiControllerSequence> sequence;
            // the temp blend reads the source's bound targets: before ClearTargets clears the re-added sequence's
            auto why = checkAddSequence(ctx, *manager, sequence);
            why = why ? why : checkTempBlend(ctx, *manager, sequence.get());
            return why ? why : checkClearTargets(ctx, *sequence);
        }
    }

    REBENCH_PROBE("R13", "actors-attach-refs", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "TESObjectREFR::AttachToParentRef3D and AttachAllChildRef3D attach placed pistols linked by the tested "
                           "SetAttachRef / AddAttachRefChild to a toolbox's REF_ATTACH_NODE (the engine's BSAttachRefController)",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, { TOOLBOX, PISTOL, PISTOL }, [&](auto& a_refs) {
                return checkAttach(ctx, a_refs);
            });
        });

    REBENCH_PROBE("R13", "actors-drop-addon", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "TESObjectREFR::DropAddOn3DReplacement makes a fade node of the probe's own with the add-on flag a placed "
                           "pistol's 3D in the cell (and leaves one without the flag alone)",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, { PISTOL }, [&](auto& a_refs) {
                return checkDropAddOn(ctx, a_refs);
            });
        });

    REBENCH_PROBE("R13", "actors-controller-sequences", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 1000,
            .description = "NiControllerManager::AddSequence, NiControllerSequence::ClearTargets and "
                           "NiControllerManager::CreateTempBlendSequence on a deep copy of a placed toolbox's animated 3D",
        },
        [](Context& ctx) -> Step {
            return withPlaced(ctx, { TOOLBOX }, [&](auto& a_refs) {
                return checkSequences(ctx, a_refs);
            });
        });
}
