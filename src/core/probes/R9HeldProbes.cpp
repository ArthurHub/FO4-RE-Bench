// Round 9 (R9), the held changes: TESObjectREFR's slot A0 (CollectPickNodes), BGSSceneAction's CleanUpActionActor(BGSScene*),
// GameUIModel's first base, ExtraLinkedRef's links by pointer or ID, ContainerItemExtra's healthMult, ExtraDataList::ClearFavorite.

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "REL/Guarded.h"
#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"
#include "core/re/RttiName.h"

namespace re_bench::probe::r9_held
{
    namespace
    {
        // MSVC's TypeDescriptor: the type_info vtable pointer, a spare pointer, then the decorated name
        constexpr std::uintptr_t TYPE_DESCRIPTOR_NAME_OFFSET = 0x10;
        // the recorder's vtable covers TESObjectREFR's slots up to A0 and BGSSceneAction's up to 14
        constexpr std::size_t RECORDER_SLOTS = 0xC0;
        constexpr std::size_t SLOT_COLLECT_PICK_NODES = 0xA0;
        constexpr std::size_t SLOT_CLEAN_UP_ACTION_ACTOR = 0x14;
        // an x64 `ret` or `ret 0`, the whole of TESObjectREFR's own CollectPickNodes (VR has `ret 0`)
        constexpr std::uint8_t RET = 0xC3;
        constexpr std::uint8_t RET_IMM16 = 0xC2;
        // where the engine's CleanUpActionActor reads the scene's quest, on every runtime
        constexpr std::size_t SCENE_QUEST_OFFSET = 0xA8;
        constexpr std::size_t FAKE_SCENE_SIZE = 0x100;
        // an alias ID no quest has: the quest's alias lookup finds nothing
        constexpr std::uint32_t NO_ALIAS = 0xFFFF'FFFF;
        constexpr std::int8_t QUICK_KEY = 3;

        /**
         * One base of an object's class as its RTTI names it: the decorated name and the offset of the base.
         */
        struct RttiBase
        {
            std::string decorated;
            std::int32_t offset;
        };

        /**
         * The bases an object's RTTI class hierarchy names after the class itself, read from its vtable's complete object
         * locator with guarded reads; empty when anything on the way is unreadable.
         */
        std::vector<RttiBase> rttiBases(const void* a_object)
        {
            std::vector<RttiBase> bases;
            const auto vtable = REL::guarded_read<std::uintptr_t>(a_object);
            const auto colAddress = vtable ? REL::guarded_read<std::uintptr_t>(*vtable - sizeof(std::uintptr_t)) : std::nullopt;
            const auto col = colAddress ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*colAddress) : std::nullopt;
            if (!col) {
                return bases;
            }
            const auto image = REL::Module::get().base();
            const auto hierarchy = REL::guarded_read<RE::RTTI::ClassHierarchyDescriptor>(image + col->classDescriptor.offset());
            if (!hierarchy) {
                return bases;
            }
            for (std::uint32_t i = 1; i < hierarchy->numBaseClasses; ++i) {
                const auto descriptorRva = REL::guarded_read<std::uint32_t>(image + hierarchy->baseClassArray.offset() + i * sizeof(std::uint32_t));
                const auto descriptor = descriptorRva ? REL::guarded_read<RE::RTTI::BaseClassDescriptor>(image + *descriptorRva) : std::nullopt;
                if (!descriptor) {
                    return {};
                }
                std::string decorated;
                const auto name = image + descriptor->typeDescriptor.offset() + TYPE_DESCRIPTOR_NAME_OFFSET;
                for (std::size_t c = 0; c < 256; ++c) {
                    const auto ch = REL::guarded_read<char>(name + c);
                    if (!ch || *ch == '\0') {
                        break;
                    }
                    decorated += *ch;
                }
                bases.push_back({ std::move(decorated), descriptor->pmd.mDisp });
            }
            return bases;
        }

