// Round 15b (r15b), part classes: the missing RTTI classes r15b declares.
// classes-vtable-ids checks every vtable entry through the live RTTI; classes-slot-ids each slot named from the 1.11.221
// PDB against its function's own ID; the three member probes give a probe-made object the engine's vtable and read
// the member through the engine's own getter. Generated in part from the exes.

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <optional>
#include <string>

#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include "REL/Guarded.h"

namespace re_bench::probe::r15b_classes
{
    namespace
    {
        template <class ID>
        std::uintptr_t addressOf(const ID a_id)
        {
            if constexpr (requires { a_id.id(); }) {
                if (a_id.id() == 0) {
                    return 0;
                }
            }
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        bool closeTo(const float a_left, const float a_right)
        {
            return std::fabs(a_left - a_right) < 1e-5F;
        }

        /**
         * A zeroed, 16-aligned block of N bytes whose first word is a class's vtable: an object of the engine's class
         * that no constructor ran on, for calling slots that only read or write its own fields.
         */
        template <std::size_t N>
        struct Fake
        {
            alignas(16) std::array<std::byte, N> bytes{};

            explicit Fake(const std::uintptr_t a_vtable)
            {
                std::memcpy(bytes.data(), &a_vtable, sizeof(a_vtable));
            }

            template <class T>
            T* as()
            {
                return reinterpret_cast<T*>(bytes.data());
            }
        };

        // ------------------------------------------------------------------------------------- R15b/classes-vtable-ids

        /**
         * The offset of the base class a vtable is for, from the vtable's complete object locator.
         */
        std::optional<std::uint32_t> baseOffset(const std::uintptr_t vtable)
        {
            const auto locator = REL::guarded_read<std::uintptr_t>(vtable - sizeof(std::uintptr_t));
            const auto col = locator ? REL::guarded_read<RE::RTTI::CompleteObjectLocator>(*locator) : std::nullopt;
            return col ? std::optional{ col->offset } : std::nullopt;
        }

        /**
         * Counts the table's vtables that are their class's by RTTI, and keeps the first that isn't.
         */
        struct Checked
        {
            int vtables = 0;
            int withoutId = 0;
            std::string problem;

            /**
             * Each ID of one entry is a vtable of the class `decorated` names, the first for the part at 0, the
             * others in order. An ID of 0 (no Address Library ID on this runtime) is counted, not resolved.
             */
            template <class T, std::size_t N>
            void entry(const std::string_view decorated, const std::array<T, N>& ids)
            {
                std::int64_t last = -1;
                for (std::size_t i = 0; i < N && problem.empty(); ++i) {
                    if (ids[i].id() == 0) {
                        ++withoutId;
                        continue;
                    }
                    const std::uintptr_t vtable = ids[i].address();
                    const auto name = re::rttiName(&vtable);
                    const auto offset = baseOffset(vtable);
                    if (!name || !offset) {
                        problem = std::format("{}[{}]: ID {} is at no vtable", decorated, i, ids[i].id());
                    } else if (name->decorated != decorated) {
                        problem = std::format("{}[{}]: ID {} is the vtable of {}", decorated, i, ids[i].id(), name->decorated);
                    } else if (*offset <= last || (i == 0 && *offset != 0)) {
                        problem = std::format("{}[{}]: ID {} is for the base at {:#x}, after {:#x}", decorated, i, ids[i].id(), *offset, last);
                    } else {
                        last = *offset;
                        ++vtables;
                    }
                }
            }
        };

        Step checkVtableIds(Context& ctx)
        {
            Checked checked;
            checked.entry(".?AVIMovementParameters@@", RE::VTABLE::IMovementParameters);
            checked.entry(".?AVMovementParameters@@", RE::VTABLE::MovementParameters);
            checked.entry(".?AVMovementParametersFixed@@", RE::VTABLE::MovementParametersFixed);
            checked.entry(".?AVSyncQueueObj@@", RE::VTABLE::SyncQueueObj);
            checked.entry(".?AVRefrInteraction@@", RE::VTABLE::RefrInteraction);
            checked.entry(".?AVMountInteraction@@", RE::VTABLE::MountInteraction);
            checked.entry(".?AVPassengerInteraction@@", RE::VTABLE::PassengerInteraction);
            checked.entry(".?AVIValidateGoalFunctor@@", RE::VTABLE::IValidateGoalFunctor);
            checked.entry(".?AVValidateStrangerLineOfSightGoalToOriginFunctor@VATSUtils@@", RE::VTABLE::VATSUtils__ValidateStrangerLineOfSightGoalToOriginFunctor);
            checked.entry(".?AVIAnimationStanceData@@", RE::VTABLE::IAnimationStanceData);
            checked.entry(".?AVIFindIntersections@NiCollisionTraversals@@", RE::VTABLE::NiCollisionTraversals__IFindIntersections);
            checked.entry(".?AVNiAVObjectPalette@@", RE::VTABLE::NiAVObjectPalette);
            checked.entry(".?AVNiDefaultAVObjectPalette@@", RE::VTABLE::NiDefaultAVObjectPalette);
            checked.entry(".?AVBSPrecomputedNavmeshInfoSearch@@", RE::VTABLE::BSPrecomputedNavmeshInfoSearch);
            checked.entry(".?AVSaveFileHandleReaderWriter@GameScript@@", RE::VTABLE::GameScript__SaveFileHandleReaderWriter);
            checked.entry(".?AVMovementMessageUpdateRequestImmediate@@", RE::VTABLE::MovementMessageUpdateRequestImmediate);
            checked.entry(".?AVTempLoadGameBuffer@@", RE::VTABLE::TempLoadGameBuffer);
            checked.entry(".?AVUnitTestZeroOverheadHeap@@", RE::VTABLE::UnitTestZeroOverheadHeap);
            checked.entry(".?AVLoadTask@BGSCombinedCellGeometryDB@@", RE::VTABLE::BGSCombinedCellGeometryDB__LoadTask);
            checked.entry(".?AVBSPathingCellManager@@", RE::VTABLE::BSPathingCellManager);
            checked.entry(".?AVBGSLoadFormBuffer@@", RE::VTABLE::BGSLoadFormBuffer);
            ctx.note("vtables", std::to_string(checked.vtables));
            ctx.note("no ID on this runtime", std::to_string(checked.withoutId));
            if (!checked.problem.empty()) {
                return Step::fail(checked.problem);
            }
            return Step::pass(std::format("{} vtables are their class's, {} have no ID here", checked.vtables, checked.withoutId));
        }

        // ------------------------------------------------------------------------------------- R15b/classes-slot-ids

        /**
         * A vtable slot this round names from the 1.11.221 PDB, and the address of the function of that name by its own
         * Address Library ID (VR: the IDMatch twin's address, or the VR library's ID).
         */
        struct NamedSlot
        {
            REL::RelocationID vtable;
            std::uint32_t slot;
            std::uint32_t vrSlot;
            std::uintptr_t function;
            const char* owner;
        };

        Step checkSlotIds(Context& ctx)
        {
            const std::array<NamedSlot, 20> slots{ {
                { RE::VTABLE::MovementParametersFixed[0], 0x01, 0x01, addressOf(REL::VariantID(1486878, 2219315, 0x9B6970)), "MovementParametersFixed" },
                { RE::VTABLE::MovementParametersFixed[0], 0x04, 0x04, addressOf(REL::VariantID(861232, 2219319, 0x9B6A40)), "MovementParametersFixed" },
                { RE::VTABLE::MovementParametersFixed[0], 0x06, 0x06, addressOf(REL::VariantID(502014, 2219320, 0x9B6AE0)), "MovementParametersFixed" },
                { RE::VTABLE::MovementParametersFixed[0], 0x07, 0x07, addressOf(REL::VariantID(675139, 2219321, 0x9B6B20)), "MovementParametersFixed" },
                { RE::VTABLE::MovementParametersFixed[0], 0x08, 0x08, addressOf(REL::VariantID(1459152, 2219322, 0x9B6BB0)), "MovementParametersFixed" },
                { RE::VTABLE::MovementParameters[0], 0x06, 0x06, addressOf(REL::VariantID(1204359, 2188682, 0x24290)), "MovementParameters" },
                { RE::VTABLE::MovementParameters[0], 0x07, 0x07, addressOf(REL::VariantID(851138, 2188717, 0x27750)), "MovementParameters" },
                { RE::VTABLE::MovementParameters[0], 0x08, 0x08, addressOf(REL::VariantID(172559, 2188698, 0x25720)), "MovementParameters" },
                { RE::VTABLE::MountInteraction[0], 0x07, 0x07, addressOf(REL::VariantID(137235, 2232754, 0xEEA200)), "MountInteraction" },
                { RE::VTABLE::MountInteraction[0], 0x08, 0x08, addressOf(REL::VariantID(46887, 2232748, 0xEE9B00)), "MountInteraction" },
                { RE::VTABLE::MountInteraction[0], 0x0A, 0x0A, addressOf(REL::VariantID(948983, 2232753, 0xEEA050)), "MountInteraction" },
                { RE::VTABLE::MountInteraction[0], 0x11, 0x11, addressOf(REL::VariantID(831321, 2232749, 0xEE9B90)), "MountInteraction" },
                { RE::VTABLE::MountInteraction[0], 0x12, 0x12, addressOf(REL::VariantID(724641, 2232750, 0xEE9D20)), "MountInteraction" },
                { RE::VTABLE::PassengerInteraction[0], 0x02, 0x02, addressOf(REL::VariantID(1394704, 2219357, 0x9B8680)), "PassengerInteraction" },
                { RE::VTABLE::PassengerInteraction[0], 0x0F, 0x0F, addressOf(REL::VariantID(289471, 2219361, 0x9B8AC0)), "PassengerInteraction" },
                { RE::VTABLE::RefrInteraction[0], 0x12, 0x12, addressOf(REL::VariantID(808494, 2234265, 0xF9B260)), "RefrInteraction" },
                { RE::VTABLE::VATSUtils__ValidateStrangerLineOfSightGoalToOriginFunctor[0],
                    0x01,
                    0x01,
                    addressOf(REL::VariantID(362586, 2237310, 0x10707C0)),
                    "VATSUtils::ValidateStrangerLineOfSightGoalToOriginFunctor" },
                { RE::VTABLE::NiDefaultAVObjectPalette[0], 0x28, 0x2A, addressOf(REL::VariantID(829014, 2270713, 0x1C42470)), "NiDefaultAVObjectPalette" },
                { RE::VTABLE::NiDefaultAVObjectPalette[0], 0x29, 0x2B, addressOf(REL::VariantID(812384, 2270723, 0x1C42D00)), "NiDefaultAVObjectPalette" },
                { RE::VTABLE::NiDefaultAVObjectPalette[0], 0x2A, 0x2C, addressOf(REL::RelocationID(464803, 2270704)), "NiDefaultAVObjectPalette" },
            } };
            int checked = 0;
            for (const auto& s : slots) {
                const auto vtable = addressOf(s.vtable);
                if (vtable == 0 || s.function == 0) {
                    continue;
                }
                const auto slot = REL::Module::IsVR() ? s.vrSlot : s.slot;
                const auto there = REL::guarded_read<std::uintptr_t>(vtable + slot * sizeof(std::uintptr_t));
                if (!there || *there != s.function) {
                    return Step::fail(std::format("{} slot {:#x} holds {:#x}, the named function is at {:#x}",
                        s.owner,
                        slot,
                        there ? *there - REL::Module::get().base() : 0,
                        s.function - REL::Module::get().base()));
                }
                ++checked;
            }
            ctx.note("slots", std::to_string(checked));
            return Step::pass(std::format("{} named slots hold their functions", checked));
        }

        // ------------------------------------------------------------------------------- R15b/classes-movement-params

        Step checkMovementParameters(Context& ctx)
        {
            Fake<sizeof(RE::MovementParameters)> fake(addressOf(RE::VTABLE::MovementParameters[0]));
            auto* params = fake.as<RE::MovementParameters>();
            params->rotationSpeedMult.x = 1.5F;
            params->rotationSpeedMult.y = 2.5F;
            params->rotationSpeedMult.z = 3.5F;
            params->maxSpeed = 123.25F;
            params->angleAcceleration = 7.75F;
            float copy[3]{};
            params->Unk_05(copy);
            const float maxSpeed = params->GetMaxSpeed();
            const float angle = params->GetAngleAcceleration();
            ctx.note("GetMaxSpeed", std::format("{}", maxSpeed));
            ctx.note("GetAngleAcceleration", std::format("{}", angle));
            if (!closeTo(maxSpeed, 123.25F) || !closeTo(angle, 7.75F)) {
                return Step::fail(std::format("the engine's getters read {} and {}, the fields hold 123.25 and 7.75", maxSpeed, angle));
            }
            if (!closeTo(copy[0], 1.5F) || !closeTo(copy[1], 2.5F) || !closeTo(copy[2], 3.5F)) {
                return Step::fail(std::format("slot 05 copied {} {} {}, not rotationSpeedMult", copy[0], copy[1], copy[2]));
            }
            return Step::pass("GetMaxSpeed reads maxSpeed (1C), GetAngleAcceleration angleAcceleration (28), slot 05 copies rotationSpeedMult");
        }

        // ------------------------------------------------------------------------------- R15b/classes-refr-interaction

        Step checkRefrInteraction(Context& ctx)
        {
            Fake<sizeof(RE::RefrInteraction)> fake(addressOf(RE::VTABLE::RefrInteraction[0]));
            auto* interaction = fake.as<RE::RefrInteraction>();
            interaction->synced = true;
            const bool desync = interaction->DesyncImpl(true, true);
            const bool afterDesync = interaction->synced;
            const bool sync = interaction->Unk_09();
            const bool afterSync = interaction->synced;
            const auto handle = interaction->GetTargetActorHandle();
            ctx.note("DesyncImpl", std::format("returned {}, synced {}", desync, afterDesync));
            ctx.note("slot 09", std::format("returned {}, synced {}", sync, afterSync));
            if (!desync || afterDesync) {
                return Step::fail("DesyncImpl didn't return true and clear synced (18)");
            }
            if (sync || !afterSync) {
                return Step::fail("slot 09 didn't return false and set synced (18)");
            }
            if (handle) {
                return Step::fail("RefrInteraction's GetTargetActorHandle returned a valid handle");
            }
            return Step::pass("DesyncImpl clears synced (18), slot 09 sets it, the base's GetTargetActorHandle is empty");
        }

        // ------------------------------------------------------------------------------ R15b/classes-load-form-data

        Step checkLoadFormData(Context& ctx)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return Step::skip("no player");
            }
            RE::BGSLoadFormData data{};
            data.formID = player->GetFormID();
            data.flags = 2;
            auto* reference = data.GetReference();
            const bool cached = data.form == player;
            auto* actor = data.GetActor();
            ctx.note("form at 10 after GetReference", std::format("{}", cached));
            if (reference != player || !cached) {
                return Step::fail("GetReference didn't resolve formID (00) into form (10) as the player");
            }
            if (actor != player) {
                return Step::fail("GetActor didn't return the player");
            }
            data.form = nullptr;
            data.flags = 0;
            if (data.GetReference()) {
                return Step::fail("GetReference resolved with flag 2 at 20 clear");
            }
            return Step::pass("GetReference and GetActor resolve formID (00) into form (10), only with flag 2 at 20 set");
        }

