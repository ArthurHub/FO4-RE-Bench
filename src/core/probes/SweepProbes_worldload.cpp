// The VR: checked sweep, area worldload: the cell loader's own steps. Each function is seen by a hook on its start (the
// framework's FunctionStartHook, hot patched while the game runs, calling on to the game's code) while the probe moves
// the player qasmoke -> SanctuaryExt (Commonwealth) -> DiamondCityOrigin (another worldspace) -> qasmoke. A hook sits at
// the address of the relocation as its CL marker line has it (copied when the table is generated), checks each call's arguments by
// their RTTI and the engine's invariants, and the probe checks the calls against the places it loaded. The hooks stay
// for the session; they count only while a probe of this file runs.

#include "REL/Guarded.h"
#include "core/common/FunctionStartHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace re_bench::probe::sweep_worldload
{
    namespace
    {
        /**
         * Which probe requires a function's calls: Core's are on every cycle's path; More's behind a condition the exes
         * don't settle; Rare's from a grid reset, a full buffer or a world's teardown, if at all.
         */
        enum class Group : std::uint8_t
        {
            Core,
            More,
            Rare,
        };

        /**
         * What a call's arguments must be; a is the first argument (this), b the second, c the third.
         */
        enum class Check : std::uint8_t
        {
            None,
            Pointer, // a not null
            TesThis, // a is TES's singleton
            GridThis, // a is a GridCellArray
            GridArray, // a is a GridCellArray or GridDistantArray
            CellThis, // a is a TESObjectCELL
            ExteriorCell, // a is a TESObjectCELL without the interior flag
            CellRoot, // a is a TESObjectCELL, b a node
            CellRef, // a is a TESObjectCELL, b a reference
            LandThis, // a is a TESObjectLAND
            WorldThis, // a is a TESWorldSpace
            WorldCell, // a is a TESWorldSpace, b a TESObjectCELL
            WorldRef, // a is a TESWorldSpace, b a reference
            WorldLocation, // a is a TESWorldSpace, c null or a BGSLocation
            SetWorld, // a is TES's singleton, b null or a TESWorldSpace
            SceneGraph, // a is a ShadowSceneNode, b null or a BSPortalGraph
            SkyCell, // a is a TESWorldSpace; the result null or a TESObjectCELL of a's
            Culling, // a is TES's singleton, b a culling process
            CreateWorld, // b is a TESObjectCELL; the result a bhkWorld
            Point, // a points to three finite floats
        };

        /**
         * The phase of the cycle a call comes in; Idle calls are passed on uncounted.
         */
        enum class Phase : std::uint8_t
        {
            Idle,
            There,
            Other,
            Back,
        };

        constexpr std::size_t PHASES = 4;
        // calls whose arguments are checked, per function; the rest are only counted and their keys kept
        constexpr std::uint32_t CHECKED_CALLS = 400;
        // the first arguments kept per function and phase, for the probe's checks against the places it loaded
        constexpr std::size_t KEPT_KEYS = 256;

        /**
         * A function's first whole instructions on each runtime (hex), the hook's expected bytes.
         */
        struct Prologues
        {
            std::string_view og;
            std::string_view ng;
            std::string_view ae;
            std::string_view vr;
        };

        /**
         * One hooked function: its binding, its CL marker, its probe group, its check, its address (the marker line's
         * relocation) and its prologue on each runtime.
         */
        struct Watch
        {
            const char* binding;
            const char* marker;
            Group group;
            Check check;
            std::uintptr_t (*address)();
            Prologues prologues;
        };

        // generated from CL's marker lines and the four exes
        const Watch WATCHES[] = {
            { "TES::SetWorldSpace",
                "TES.h:214",
                Group::Core,
                Check::SetWorld,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1217659, 2192046) }.address();
                },
                { "4883ec484889742468", "4883ec484889742468", "4883ec484889742468", "4883ec484889742468" } },
            { "GridCellArray::EnableQueuedCellAttachDetach",
                "GridCellArray.h:149",
                Group::Core,
                Check::GridThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(661044, 2194586) }.address();
                },
                { "40534883ec20", "40534883ec20", "40534883ec20", "40534883ec20" } },
            { "GridCellArray::PerformQueuedCellAttachDetach",
                "GridCellArray.h:159",
                Group::Core,
                Check::GridThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(833533, 2194587) }.address();
                },
                { "4053574883ec28", "4055574883ec28", "4055574883ec28", "4053574883ec28" } },
            { "ShadowSceneNode::SetPortalGraph",
                "ShadowSceneNode.h:54",
                Group::Core,
                Check::SceneGraph,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(152805, 2317496) }.address();
                },
                { "4889542410", "488bc448895010", "488bc448895010", "4889542410" } },
            { "TESWorldSpace::CreatePortalGraph",
                "TESWorldSpace.h:350",
                Group::Core,
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1367344, 2202899) }.address();
                },
                { "4053554157", "4053554157", "4053554157", "4053554157" } },
            { "TESWorldSpace::LoadLowResMaxHeightData",
                "TESWorldSpace.h:737",
                Group::Core,
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::VariantID(181666, 2202929, 0x480290) }.address();
                },
                { "405355564883ec20", "405355564883ec20", "405355564883ec20", "405355564883ec20" } },
            { "TESWorldSpace::ReleaseLowResMaxHeightData",
                "TESWorldSpace.h:747",
                Group::Rare, // VR keeps Sanctuary's heights after a coc to Diamond City: not called in the cycle
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::VariantID(1484325, 2202930, 0x4803E0) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "TESWorldSpace::GetSkyCell",
                "TESWorldSpace.h:160",
                Group::Core,
                Check::SkyCell,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(903020, 2202924) }.address();
                },
                { "48895c2410", "48895c2410", "48895c2410", "48895c2410" } },
            { "TESObjectCELL::AttachToWorld",
                "TESForms.h:2409",
                Group::Core,
                Check::CellRoot,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1105920, 2200231) }.address();
                },
                { "4c8bdc534156", "488bc4534155", "488bc4534155", "4c8bdc534156" } },
            { "TESObjectCELL::Detach",
                "TESForms.h:2561",
                Group::Core,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1226169, 2200400) }.address();
                },
                { "4c8bdc5553", "488bc45553", "488bc45553", "4c8bdc5553" } },
            { "TESObjectCELL::Load3D",
                "TESForms.h:2571",
                Group::Core,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1116612, 2200233) }.address();
                },
                { "48894c2408", "48894c2408", "48894c2408", "48894c2408" } },
            { "TESObjectCELL::AttachReference3D",
                "TESForms.h:2166",
                Group::Core,
                Check::CellRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(125567, 2200620) }.address();
                },
                { "44884c2420", "44884c2420", "44884c2420", "44884c2420" } },
            { "TESObjectCELL::DecQueuedRefCount",
                "TESForms.h:2449",
                Group::Core,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(533740, 2200419) }.address();
                },
                { "488b81d0000000", "488b81d0000000", "488b81d0000000", "488b81d0000000" } },
            { "TESObjectLAND::Attach3D",
                "TESForms.h:2832",
                Group::Core,
                Check::LandThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(40873, 2200047) }.address();
                },
                { "488bc4885010", "8854241055", "8854241055", "488bc4885010" } },
            { "TESObjectCELL::SetupCellHfCollision",
                "TESForms.h:2550",
                Group::Core,
                Check::CellThis, // qasmoke's attach on the way back calls it too
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(621611, 2200261) }.address();
                },
                { "48895c2410", "48895c2410", "48895c2410", "48895c2410" } },
            { "TESObjectCELL::LoadAndAttachVisibilityData",
                "TESForms.h:2691",
                Group::More, // 1.11.240's cycle calls it nowhere (VR's 28 times)
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(558001, 2200383) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "GridCellArray::AttachToWorld",
                "GridCellArray.h:138",
                Group::More,
                Check::GridThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1154471, 2194581) }.address();
                },
                { "48895c2410", "4056574157", "4056574157", "48895c2410" } },
            { "GridCellArray::AttachAllLand3D",
                "GridCellArray.h:211",
                Group::More,
                Check::GridThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1354567, 2194578) }.address();
                },
                { "41564883ec30", "41564883ec30", "41564883ec30", "41564883ec30" } },
            { "TES::PurgeBufferedCells",
                "TES.h:203",
                Group::More,
                Check::TesThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1075115, 2192036) }.address();
                },
                { "40534883ec20", "4883ec2865488b042558000000", "4883ec2865488b042558000000", "40534883ec20" } },
            { "TES::DetachGridCells",
                "TES.h:264",
                Group::More,
                Check::TesThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::VariantID(98738, 2192160, 0x100110) }.address();
                },
                { "40574883ec20", "40574883ec20", "40574883ec20", "40574883ec20" } },
            { "TES::UpdateMultiBoundVisibility",
                "TES.h:141",
                Group::More,
                Check::Culling,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::VariantID(1281872, 2192134, 0xFE100) }.address();
                },
                { "4889542410", "4889542410", "4889542410", "4889542410" } },
            { "TESObjectCELL::QueueReferences",
                "TESForms.h:2520",
                Group::More,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1465588, 2200293) }.address();
                },
                { "48895c2410", "48895c2408", "48895c2408", "48895c2410" } },
            { "TESObjectCELL::DecCriticalQueuedRefCount",
                "TESForms.h:2429",
                Group::More,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(174569, 2200422) }.address();
                },
                { "488b81d0000000", "488b81d0000000", "488b81d0000000", "488b81d0000000" } },
            { "TESObjectCELL::CreateCellData",
                "TESForms.h:2419",
                Group::More,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(917757, 2200190) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "TESObjectCELL::CreateWorld",
                "TESForms.h:2701",
                Group::More,
                Check::CreateWorld,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(21152, 2200459) }.address();
                },
                { "488bc448895808", "488bc448895808", "488bc448895808", "488bc448895808" } },
            { "TESObjectCELL::MoveExteriorWorld",
                "TESForms.h:2711",
                Group::More,
                Check::Point,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1123706, 2200460) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "TESObjectLAND::InitDistantTextureBlending",
                "TESForms.h:2842",
                Group::More,
                Check::LandThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(622331, 2200080) }.address();
                },
                { "488bc448894808", "488bc448895818", "488bc448895818", "488bc448894808" } },
            { "TESWorldSpace::AddCell",
                "TESWorldSpace.h:310",
                Group::More,
                Check::WorldCell,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(707641, 2202891) }.address();
                },
                { "4889542410", "4889542410", "4889542410", "4889542410" } },
            { "TESWorldSpace::ClearPortalGraph",
                "TESWorldSpace.h:340",
                Group::More,
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(621725, 2202900) }.address();
                },
                { "40534883ec50", "40534883ec30", "40534883ec30", "40534883ec50" } },
            { "TESWorldSpace::AttachMultiBoundNodes",
                "TESWorldSpace.h:686",
                Group::More,
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1112348, 2202903) }.address();
                },
                { "40554883ec30", "41564883ec30", "41564883ec30", "40554883ec30" } },
            { "TESWorldSpace::AddToPersistentRefData",
                "TESWorldSpace.h:626",
                Group::More,
                Check::WorldRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1005175, 2202905) }.address();
                },
                { "4053574156", "405556574156", "405556574156", "4053574156" } },
            { "TESWorldSpace::RemoveFromPersistentRefData",
                "TESWorldSpace.h:636",
                Group::More,
                Check::WorldRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(539297, 2202906) }.address();
                },
                { "405355574157", "4889542410", "4889542410", "405355574157" } },
            { "GridArray::Init",
                "GridCellArray.h:36",
                Group::Rare,
                Check::GridArray,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(960320, 2194558) }.address();
                },
                { "c7410cf0d8ffff", "c7410cf0d8ffff", "c7410cf0d8ffff", "c7410cf0d8ffff" } },
            { "TES::ClearOldestBufferedCell",
                "TES.h:254",
                Group::Rare,
                Check::TesThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(13727, 2192031) }.address();
                },
                { "405556574883ec30", "48895c2418", "48895c2418", "405556574883ec30" } },
            { "TESObjectCELL::DecQueuedDistantRefCount",
                "TESForms.h:2439",
                Group::Rare,
                Check::CellRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(865141, 2200424) }.address();
                },
                { "40534883ec20", "40534883ec20", "40534883ec20", "40534883ec20" } },
            { "TESObjectCELL::IncQueuedDistantRefCount",
                "TESForms.h:2681",
                Group::Rare,
                Check::CellRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(519873, 2200423) }.address();
                },
                { "40534883ec20", "40534883ec20", "40534883ec20", "40534883ec20" } },
            { "TESObjectCELL::KillStatics",
                "TESForms.h:2510",
                Group::Rare,
                Check::None,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(647083, 2200458) }.address();
                },
                { "48895c2410", "48895c2410", "48895c2410", "48895c2410" } },
            { "TESObjectCELL::ReAddCombinedObjectRefs",
                "TESForms.h:2530",
                Group::Rare,
                Check::CellThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(1214859, 2200246) }.address();
                },
                { "405356574883ec60", "405356574883ec60", "405356574883ec60", "405356574883ec60" } },
            { "BGSLargeRefData::ClearAllOverlapData",
                "TESWorldSpace.h:65",
                Group::Rare,
                Check::Pointer,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(798592, 2199503) }.address();
                },
                { "48895c2410", "48895c2418", "48895c2418", "48895c2410" } },
            { "TESWorldSpace::ReleaseCell",
                "TESWorldSpace.h:390",
                Group::Rare,
                Check::WorldCell,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(773166, 2202892) }.address();
                },
                { "405356574156", "4c8bdc5557", "4c8bdc5557", "405356574156" } },
            { "TESWorldSpace::UpdateLargeRefData",
                "TESWorldSpace.h:727",
                Group::Rare,
                Check::WorldThis,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::VariantID(306585, 2202894, 0x47D460) }.address();
                },
                { "48895c2418", "48895c2418", "48895c2418", "48895c2418" } },
            { "TESWorldSpace::SetLocationForCellKey",
                "TESWorldSpace.h:757",
                Group::Rare,
                Check::WorldLocation,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(692337, 2202921) }.address();
                },
                { "48895c2408", "48895c2408", "48895c2408", "48895c2408" } },
            { "TESWorldSpace::AddMultiBoundRef",
                "TESWorldSpace.h:697",
                Group::Rare,
                Check::WorldRef,
                [] {
                    return REL::Relocation<std::uintptr_t>{ REL::RelocationID(292696, 2202896) }.address();
                },
                { "48894c2408", "4053555657", "4053555657", "48894c2408" } },
        };
        constexpr std::size_t WATCH_COUNT = std::size(WATCHES);

        /**
         * What a hook saw since the last reset. Its hook's thread may be any of the loader's.
         */
        struct Seen
        {
            // what the hook calls on to; set before the hook's jump is written, never changed after
            std::uintptr_t original = 0;
            bool tried = false;
            bool written = false;
            std::string failure;
            std::array<std::atomic<std::uint32_t>, PHASES> calls{};
            std::atomic<std::uint32_t> checked = 0;
            std::atomic<std::uint32_t> wrong = 0;
            std::atomic<std::uint32_t> direct = 0;
            std::mutex lock;
            std::string firstWrong;
            // the key argument of each call (b for SetWorld and CreateWorld, else a), per phase, the first KEPT_KEYS
            std::array<std::set<std::uintptr_t>, PHASES> keys;
            // SkyCell: each world asked and the cell it gave, the first KEPT_KEYS pairs
            std::set<std::pair<std::uintptr_t, std::uintptr_t>> results;
        };

        std::array<Seen, WATCH_COUNT>& seen()
        {
            static std::array<Seen, WATCH_COUNT> all;
            return all;
        }

        std::atomic<Phase> g_phase = Phase::Idle;
        // set on the game thread around the probe's own call of a binding through CL
        thread_local bool t_direct = false;

        std::string classOf(const std::uintptr_t object)
        {
            if (!object) {
                return "null";
            }
            const auto rtti = re::rttiName(reinterpret_cast<const void*>(object));
            return rtti ? rtti->name : "no RTTI";
        }

        bool isClass(const std::uintptr_t object, const std::string_view name)
        {
            return object && classOf(object) == name;
        }

        /**
         * Whether a form's type is one of the references' (REFR, ACHR, the projectiles, PHZD: 0x40 to 0x49), read after
         * its RTTI says it has a vtable.
         */
        bool isReference(const std::uintptr_t object)
        {
            if (!object || !re::rttiName(reinterpret_cast<const void*>(object))) {
                return false;
            }
            const auto type = reinterpret_cast<const RE::TESForm*>(object)->GetFormType();
            return type >= RE::ENUM_FORM_ID::kREFR && type <= RE::ENUM_FORM_ID::kPHZD;
        }

        std::uintptr_t tes()
        {
            return reinterpret_cast<std::uintptr_t>(RE::TES::GetSingleton());
        }

        /**
         * Why a call's arguments are wrong for its check, empty where they are right.
         */
        std::string checkArguments(const Check check, const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c)
        {
            const auto expect = [](const bool ok, const std::string& what) {
                return ok ? std::string() : what;
            };
            switch (check) {
            case Check::None:
                return {};
            case Check::Pointer:
                return expect(a != 0, "a null this");
            case Check::TesThis:
                return expect(a == tes(), "this isn't TES's singleton but " + classOf(a));
            case Check::GridThis:
                return expect(isClass(a, "GridCellArray"), "this is " + classOf(a));
            case Check::GridArray:
                return expect(isClass(a, "GridCellArray") || isClass(a, "GridDistantArray"), "this is " + classOf(a));
            case Check::CellThis:
                return expect(isClass(a, "TESObjectCELL"), "this is " + classOf(a));
            case Check::ExteriorCell:
                if (!isClass(a, "TESObjectCELL")) {
                    return "this is " + classOf(a);
                }
                return expect(!reinterpret_cast<const RE::TESObjectCELL*>(a)->IsInterior(), "an interior cell");
            case Check::CellRoot:
                if (!isClass(a, "TESObjectCELL")) {
                    return "this is " + classOf(a);
                }
                return expect(classOf(b).ends_with("Node"), "the root is " + classOf(b));
            case Check::CellRef:
                if (!isClass(a, "TESObjectCELL")) {
                    return "this is " + classOf(a);
                }
                return expect(isReference(b), "the reference is " + classOf(b));
            case Check::LandThis:
                return expect(isClass(a, "TESObjectLAND"), "this is " + classOf(a));
            case Check::WorldThis:
                return expect(isClass(a, "TESWorldSpace"), "this is " + classOf(a));
            case Check::WorldCell:
                if (!isClass(a, "TESWorldSpace")) {
                    return "this is " + classOf(a);
                }
                return expect(isClass(b, "TESObjectCELL"), "the cell is " + classOf(b));
            case Check::WorldRef:
                if (!isClass(a, "TESWorldSpace")) {
                    return "this is " + classOf(a);
                }
                return expect(isReference(b), "the reference is " + classOf(b));
            case Check::WorldLocation:
                if (!isClass(a, "TESWorldSpace")) {
                    return "this is " + classOf(a);
                }
                return expect(!c || isClass(c, "BGSLocation"), "the location is " + classOf(c));
            case Check::SetWorld:
                if (a != tes()) {
                    return "this isn't TES's singleton but " + classOf(a);
                }
                return expect(!b || isClass(b, "TESWorldSpace"), "the world is " + classOf(b));
            case Check::SceneGraph:
                if (!isClass(a, "ShadowSceneNode")) {
                    return "this is " + classOf(a);
                }
                return expect(!b || isClass(b, "BSPortalGraph"), "the graph is " + classOf(b));
            case Check::SkyCell:
                return expect(isClass(a, "TESWorldSpace"), "this is " + classOf(a));
            case Check::Culling:
                if (a != tes()) {
                    return "this isn't TES's singleton but " + classOf(a);
                }
                return expect(classOf(b).contains("CullingProcess"), "the culling process is " + classOf(b));
            case Check::CreateWorld:
                return expect(isClass(b, "TESObjectCELL"), "the cell is " + classOf(b));
            case Check::Point: {
                for (std::uintptr_t i = 0; i < 3; ++i) {
                    const auto value = REL::guarded_read<float>(a + i * sizeof(float));
                    if (!value || !std::isfinite(*value)) {
                        return "the point isn't three finite floats";
                    }
                }
                return {};
            }
            }
            return {};
        }

        /**
         * Why a call's result is wrong for its check, empty where it is right.
         */
        std::string checkResult(const Check check, const std::uintptr_t a, const std::uintptr_t result)
        {
            if (check == Check::SkyCell) {
                if (!result) {
                    return {};
                }
                if (!isClass(result, "TESObjectCELL")) {
                    return "the sky cell is " + classOf(result);
                }
                const auto* world = reinterpret_cast<const RE::TESObjectCELL*>(result)->GetWorldSpace();
                return reinterpret_cast<std::uintptr_t>(world) == a ? std::string() : "the sky cell is another world's";
            }
            if (check == Check::CreateWorld) {
                return isClass(result, "bhkWorld") ? std::string() : "the world made is " + classOf(result);
            }
            return {};
        }

        void noteWrong(Seen& s, std::string why)
        {
            if (++s.wrong == 1) {
                const std::scoped_lock guard(s.lock);
                s.firstWrong = std::move(why);
            }
        }

        /**
         * Counts a call, checks its arguments (the first CHECKED_CALLS) and keeps its key argument (every call's, up to
         * KEPT_KEYS different ones a phase).
         */
        void before(const std::size_t index, const Phase phase, const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c)
        {
            auto& s = seen()[index];
            const auto& watch = WATCHES[index];
            ++s.calls[static_cast<std::size_t>(phase)];
            if (t_direct) {
                ++s.direct;
            }
            if (s.checked.fetch_add(1) < CHECKED_CALLS) {
                if (auto why = checkArguments(watch.check, a, b, c); !why.empty()) {
                    noteWrong(s, std::move(why));
                }
            }
            const auto key = watch.check == Check::SetWorld || watch.check == Check::CreateWorld ? b : a;
            const std::scoped_lock guard(s.lock);
            auto& keys = s.keys[static_cast<std::size_t>(phase)];
            if (keys.size() < KEPT_KEYS) {
                keys.insert(key);
            }
        }

        void after(const std::size_t index, const std::uintptr_t a, const std::uintptr_t result)
        {
            auto& s = seen()[index];
            const auto check = WATCHES[index].check;
            if (check != Check::SkyCell && check != Check::CreateWorld) {
                return;
            }
            if (s.checked.load() <= CHECKED_CALLS) {
                if (auto why = checkResult(check, a, result); !why.empty()) {
                    noteWrong(s, std::move(why));
                }
            }
            if (check == Check::SkyCell) {
                const std::scoped_lock guard(s.lock);
                if (s.results.size() < KEPT_KEYS) {
                    s.results.emplace(a, result);
                }
            }
        }

        using HookedFn = std::uintptr_t (*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);

        /**
         * The hook of WATCHES[I]. Every hooked function takes at most four integer or pointer arguments and returns
         * nothing, a bool or a pointer (the VR code read for each), so four register words in and rax out pass every
         * call on unchanged. It never throws into the game.
         */
        template <std::size_t I>
        std::uintptr_t hooked(const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c, const std::uintptr_t d)
        {
            const auto phase = g_phase.load(std::memory_order_relaxed);
            if (phase != Phase::Idle) {
                try {
                    before(I, phase, a, b, c);
                } catch (...) {
                }
            }
            const auto result = reinterpret_cast<HookedFn>(seen()[I].original)(a, b, c, d);
            if (phase != Phase::Idle) {
                try {
                    after(I, a, result);
                } catch (...) {
                }
            }
            return result;
        }

        template <std::size_t... I>
        constexpr std::array<HookedFn, sizeof...(I)> makeHooks(std::index_sequence<I...>)
        {
            return { &hooked<I>... };
        }

        constexpr auto HOOKS = makeHooks(std::make_index_sequence<WATCH_COUNT>{});

        std::vector<std::uint8_t> fromHex(const std::string_view hex)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < hex.size(); i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(hex.substr(i, 2)), nullptr, 16)));
            }
            return bytes;
        }

        std::string_view prologueHere(const Prologues& prologues)
        {
            if (REL::Module::IsVR()) {
                return prologues.vr;
            }
            if (REL::Module::IsAE()) {
                return prologues.ae;
            }
            return REL::Module::IsNG() ? prologues.ng : prologues.og;
        }

        /**
         * Writes every watch's hook once a session (game thread); a hook not written keeps its failure.
         */
        void installHooks()
        {
            for (std::size_t i = 0; i < WATCH_COUNT; ++i) {
                auto& s = seen()[i];
                if (s.tried) {
                    continue;
                }
                s.tried = true;
                const auto& watch = WATCHES[i];
                const auto bytes = fromHex(prologueHere(watch.prologues));
                const auto hook = f4cf::common::writeFunctionStartHook(watch.address(),
                    bytes,
                    reinterpret_cast<std::uintptr_t>(HOOKS[i]),
                    s.original,
                    watch.binding,
                    f4cf::common::HookMoment::WhileRunning);
                s.written = hook.written();
                s.failure = hook.failure();
            }
        }

        void resetSeen()
        {
            for (auto& s : seen()) {
                for (auto& calls : s.calls) {
                    calls = 0;
                }
                s.checked = 0;
                s.wrong = 0;
                s.direct = 0;
                const std::scoped_lock guard(s.lock);
                s.firstWrong.clear();
                for (auto& keys : s.keys) {
                    keys.clear();
                }
                s.results.clear();
            }
        }

        std::size_t indexOf(const std::string_view binding)
        {
            for (std::size_t i = 0; i < WATCH_COUNT; ++i) {
                if (binding == WATCHES[i].binding) {
                    return i;
                }
            }
            return WATCH_COUNT;
        }

        bool keptIn(const std::string_view binding, const Phase phase, const void* key)
        {
            const auto i = indexOf(binding);
            if (i == WATCH_COUNT) {
                return false;
            }
            auto& s = seen()[i];
            const std::scoped_lock guard(s.lock);
            return s.keys[static_cast<std::size_t>(phase)].contains(reinterpret_cast<std::uintptr_t>(key));
        }

        bool isInWorld()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->GetParentCell() && !RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu");
        }

        /**
         * The worldspaces the cycles visited this session, kept across runs: a worldspace is a record, never freed.
         */
        std::vector<RE::TESWorldSpace*>& visitedWorlds()
        {
            static std::vector<RE::TESWorldSpace*> all;
            return all;
        }

        void rememberWorld(RE::TESWorldSpace* a_world)
        {
            auto& all = visitedWorlds();
            if (a_world && std::ranges::find(all, a_world) == all.end()) {
                all.push_back(a_world);
            }
        }

        /**
         * A world's cellMap entries that no longer point at a TESObjectCELL (by RTTI, read guarded): a cell freed while
         * the map kept it. TESWorldSpace::LoadCell (OG 318817) returns such an entry, and coc's GetCOCPlacementInfo calls
         * a virtual of it (the VR crash of a second cycle in a session). Counts every entry into a_total.
         */
        std::pair<std::size_t, std::string> freedCells(const RE::TESWorldSpace& a_world, std::size_t& a_total)
        {
            std::size_t freed = 0;
            std::string first;
            for (const auto& [key, cell] : a_world.cellMap) {
                ++a_total;
                if (cell && !isClass(reinterpret_cast<std::uintptr_t>(cell), "TESObjectCELL")) {
                    if (freed++ == 0) {
                        first = std::format("key {:08X} -> {:X} ({})",
                            static_cast<std::uint32_t>(key),
                            reinterpret_cast<std::uintptr_t>(cell),
                            classOf(reinterpret_cast<std::uintptr_t>(cell)));
                    }
                }
            }
            return { freed, first };
        }

        /**
         * Notes every visited world's cellMap under a_when ("cellMap <world> at <when>": its cells and the freed ones);
         * the first world holding a freed cell, as a failure message.
         */
        std::optional<std::string> auditCellMaps(Context& ctx, const std::string_view a_when)
        {
            std::optional<std::string> stale;
            for (const auto* world : visitedWorlds()) {
                std::size_t total = 0;
                const auto [freed, first] = freedCells(*world, total);
                ctx.note(std::format("cellMap {:08X} at {}", world->GetFormID(), a_when),
                    std::format("{} cells, {} freed{}", total, freed, first.empty() ? "" : ", the first " + first));
                if (freed > 0 && !stale) {
                    stale = std::format("world {:08X}'s cell map holds {} freed cells ({}) at {}", world->GetFormID(), freed, first, a_when);
                }
            }
            return stale;
        }

        /**
         * The cycle's state: where it is, and what each place turned out to be.
         */
        struct Cycle
        {
            Phase phase = Phase::Idle;
            // the cell the probe started in: an interior is detached on the way out
            RE::TESObjectCELL* start = nullptr;
            bool loadingSeen = false;
            // the cell the coc left: a load can run with the frame hook stalled, so a new cell counts as the screen seen
            const RE::TESObjectCELL* from = nullptr;
            int settled = 0;
            std::uint32_t since = 0;
            RE::TESWorldSpace* there = nullptr;
            RE::TESWorldSpace* other = nullptr;
            RE::TESObjectCELL* back = nullptr;
            RE::TESObjectCELL* skyDirect = nullptr;
        };

        constexpr int SETTLING_FRAMES = 90;
        constexpr std::uint32_t LOADING_FRAMES = 1800;

        const char* destination(const Phase phase)
        {
            switch (phase) {
            case Phase::There:
                return "SanctuaryExt";
            case Phase::Other:
                return "DiamondCityOrigin";
            default:
                return "qasmoke";
            }
        }

        void go(Context& ctx, Cycle& cycle, const Phase phase)
        {
            cycle.phase = phase;
            cycle.loadingSeen = false;
            cycle.settled = 0;
            cycle.since = ctx.frame();
            cycle.from = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            g_phase = phase;
            RE::Console::ExecuteCommand(std::format("coc {}", destination(phase)).c_str());
        }

        /**
         * Whether the place the cycle went to has loaded and settled; a fail when no loading screen came.
         */
        std::optional<Step> waitForPlace(Context& ctx, Cycle& cycle)
        {
            if (RE::UI::GetSingleton()->GetMenuOpen("LoadingMenu") || RE::PlayerCharacter::GetSingleton()->GetParentCell() != cycle.from) {
                cycle.loadingSeen = true;
            }
            if (!cycle.loadingSeen && ctx.frame() - cycle.since > LOADING_FRAMES) {
                return Step::fail(std::format("coc {} showed no loading screen", destination(cycle.phase)));
            }
            cycle.settled = cycle.loadingSeen && isInWorld() ? cycle.settled + 1 : 0;
            return cycle.settled < SETTLING_FRAMES ? std::optional(Step::next()) : std::nullopt;
        }

        /**
         * After SanctuaryExt: its world, and the sky cell CL's GetSkyCell gives for it, called on the game thread with
         * the hook counting it as the probe's own call.
         */
        std::optional<Step> arrivedThere(Context& ctx, Cycle& cycle)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            cycle.there = cell && !cell->IsInterior() ? cell->GetWorldSpace() : nullptr;
            if (!cycle.there) {
                return Step::fail("SanctuaryExt put the player in no exterior");
            }
            t_direct = true;
            cycle.skyDirect = cycle.there->GetSkyCell();
            t_direct = false;
            ctx.note("SanctuaryExt", std::format("world {:08X}, sky cell {:08X}", cycle.there->GetFormID(), cycle.skyDirect ? cycle.skyDirect->GetFormID() : 0));
            return std::nullopt;
        }

        std::optional<Step> arrivedOther(Context& ctx, Cycle& cycle)
        {
            const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            cycle.other = cell && !cell->IsInterior() ? cell->GetWorldSpace() : nullptr;
            ctx.note("DiamondCityOrigin", std::format("world {:08X}", cycle.other ? cycle.other->GetFormID() : 0));
            if (!cycle.other || cycle.other == cycle.there) {
                return Step::fail("DiamondCityOrigin isn't an exterior of another worldspace");
            }
            return std::nullopt;
        }

        std::optional<Step> arrivedBack(Context& ctx, Cycle& cycle)
        {
            cycle.back = RE::PlayerCharacter::GetSingleton()->GetParentCell();
            ctx.note("qasmoke", std::format("cell {:08X}", cycle.back ? cycle.back->GetFormID() : 0));
            if (!cycle.back || !cycle.back->IsInterior()) {
                return Step::fail("qasmoke put the player in no interior");
            }
            return std::nullopt;
        }

        /**
         * The Core group's checks against the places the cycle loaded; each failure is one line.
         */
        std::vector<std::string> coreRelations(const Cycle& cycle)
        {
            std::vector<std::string> failed;
            const auto expect = [&](const bool ok, const char* what) {
                if (!ok) {
                    failed.emplace_back(what);
                }
            };
            expect(keptIn("TES::SetWorldSpace", Phase::There, cycle.there), "SetWorldSpace wasn't given Sanctuary's world on the way there");
            expect(keptIn("TES::SetWorldSpace", Phase::Other, cycle.other), "SetWorldSpace wasn't given Diamond City's world");
            expect(keptIn("TESWorldSpace::CreatePortalGraph", Phase::Other, cycle.other), "CreatePortalGraph didn't run on Diamond City's world");
            expect(keptIn("TESWorldSpace::LoadLowResMaxHeightData", Phase::Other, cycle.other), "LoadLowResMaxHeightData didn't run on Diamond City's world");
            expect(!cycle.start || !cycle.start->IsInterior() || keptIn("TESObjectCELL::Detach", Phase::There, cycle.start),
                "the interior the probe started in wasn't detached on the way out");
            expect(keptIn("TESObjectCELL::AttachToWorld", Phase::Back, cycle.back), "qasmoke wasn't attached on the way back");
            expect(seen()[indexOf("ShadowSceneNode::SetPortalGraph")].calls[static_cast<std::size_t>(Phase::Back)] > 0, "SetPortalGraph didn't run on the way back");
            // the probe's own GetSkyCell through CL reached the hook, and the hook saw the same cell for that world
            auto& sky = seen()[indexOf("TESWorldSpace::GetSkyCell")];
            expect(sky.direct > 0, "CL's GetSkyCell didn't reach the hooked function");
            const std::scoped_lock guard(sky.lock);
            const bool same = sky.results.contains({ reinterpret_cast<std::uintptr_t>(cycle.there), reinterpret_cast<std::uintptr_t>(cycle.skyDirect) });
            expect(cycle.skyDirect && same, "the hooked GetSkyCell gave Sanctuary's world another sky cell than CL's call");
            return failed;
        }

        /**
         * The cycle's verdict for one group: every hook written, every function called with right arguments, and for
         * Core the calls on the places loaded. Each function's calls per phase go in the notes.
         */
        Step judge(Context& ctx, const Cycle& cycle, const Group group)
        {
            std::vector<std::string> failed;
            std::string uncalled;
            for (std::size_t i = 0; i < WATCH_COUNT; ++i) {
                const auto& watch = WATCHES[i];
                if (watch.group != group) {
                    continue;
                }
                auto& s = seen()[i];
                const auto there = s.calls[1].load();
                const auto other = s.calls[2].load();
                const auto back = s.calls[3].load();
                ctx.note(watch.binding, std::format("{} calls there, {} in Diamond City, {} back, {} wrong", there, other, back, s.wrong.load()));
                if (!s.written) {
                    failed.push_back(std::format("{}: no hook ({})", watch.binding, s.failure));
                } else if (there + other + back == 0) {
                    // a step behind a condition the cycle may not meet: no finding outside the core group (its marker stays checked)
                    if (group == Group::Core) {
                        failed.push_back(std::format("{}: not called", watch.binding));
                    } else {
                        uncalled += (uncalled.empty() ? "" : ", ") + std::string(watch.binding);
                    }
                } else if (s.wrong > 0) {
                    const std::scoped_lock guard(s.lock);
                    failed.push_back(std::format("{}: {} wrong calls, the first: {}", watch.binding, s.wrong.load(), s.firstWrong));
                }
            }
            if (!uncalled.empty()) {
                ctx.note("not called", uncalled);
            }
            if (group == Group::Core) {
                auto relations = coreRelations(cycle);
                failed.insert(failed.end(), relations.begin(), relations.end());
            }
            if (!failed.empty()) {
                std::string message;
                for (const auto& line : failed) {
                    message += (message.empty() ? "" : "; ") + line;
                }
                return Step::fail(message);
            }
            return Step::pass("every function seen with right arguments");
        }

        /**
         * One probe's run: the hooks (once a session), the three places, then the verdict for its group. The cycle ends
         * in qasmoke; g_phase is Idle again whatever the outcome.
         */
        Step runCycle(Context& ctx, const Group group)
        {
            auto& cycle = ctx.state<Cycle>();
            if (ctx.step() == 0) {
                // a freed cell left in a visited world's map would crash the coc there: stop before it
                if (auto stale = auditCellMaps(ctx, "start")) {
                    return Step::fail(*stale + "; no coc made");
                }
                installHooks();
                resetSeen();
                cycle.start = RE::PlayerCharacter::GetSingleton()->GetParentCell();
                go(ctx, cycle, Phase::There);
                return Step::next();
            }
            const auto finish = [](Step step) {
                g_phase = Phase::Idle;
                return step;
            };
            if (auto waiting = waitForPlace(ctx, cycle)) {
                return waiting->outcome == Step::Outcome::Next ? *waiting : finish(*waiting);
            }
            switch (cycle.phase) {
            case Phase::There:
                if (auto failed = arrivedThere(ctx, cycle)) {
                    go(ctx, cycle, Phase::Back);
                    return finish(*failed);
                }
                rememberWorld(cycle.there);
                auditCellMaps(ctx, "SanctuaryExt");
                go(ctx, cycle, Phase::Other);
                return Step::next();
            case Phase::Other:
                if (auto failed = arrivedOther(ctx, cycle)) {
                    go(ctx, cycle, Phase::Back);
                    return finish(*failed);
                }
                rememberWorld(cycle.other);
                auditCellMaps(ctx, "DiamondCityOrigin");
                go(ctx, cycle, Phase::Back);
                return Step::next();
            default:
                if (auto failed = arrivedBack(ctx, cycle)) {
                    return finish(*failed);
                }
                auditCellMaps(ctx, "back in qasmoke");
                return finish(judge(ctx, cycle, group));
            }
        }
    }

    // The cell loader's steps every cycle takes: TES's world, the grid's queue, the portal graphs, the cells' attach,
    // detach, load and references, the land
    REBENCH_PROBE("Sweep", "worldload-core", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 30000,
            .byName = true,
            .description = "CHANGES CELLS and HOOKS: coc SanctuaryExt, DiamondCityOrigin, qasmoke with hooks on 16 cell-loader functions (SetWorldSpace, "
                           "the grid's queue, portal graphs, low-res heights, the sky cell, cells' attach/detach/Load3D/references, the land's Attach3D), each "
                           "called with arguments of the right classes and on the worlds and cells loaded",
        },
        [](Context& ctx) {
            return runCycle(ctx, Group::Core);
        });

    // The steps behind a condition: the grid's attach, buffered cells, the multibound pass, references queued, havok
    // worlds, distant land, the worldspace's cell map, portal graph and persistent references
    REBENCH_PROBE("Sweep", "worldload-more", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 30000,
            .byName = true,
            .description = "CHANGES CELLS and HOOKS: the same cycle; 16 more cell-loader functions, each called with arguments of the right classes",
        },
        [](Context& ctx) {
            return runCycle(ctx, Group::More);
        });

    // The steps a cycle may not take: the grid's reset, the buffer's overflow, distant references, a world's teardown
    REBENCH_PROBE("Sweep", "worldload-rare", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 30000,
            .byName = true,
            .description = "CHANGES CELLS and HOOKS: the same cycle; 11 cell-loader functions that may not run in it, each called with arguments of the right "
                           "classes; one not called is noted, not failed",
        },
        [](Context& ctx) {
            return runCycle(ctx, Group::Rare);
        });

    namespace
    {
        constexpr std::uint32_t PURGE_FRAMES = 60;

        /**
         * The game's own `pcb` console command (VR 0x4D9CE0: TES's PurgeBufferedCells, then true) with the hooks
         * counting: PurgeBufferedCells must be called on TES's singleton; whatever else of WATCHES the purge reaches is
         * noted with its checks. The visited worlds' cell maps are audited before and after.
         */
        Step runPurge(Context& ctx)
        {
            if (ctx.step() == 0) {
                if (auto stale = auditCellMaps(ctx, "before pcb")) {
                    return Step::fail(*stale);
                }
                installHooks();
                resetSeen();
                g_phase = Phase::Back;
                RE::Console::ExecuteCommand("pcb");
                return Step::next();
            }
            if (ctx.step() < PURGE_FRAMES) {
                return Step::next();
            }
            g_phase = Phase::Idle;
            std::string reached;
            std::string wrong;
            for (std::size_t i = 0; i < WATCH_COUNT; ++i) {
                auto& s = seen()[i];
                const auto calls = s.calls[static_cast<std::size_t>(Phase::Back)].load();
                if (calls == 0) {
                    continue;
                }
                reached += std::format("{}{} {}", reached.empty() ? "" : ", ", WATCHES[i].binding, calls);
                if (s.wrong > 0) {
                    const std::scoped_lock guard(s.lock);
                    wrong += std::format("{}{}: {}", wrong.empty() ? "" : "; ", WATCHES[i].binding, s.firstWrong);
                }
            }
            ctx.note("called by the purge", reached.empty() ? "nothing" : reached);
            const auto stale = auditCellMaps(ctx, "after pcb");
            const auto& purge = seen()[indexOf("TES::PurgeBufferedCells")];
            if (!purge.written) {
                return Step::fail("no hook on TES::PurgeBufferedCells: " + purge.failure);
            }
            if (purge.calls[static_cast<std::size_t>(Phase::Back)] == 0) {
                return Step::fail("pcb didn't reach the hooked TES::PurgeBufferedCells");
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (stale) {
                return Step::fail(*stale);
            }
            return Step::pass("the game's pcb calls TES::PurgeBufferedCells on TES's singleton; every function it reached had right arguments");
        }
    }

    // TES::PurgeBufferedCells by the game's own console command, with the hooks of the worldload probes counting; runs
    // in place (no coc), after a cycle has buffered exterior cells or not
    REBENCH_PROBE("Sweep", "worldload-purge", Safety::Mutating,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 120,
            .byName = true,
            .description = "PURGES CELL BUFFERS and HOOKS: the console's pcb with hooks on the cell loader's functions: TES::PurgeBufferedCells is called on "
                           "TES's singleton, the rest it reaches with right arguments; the visited worlds' cell maps hold no freed cell",
        },
        runPurge);

    namespace
    {
        // a toolbox without items, scripts or respawn
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // TESForm::formFlags bit 14, which TESWorldSpace::AddPersistentRef skips a reference for (VR 0x47EACA)
        constexpr std::uint32_t SKIPPED_BY_ADD_PERSISTENT = 1u << 14;
        // TESObjectCELL::cellFlags bit 4, which SetHasTempData sets and clears (VR 0x3A4B40)
        constexpr std::uint16_t HAS_TEMP_DATA = 1u << 4;

        /**
         * How often a_ref is in a_cell's reference list.
         */
        std::uint32_t listed(const RE::TESObjectCELL& a_cell, const RE::TESObjectREFR* a_ref)
        {
            std::uint32_t count = 0;
            for (const auto& reference : a_cell.references) {
                count += reference.get() == a_ref ? 1 : 0;
            }
            return count;
        }

        /**
         * A toolbox placed in front of the player, and the exterior cell and world it landed in.
         */
        struct Placed
        {
            RE::ObjectRefHandle handle;
            RE::TESObjectCELL* cell = nullptr;
            RE::TESWorldSpace* world = nullptr;
        };

        /**
         * Places the toolbox on step 0; on later steps the placed reference, once it has an exterior cell, else a
         * failure or another frame.
         */
        std::variant<Step, RE::NiPointer<RE::TESObjectREFR>> placedToolbox(Context& ctx, Placed& placed)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (ctx.step() == 0) {
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
                if (!toolbox || !player) {
                    return Step::fail("no toolbox form or no player");
                }
                const float heading = player->data.angle.z;
                auto position = player->data.location;
                position.x += std::sin(heading) * 150.0f;
                position.y += std::cos(heading) * 150.0f;
                placed.handle = f4cf::game::placeInWorld(*toolbox, position, 0.0f);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("the toolbox wasn't placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (!reference) {
                return Step::fail("the placed toolbox is gone");
            }
            placed.cell = reference->GetParentCell();
            placed.world = placed.cell && !placed.cell->IsInterior() ? placed.cell->GetWorldSpace() : nullptr;
            if (!placed.world || listed(*placed.cell, reference.get()) != 1) {
                return Step::fail("the toolbox isn't listed once in an exterior cell");
            }
            return reference;
        }

        void removeToolbox(Context& ctx, const RE::NiPointer<RE::TESObjectREFR>& reference)
        {
            ctx.destroyRef(reference->GetFormID(), [&] {
                f4cf::game::deleteReference(*reference);
            });
        }

        std::uint32_t formIdOf(const RE::TESForm* form)
        {
            return form ? form->GetFormID() : 0;
        }

        /**
         * AddToSky moves the toolbox into the sky cell CL's GetSkyCell gives (its parent, listed there once and no more
         * in its cell); RemoveFromSky moves it out again, into an exterior cell of the world that lists it. Then
         * SetHasTempData sets and clears cellFlags bit 4 of the toolbox's cell, which ends as it was.
         */
        Step skyStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            auto got = placedToolbox(ctx, placed);
            if (const auto* step = std::get_if<Step>(&got)) {
                return *step;
            }
            const auto reference = std::get<RE::NiPointer<RE::TESObjectREFR>>(got);
            auto* world = placed.world;
            auto* cell = placed.cell;
            auto* sky = world->GetSkyCell();
            std::string why;
            if (!sky) {
                why = "the world has no sky cell";
            } else {
                world->AddToSky(reference.get());
                const auto* inSky = reference->GetParentCell();
                ctx.note("AddToSky",
                    std::format("parent {:08X} (sky {:08X}), listed {} in the sky, {} in its cell",
                        formIdOf(inSky),
                        sky->GetFormID(),
                        listed(*sky, reference.get()),
                        listed(*cell, reference.get())));
                if (inSky != sky || listed(*sky, reference.get()) != 1 || listed(*cell, reference.get()) != 0) {
                    why = "AddToSky didn't move the toolbox into the sky cell";
                }
                world->RemoveFromSky(reference.get());
                auto* out = reference->GetParentCell();
                ctx.note("RemoveFromSky",
                    std::format("parent {:08X} (its cell was {:08X}), listed {} in the sky", formIdOf(out), cell->GetFormID(), listed(*sky, reference.get())));
                if (why.empty() &&
                    (!out || out == sky || out->IsInterior() || out->GetWorldSpace() != world || listed(*out, reference.get()) != 1 || listed(*sky, reference.get()) != 0)) {
                    why = "RemoveFromSky didn't move the toolbox out of the sky into an exterior cell of its world";
                }
            }
            const bool had = (cell->cellFlags.underlying() & HAS_TEMP_DATA) != 0;
            cell->SetHasTempData(!had);
            const bool flipped = (cell->cellFlags.underlying() & HAS_TEMP_DATA) != 0;
            cell->SetHasTempData(had);
            const bool back = (cell->cellFlags.underlying() & HAS_TEMP_DATA) != 0;
            ctx.note("SetHasTempData", std::format("bit 4 was {}, {} after SetHasTempData({}), {} after SetHasTempData({})", had, flipped, !had, back, had));
            if (why.empty() && (flipped == had || back != had)) {
                why = "SetHasTempData doesn't set and clear cellFlags bit 4";
            }
            removeToolbox(ctx, reference);
            placed = {};
            return why.empty() ? Step::pass() : Step::fail(why);
        }

        /**
         * CreatePersistentCell gives the world's persistentCell, one of the world's own. AddPersistentRef lists the toolbox in the world's persistentCell (made where there is none), with formFlags
         * bit 14 cleared for the call (the toolbox's own flags; put back after); RemovePersistentRef takes it out of
         * that list again. The toolbox ends listed in its cell and is deleted.
         */
        Step persistentStep(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            auto got = placedToolbox(ctx, placed);
            if (const auto* step = std::get_if<Step>(&got)) {
                return *step;
            }
            const auto reference = std::get<RE::NiPointer<RE::TESObjectREFR>>(got);
            auto* world = placed.world;
            auto* cell = placed.cell;
            // CreatePersistentCell gives the world's persistentCell, made where there is none
            auto* made = world->CreatePersistentCell();
            const bool isWorlds = made && made == world->persistentCell && made->GetWorldSpace() == world && made != cell;
            ctx.note("CreatePersistentCell", std::format("{:08X} (persistentCell {:08X})", formIdOf(made), formIdOf(world->persistentCell)));
            const auto flags = reference->formFlags;
            reference->formFlags = flags & ~SKIPPED_BY_ADD_PERSISTENT;
            world->AddPersistentRef(reference.get());
            auto* persistent = world->persistentCell;
            const auto added = persistent ? listed(*persistent, reference.get()) : 0;
            world->RemovePersistentRef(reference.get());
            const auto removed = persistent ? listed(*persistent, reference.get()) : 0;
            reference->formFlags = flags;
            ctx.note("persistent cell",
                std::format("{:08X}; the toolbox (flags {:08X}) listed {} after AddPersistentRef, {} after RemovePersistentRef; parent {:08X}",
                    formIdOf(persistent),
                    flags,
                    added,
                    removed,
                    formIdOf(reference->GetParentCell())));
            if (listed(*cell, reference.get()) == 0) {
                cell->AddReference(reference.get(), false);
            }
            removeToolbox(ctx, reference);
            placed = {};
            if (!isWorlds || persistent != made) {
                return Step::fail("CreatePersistentCell doesn't give the world's persistentCell, a cell of the world's own");
            }
            return added == 1 && removed == 0 ? Step::pass() : Step::fail("AddPersistentRef / RemovePersistentRef don't list and unlist the toolbox in the persistent cell");
        }
    }

    // A placed toolbox into the sky cell and out, and the cell's temp-data flag
    REBENCH_PROBE("Sweep", "worldload-sky", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 60,
            .description = "A placed toolbox: TESWorldSpace::AddToSky / RemoveFromSky move it into the sky cell (GetSkyCell) and out, by its parent cell "
                           "and the cells' reference lists; TESObjectCELL::SetHasTempData sets and clears cellFlags bit 4",
        },
        skyStep);

    // A placed toolbox into the world's persistent cell and out
    REBENCH_PROBE("Sweep", "worldload-persistent", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 60,
            .description = "TESWorldSpace::CreatePersistentCell gives the world's persistentCell; on a placed toolbox AddPersistentRef / RemovePersistentRef "
                           "list and unlist it there",
        },
        persistentStep);

    namespace
    {
        constexpr std::uint16_t NO_TRIANGLE = 0xFFFF;

        /**
         * The navmesh under the player, as R7/navmesh-queries finds it: BuildRequest's goal for the player's own
         * position carries the pathing cell a location needs to resolve. Null where there is none.
         */
        RE::BSNavmesh* navmeshAtPlayer()
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            const RE::NiPoint3 position = player.data.location;
            auto request = RE::PathingRequest::Create();
            RE::BSTSmartPointer<RE::BSPathingRequest> asBase{ request };
            player.BuildRequest(asBase, position, player.GetParentCell(), nullptr, 50.0f, nullptr, false);
            const RE::BSTSmartPointer<RE::BSPathingCell> cell = request->goal.location.cell;
            if (!cell) {
                return nullptr;
            }
            RE::BSPathingLocation location;
            location.SetLocationAndCell(position, cell);
            if (!location.ResolveNavMeshInfo()) {
                return nullptr;
            }
            auto* navmesh = location.GetNavMesh();
            return navmesh && location.triangle != NO_TRIANGLE ? navmesh : nullptr;
        }

        /**
         * The first obstacle of triangleToObstacleMap (the engine's own list of the triangles each obstacle cuts):
         * IsTriangleOverlapped is true for its triangle, both GetOverlappedTriangleList give the same set with that
         * triangle in it, and IsTriangleOverlapped is true for each listed one.
         */
        Step obstacleStep(Context& ctx)
        {
            auto* navmesh = navmeshAtPlayer();
            if (!navmesh) {
                return Step::fail("no navmesh under the player");
            }
            if (!navmesh->triangleToObstacleMap || navmesh->triangleToObstacleMap->empty()) {
                return Step::fail("the navmesh under the player has no obstacle (VR and 1.11.240 have one at SanctuaryExt's coc spot)");
            }
            const auto& [triangle, obstacle] = *navmesh->triangleToObstacleMap->begin();
            const RE::NiPoint3 noPadding{};
            RE::BSTArray<std::uint16_t> heap;
            navmesh->GetOverlappedTriangleList(obstacle, noPadding, heap);
            RE::BSScrapArray<std::uint16_t> scrap;
            navmesh->GetOverlappedTriangleList(obstacle, noPadding, scrap);
            const std::set<std::uint16_t> fromHeap(heap.begin(), heap.end());
            const std::set<std::uint16_t> fromScrap(scrap.begin(), scrap.end());
            const bool own = navmesh->IsTriangleOverlapped(triangle, obstacle, noPadding);
            const bool all = std::ranges::all_of(fromHeap, [&](const std::uint16_t a_triangle) {
                return a_triangle < navmesh->triangles.size() && navmesh->IsTriangleOverlapped(a_triangle, obstacle, noPadding);
            });
            ctx.note("obstacle",
                std::format("on {:#x}: overlaps it {}, lists {} / {} triangles, it among them {}, each overlapped {}",
                    triangle,
                    own,
                    heap.size(),
                    scrap.size(),
                    fromHeap.contains(triangle),
                    all));
            if (!own) {
                return Step::fail("IsTriangleOverlapped is false for a triangle triangleToObstacleMap puts under the obstacle");
            }
            if (fromHeap != fromScrap || !fromHeap.contains(triangle)) {
                return Step::fail("the two GetOverlappedTriangleList differ, or leave out the obstacle's own triangle");
            }
            return all ? Step::pass() : Step::fail("IsTriangleOverlapped is false for a triangle GetOverlappedTriangleList gives");
        }
    }

    // The obstacle cutting the navmesh under the player, against the engine's triangle-to-obstacle map
    REBENCH_PROBE("Sweep", "worldload-navmesh-obstacle", Safety::Safe,
        {
            .kind = Kind::Call,
            .needs = { "world", "exterior" },
            .frameBudget = 10,
            .description = "The navmesh under the player: BSNavmesh::IsTriangleOverlapped and both GetOverlappedTriangleList against triangleToObstacleMap's "
                           "first obstacle and its triangle",
        },
        obstacleStep);
}