        /**
         * The function in slot a_slot of the vtable at a_vtable, 0 when unreadable.
         */
        std::uintptr_t slotOf(const std::uintptr_t a_vtable, const std::size_t a_slot)
        {
            return REL::guarded_read<std::uintptr_t>(a_vtable + a_slot * sizeof(std::uintptr_t)).value_or(0);
        }

        std::string rva(const std::uintptr_t a_address)
        {
            return a_address ? std::format("{:#x}", a_address - REL::Module::get().base()) : "none";
        }

        /**
         * The last call a recorder slot took: its slot, the object (rcx) and the first argument (rdx).
         */
        struct Recorded
        {
            std::int64_t slot = -1;
            const void* self = nullptr;
            std::uintptr_t arg = 0;
        };

        Recorded g_recorded;

        template <std::size_t S>
        void recordSlot(void* a_self, const std::uintptr_t a_arg)
        {
            g_recorded = { static_cast<std::int64_t>(S), a_self, a_arg };
        }

        template <std::size_t... I>
        std::array<void*, sizeof...(I)> makeRecorderTable(std::index_sequence<I...>)
        {
            return { reinterpret_cast<void*>(&recordSlot<I>)... };
        }

        const std::array<void*, RECORDER_SLOTS>& recorderTable()
        {
            static const auto table = makeRecorderTable(std::make_index_sequence<RECORDER_SLOTS>{});
            return table;
        }

        /**
         * Calls a_call on a zeroed T of the probe's own whose vtable records which slot CL's declaration called, with the
         * object and rdx, and gives that record (slot -1: no slot was called).
         */
        template <class T, class F>
        Recorded recordCall(F&& a_call, const void*& a_object)
        {
            alignas(16) static std::byte storage[sizeof(T)];
            std::memset(storage, 0, sizeof(storage));
            *reinterpret_cast<void* const**>(storage) = recorderTable().data();
            a_object = storage;
            g_recorded = {};
            a_call(*reinterpret_cast<T*>(storage));
            return g_recorded;
        }

        template <class T>
        T* firstForm()
        {
            const auto handler = RE::TESDataHandler::GetSingleton();
            if (!handler) {
                return nullptr;
            }
            auto& forms = handler->GetFormArray<T>();
            return forms.empty() ? nullptr : forms[0];
        }

        /**
         * Slot A0: CL's CollectPickNodes calls slot A0 with no argument, Actor's vtable holds the Address Library's
         * Actor::CollectPickNodes there and TESObjectREFR's a bare `ret` (the slot returns nothing).
         */
        std::string checkA0(Context& ctx)
        {
            const void* object = nullptr;
            const auto refCall = recordCall<RE::TESObjectREFR>(
                [](RE::TESObjectREFR& a_ref) {
                    a_ref.CollectPickNodes();
                },
                object);
            const auto refObject = object;
            const auto actorCall = recordCall<RE::Actor>(
                [](RE::Actor& a_actor) {
                    a_actor.CollectPickNodes();
                },
                object);
            ctx.note("CL's slot", std::format("TESObjectREFR {:#x}, Actor {:#x}", refCall.slot, actorCall.slot));
            if (refCall.slot != SLOT_COLLECT_PICK_NODES || refCall.self != refObject || actorCall.slot != SLOT_COLLECT_PICK_NODES || actorCall.self != object) {
                return "CL's CollectPickNodes doesn't call slot A0 on the object";
            }

            const auto actorSlot = slotOf(RE::VTABLE::Actor[0].address(), SLOT_COLLECT_PICK_NODES);
            const auto actorFunction = REL::RelocationID(1433949, 2229881).address();
            const auto refSlot = slotOf(RE::VTABLE::TESObjectREFR[0].address(), SLOT_COLLECT_PICK_NODES);
            const auto refFunction = REL::VariantID(438159, 2715632, 0x412940).address();
            const auto refFirst = refSlot ? REL::guarded_read<std::uint8_t>(refSlot) : std::nullopt;
            ctx.note("game's slot A0",
                std::format("Actor {} (Actor::CollectPickNodes {}), TESObjectREFR {} ({}, first byte {:#x})",
                    rva(actorSlot),
                    rva(actorFunction),
                    rva(refSlot),
                    rva(refFunction),
                    refFirst.value_or(0)));
            if (!actorSlot || actorSlot != actorFunction) {
                return "Actor's slot A0 isn't Actor::CollectPickNodes (og 1433949, ng/ae 2229881)";
            }
            if (!refSlot || refSlot != refFunction || (refFirst != RET && refFirst != RET_IMM16)) {
                return "TESObjectREFR's slot A0 isn't its empty CollectPickNodes";
            }
            return "";
        }