        // ------------------------------------------------------------------------------------- R15b/classes-palette

        Step checkPalette(Context& ctx)
        {
            Fake<sizeof(RE::NiDefaultAVObjectPalette)> fake(addressOf(RE::VTABLE::NiDefaultAVObjectPalette[0]));
            auto* palette = fake.as<RE::NiDefaultAVObjectPalette>();
            auto* scene = reinterpret_cast<RE::NiAVObject*>(fake.bytes.data() + 8); // never dereferenced by these slots
            palette->SetScene(scene);
            const bool stored = palette->scene == scene;
            palette->scene = nullptr;
            const bool cleared = palette->GetScene() == nullptr;
            palette->scene = scene;
            const bool read = palette->GetScene() == scene;
            const RE::BSFixedString name("R15bNoSuchNode");
            const auto* found = palette->GetAVObject(name);
            ctx.note("SetScene stored at 40", std::format("{}", stored));
            ctx.note("GetScene reads 40", std::format("{}", cleared && read));
            if (!stored || !cleared || !read) {
                return Step::fail("SetScene / GetScene don't write and read scene (40)");
            }
            if (found) {
                return Step::fail("GetAVObject found a name in an empty map");
            }
            return Step::pass("SetScene and GetScene reach scene (40) through their slots; GetAVObject on an empty objects map is null");
        }
    }

    REBENCH_PROBE("R15b", "classes-load-form-data", Safety::Safe,
        {
            .kind = Kind::Read,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSLoadFormData's engine GetReference/GetActor resolve formID (00) into form (10) when flag 2 at 20 is set",
        },
        [](Context& ctx) -> Step {
            return checkLoadFormData(ctx);
        });

    REBENCH_PROBE("R15b", "classes-vtable-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Every RE::VTABLE entry of the classes r15b's part classes declares: each ID is its class's vtable by RTTI",
        },
        [](Context& ctx) -> Step {
            return checkVtableIds(ctx);
        });

    REBENCH_PROBE("R15b", "classes-slot-ids", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "Each vtable slot r15b names from the 1.11.221 PDB holds the function of that name (its own ID)",
        },
        [](Context& ctx) -> Step {
            return checkSlotIds(ctx);
        });

    REBENCH_PROBE("R15b", "classes-movement-params", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "MovementParameters' engine getters read maxSpeed (1C) and angleAcceleration (28); slot 05 copies rotationSpeedMult",
        },
        [](Context& ctx) -> Step {
            return checkMovementParameters(ctx);
        });

    REBENCH_PROBE("R15b", "classes-refr-interaction", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "RefrInteraction's engine DesyncImpl and slot 09 clear and set synced (18) on a probe-made object",
        },
        [](Context& ctx) -> Step {
            return checkRefrInteraction(ctx);
        });

    REBENCH_PROBE("R15b", "classes-palette", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "NiDefaultAVObjectPalette's SetScene/GetScene slots (VR two higher) reach scene (40); GetAVObject on an empty map",
        },
        [](Context& ctx) -> Step {
            return checkPalette(ctx);
        });
}