        /**
         * Slot 14: CL's CleanUpActionActor(a_scene) calls slot 14 with the scene in rdx; BGSSceneActionPackage's vtable holds
         * the engine's override there, which, called through CL on an action of the probe's own, clears the action's
         * running bit (status bit 0) and reads the scene's quest without crashing.
         */
        std::string checkCleanUp(Context& ctx)
        {
            alignas(16) static std::byte sceneStorage[FAKE_SCENE_SIZE];
            std::memset(sceneStorage, 0, sizeof(sceneStorage));
            auto* scene = reinterpret_cast<RE::BGSScene*>(sceneStorage);

            const void* object = nullptr;
            const auto call = recordCall<RE::BGSSceneAction>(
                [&](RE::BGSSceneAction& a_action) {
                    a_action.CleanUpActionActor(scene);
                },
                object);
            ctx.note("CL's slot", std::format("{:#x}, rdx is the scene: {}", call.slot, call.arg == reinterpret_cast<std::uintptr_t>(scene)));
            if (call.slot != SLOT_CLEAN_UP_ACTION_ACTOR || call.self != object || call.arg != reinterpret_cast<std::uintptr_t>(scene)) {
                return "CL's CleanUpActionActor doesn't call slot 14 with the scene in rdx";
            }

            const auto packageSlot = slotOf(RE::VTABLE::BGSSceneActionPackage[0].address(), SLOT_CLEAN_UP_ACTION_ACTOR);
            const auto packageFunction = REL::VariantID(1430836, 2206995, 0x586BC0).address();
            const auto baseSlot = slotOf(RE::VTABLE::BGSSceneAction[0].address(), SLOT_CLEAN_UP_ACTION_ACTOR);
            const auto baseFunction = REL::VariantID(369783, 2716247, 0x582490).address();
            ctx.note("game's slot 14",
                std::format("BGSSceneActionPackage {} ({}), BGSSceneAction {} ({})", rva(packageSlot), rva(packageFunction), rva(baseSlot), rva(baseFunction)));
            if (!packageSlot || packageSlot != packageFunction || !baseSlot || baseSlot != baseFunction) {
                return "slot 14 of BGSSceneActionPackage or BGSSceneAction isn't the engine's CleanUpActionActor";
            }

            auto* quest = firstForm<RE::TESQuest>();
            if (!quest) {
                return "no quest form for the scene";
            }
            *reinterpret_cast<RE::TESQuest**>(sceneStorage + SCENE_QUEST_OFFSET) = quest;
            alignas(16) static std::byte actionStorage[sizeof(RE::BGSSceneActionPackage)];
            std::memset(actionStorage, 0, sizeof(actionStorage));
            *reinterpret_cast<std::uintptr_t*>(actionStorage) = RE::VTABLE::BGSSceneActionPackage[0].address();
            auto* action = reinterpret_cast<RE::BGSSceneActionPackage*>(actionStorage);
            action->actorID = NO_ALIAS;
            auto* status = reinterpret_cast<std::uint8_t*>(&action->status);
            *status = 0x03;
            static_cast<RE::BGSSceneAction*>(action)->CleanUpActionActor(scene);
            ctx.note("live call", std::format("status 0x03 -> {:#04x}, the scene's quest {:08X}", *status, quest->GetFormID()));
            if (*status != 0x02) {
                return "the engine's CleanUpActionActor, called through CL, didn't clear the action's running bit alone";
            }
            return "";
        }

        /**
         * GameUIModel's first base: the game's RTTI names BSTEventSink<ColorUpdateEvent> at 0 and no
         * BSTEventSink<ApplyColorUpdateEvent>; CL's BSTEventSink<ColorUpdateEvent> is at 0 too, and slot 01 of its vtable is
         * the Address Library's GameUIModel::ProcessEvent(ColorUpdateEvent).
         */
        std::string checkGameUI(Context& ctx)
        {
            auto* model = RE::GameUIModel::GetSingleton();
            if (!model) {
                return "no GameUIModel";
            }
            const auto bases = rttiBases(model);
            std::string joined;
            bool colorAtZero = false;
            bool apply = false;
            for (const auto& base : bases) {
                if (base.decorated.find("BSTEventSink") != std::string::npos) {
                    joined += std::format("{}{}@{:#x}", joined.empty() ? "" : ", ", base.decorated, base.offset);
                }
                colorAtZero = colorAtZero || (base.decorated == ".?AV?$BSTEventSink@UColorUpdateEvent@@@@" && base.offset == 0);
                apply = apply || base.decorated.find("UApplyColorUpdateEvent@@") != std::string::npos;
            }
            ctx.note("RTTI sinks", joined);
            if (!colorAtZero || apply) {
                return "the game's RTTI doesn't give GameUIModel's BSTEventSink<ColorUpdateEvent> at 0 (or names ApplyColorUpdateEvent)";
            }

            auto* sink = static_cast<RE::BSTEventSink<RE::ColorUpdateEvent>*>(model);
            const auto offset = reinterpret_cast<std::uintptr_t>(sink) - reinterpret_cast<std::uintptr_t>(model);
            const auto vtable = REL::guarded_read<std::uintptr_t>(sink).value_or(0);
            const auto processEvent = slotOf(vtable, 1);
            const auto function = REL::VariantID(4755, 2717287, 0xA54E30).address();
            ctx.note("CL's base", std::format("at +{:#x}, slot 01 {} (GameUIModel::ProcessEvent {})", offset, rva(processEvent), rva(function)));
            if (offset != 0 || !processEvent || processEvent != function) {
                return "CL's BSTEventSink<ColorUpdateEvent> isn't at 0 with GameUIModel::ProcessEvent in slot 01";
            }
            return "";
        }

        const RE::ExtraLinkedRef::LinkedRef* entryOf(RE::ExtraLinkedRef& a_extra, const RE::BGSKeyword* a_keyword)
        {
            for (const auto& link : a_extra.linkedRefs) {
                if (link.keyword == a_keyword) {
                    return &link;
                }
            }
            return nullptr;
        }

        /**
         * A link on a list of the probe's own to a_target: by pointer for an ordinary keyword, by form ID while transientRefs
         * is set (the engine's GetLinkedRef still finds a_target), by pointer again with SetLinkedRef's a_asPointer.
         */
        std::string checkLinks(Context& ctx, RE::ExtraDataList& a_list, RE::TESObjectREFR& a_target, RE::BGSKeyword& a_keyword)
        {
            a_list.SetLinkedRefData(&a_target, &a_keyword, false);
            auto* extra = a_list.GetByType<RE::ExtraLinkedRef>();
            if (!extra) {
                return "SetLinkedRefData leaves no ExtraLinkedRef";
            }
            const auto* entry = entryOf(*extra, &a_keyword);
            const auto byPointer = entry ? entry->ref : nullptr;

            a_list.SetLinkedRefsTransient(true);
            extra->SetLinkedRef(&a_keyword, &a_target, false);
            entry = entryOf(*extra, &a_keyword);
            const auto raw = entry ? std::bit_cast<std::uintptr_t>(entry->ref) : 0;
            const auto refID = entry ? entry->refID : 0;
            const auto byID = a_list.GetLinkedRef(&a_keyword);
            extra->SetLinkedRef(&a_keyword, &a_target, true);
            entry = entryOf(*extra, &a_keyword);
            const auto kept = entry ? entry->ref : nullptr;
            extra->SetLinkedRef(&a_keyword, nullptr, false);
            a_list.SetLinkedRefsTransient(false);

            const auto formID = a_target.GetFormID();
            ctx.note("links",
                std::format("keyword {:08X}: ordinary {}, transient refID {:08X} (8 bytes {:#x}, GetLinkedRef {}), a_asPointer {}",
                    a_keyword.GetFormID(),
                    byPointer == &a_target ? "the pointer" : "not the pointer",
                    refID,
                    raw,
                    byID == &a_target ? "the target" : "not the target",
                    kept == &a_target ? "the pointer" : "not the pointer"));
            if (byPointer != &a_target) {
                return "an ordinary link doesn't keep the target's pointer in ref";
            }
            if (refID != formID || raw != formID || byID != &a_target) {
                return "a link set while transientRefs is set doesn't keep the form ID in refID (or GetLinkedRef doesn't resolve it)";
            }
            if (kept != &a_target) {
                return "SetLinkedRef with a_asPointer doesn't keep the pointer while transientRefs is set";
            }
            return "";
        }

        std::string checkLinkedRef(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* keyword = firstForm<RE::BGSKeyword>();
            if (!player || !keyword) {
                return "no player or no keyword form";
            }
            auto* list = new RE::ExtraDataList();
            const auto wrong = checkLinks(ctx, *list, *player, *keyword);
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            return wrong;
        }

        /**
         * The engine's ContainerItemExtra constructor on a buffer of the probe's own against CL's two constructors, and
         * the healthMult values of the container entries of the loaded NPCs and containers (noted).
         */
        std::string checkHealthMult(Context& ctx)
        {
            alignas(16) std::byte engineMade[sizeof(RE::ContainerItemExtra)];
            std::memset(engineMade, 0xCD, sizeof(engineMade));
            using ctor_t = void* (*)(void*);
            static REL::Relocation<ctor_t> ctor{ REL::RelocationID(1435235, 2190022) };
            ctor(engineMade);
            const auto* engine = reinterpret_cast<const RE::ContainerItemExtra*>(engineMade);
            const RE::ContainerItemExtra mine;
            const RE::ContainerItemExtra owned(nullptr);
            ctx.note("constructors", std::format("engine {}, CL {} and {} (owner)", engine->healthMult, mine.healthMult, owned.healthMult));

            int extras = 0;
            int full = 0;
            int outside = 0;
            const auto scan = [&](const RE::TESContainer& a_container) {
                for (std::uint32_t i = 0; i < a_container.numContainerObjects; ++i) {
                    const auto* object = a_container.containerObjects[i];
                    if (object && object->itemExtra) {
                        const float health = object->itemExtra->healthMult;
                        ++extras;
                        full += common::fEqual(health, 1.0f) ? 1 : 0;
                        outside += (health < 0.0f || health > 2.0f) ? 1 : 0;
                    }
                }
            };
            if (const auto handler = RE::TESDataHandler::GetSingleton()) {
                for (const auto* npc : handler->GetFormArray<RE::TESNPC>()) {
                    if (npc) {
                        scan(*npc);
                    }
                }
                for (const auto* container : handler->GetFormArray<RE::TESObjectCONT>()) {
                    if (container) {
                        scan(*container);
                    }
                }
            }
            ctx.note("game data", std::format("{} container entries with an extra: {} at 1.0, {} outside [0, 2]", extras, full, outside));
            if (!common::fEqual(engine->healthMult, 1.0f)) {
                return std::format("the engine's constructor sets healthMult {}, not 1.0", engine->healthMult);
            }
            if (engine->ownerForm || !common::fEqual(mine.healthMult, engine->healthMult) || !common::fEqual(owned.healthMult, engine->healthMult)) {
                return "CL's constructors don't set the engine's default healthMult (or the engine's leaves an owner)";
            }
            return "";
        }

        /**
         * ClearFavorite on a list of the probe's own after the tested SetFavorite: true and the extra gone, then false.
         */
        std::string checkFavorite(Context& ctx)
        {
            auto* list = new RE::ExtraDataList();
            list->SetFavorite(QUICK_KEY);
            const bool had = list->HasType<RE::ExtraFavorite>();
            const bool cleared = list->ClearFavorite();
            const bool left = list->HasType<RE::ExtraFavorite>();
            const bool clearedAgain = list->ClearFavorite();
            {
                const RE::BSAutoWriteLock lock{ list->extraRWLock };
                list->extraData.RemoveAllDefault(true);
            }
            delete list;
            ctx.note("ClearFavorite", std::format("favorite {}: {}, left {}; again: {}", had, cleared, left, clearedAgain));
            if (!had || !cleared || left || clearedAgain) {
                return "ClearFavorite doesn't remove ExtraFavorite, true when there was one";
            }
            return "";
        }
    }

    REBENCH_PROBE("R9", "held-a0", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "TESObjectREFR::CollectPickNodes: CL's call is slot A0 with no argument (a recording vtable); the game's Actor A0 is "
                           "og 1433949 / ng-ae 2229881, TESObjectREFR's a bare ret",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkA0(ctx);
            return wrong.empty() ? Step::pass("slot A0 is CollectPickNodes(), void") : Step::fail(wrong);
        });

    REBENCH_PROBE("R9", "held-cleanup", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "BGSSceneAction::CleanUpActionActor(BGSScene*): CL's call is slot 14 with the scene in rdx; the game's package override "
                           "there, called through CL on an action and a scene of the probe's own, clears the running bit",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkCleanUp(ctx);
            return wrong.empty() ? Step::pass("slot 14 is CleanUpActionActor(BGSScene*)") : Step::fail(wrong);
        });

    REBENCH_PROBE("R9", "held-gameui", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "GameUIModel's first base: RTTI's BSTEventSink<ColorUpdateEvent> at 0, CL's at 0 with GameUIModel::ProcessEvent "
                           "(og 4755) in slot 01",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkGameUI(ctx);
            return wrong.empty() ? Step::pass("GameUIModel : BSTEventSink<ColorUpdateEvent> at 0") : Step::fail(wrong);
        });

    REBENCH_PROBE("R9", "held-linkedref", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraLinkedRef::LinkedRef on a list of the probe's own linking the player: ref the pointer for an ordinary link, "
                           "refID the form ID while transientRefs is set (GetLinkedRef resolves it), the pointer with a_asPointer",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkLinkedRef(ctx);
            return wrong.empty() ? Step::pass("LinkedRef holds a pointer or a form ID as the doc says") : Step::fail(wrong);
        });

    REBENCH_PROBE("R9", "held-healthmult", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "ContainerItemExtra::healthMult: the engine's constructor (og 1435235) and CL's set 1.0; the game data's entries noted",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkHealthMult(ctx);
            return wrong.empty() ? Step::pass("healthMult defaults to 1.0 as the engine's") : Step::fail(wrong);
        });

    REBENCH_PROBE("R9", "held-favorite", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "ExtraDataList::ClearFavorite() on a list of the probe's own: true and ExtraFavorite gone after SetFavorite, false again",
        },
        [](Context& ctx) -> Step {
            const auto wrong = checkFavorite(ctx);
            return wrong.empty() ? Step::pass("ClearFavorite() removes ExtraFavorite, true when there was one") : Step::fail(wrong);
        });
}
