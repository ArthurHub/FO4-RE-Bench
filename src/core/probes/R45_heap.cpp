// Whose heap an object goes back to when a mod lets its last reference go or deletes it: the game's, for the classes the game makes there.

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <new>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/Actor.h"
#include "RE/Bethesda/BGSChargenUtils.h"
#include "RE/Bethesda/BGSDecalManager.h"
#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSInputEnableManager.h"
#include "RE/Bethesda/BSScript/IMemoryPagePolicy.h"
#include "RE/Bethesda/BSScript/Internal/EventRelay.h"
#include "RE/Bethesda/BSScript/Internal/VirtualMachine.h"
#include "RE/Bethesda/BSScript/Stack.h"
#include "RE/Bethesda/BSScript/Struct.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/CombatController.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/GameScript.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/MagicItems.h"
#include "RE/Bethesda/MemoryManager.h"
#include "RE/Bethesda/TESFaction.h"
#include "RE/Bethesda/TESForms.h"
#include "RE/Bethesda/TESObjectREFRs.h"
#include "RE/Bethesda/VATS.h"
#include "RE/Havok/hkGeometry.h"
#include "RE/Havok/hkHeap.h"
#include "RE/Havok/hknpAllHitsCollector.h"
#include "RE/Havok/hknpClosestHitCollector.h"
#include "RE/Havok/hknpConstraintCinfo.h"
#include "RE/NetImmerse/NiExtraData.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r45
{
    namespace
    {
        using r43::Checks;
        using VM = RE::BSScript::Internal::VirtualMachine;
        using Fragments = RE::GameScript::FragmentSystem;

        constexpr std::size_t OBJECTS = 8;
        using Blocks = std::array<const void*, OBJECTS>;

        // ---- does a heap give a block out again

        struct GameHeap
        {
            static void* take(const std::size_t a_size)
            {
                return RE::malloc(a_size);
            }

            static void give(void* a_block, std::size_t)
            {
                RE::free(a_block);
            }
        };

        struct HavokHeap
        {
            static void* take(const std::size_t a_size)
            {
                return RE::hkHeap::Alloc(static_cast<std::int32_t>(a_size));
            }

            static void give(void* a_block, const std::size_t a_size)
            {
                RE::hkHeap::Free(a_block, static_cast<std::int32_t>(a_size));
            }
        };

        /**
         * How many of the blocks a heap hands out again when it is asked for their size over and over. A block that never went back to it, or
         * never came from it, isn't handed out. Other threads may take some first. What was taken goes back in the opposite order, so that a
         * heap that gives the last freed block first is as it was.
         */
        template <class Heap>
        std::size_t cameBack(const Blocks& a_blocks, const std::size_t a_size)
        {
            constexpr std::size_t MOST_BYTES = 8 * 1024 * 1024;
            constexpr std::size_t MOST_TRIES = 4096;
            const auto tries = std::clamp<std::size_t>(MOST_BYTES / a_size, 256, MOST_TRIES);
            std::vector<void*> taken;
            taken.reserve(tries);
            std::size_t back = 0;
            while (taken.size() < tries && back < a_blocks.size()) {
                auto* block = Heap::take(a_size);
                if (!block) {
                    break;
                }
                taken.push_back(block);
                back += std::ranges::count(a_blocks, block);
            }
            for (auto* block : taken | std::views::reverse) {
                Heap::give(block, a_size);
            }
            return back;
        }

        /**
         * The memory of this DLL's own runtime, where a class without operators goes.
         */
        struct OwnRuntime
        {
            static void* take(const std::size_t a_size)
            {
                return ::operator new(a_size);
            }

            static void give(void* a_block, std::size_t)
            {
                ::operator delete(a_block);
            }
        };

        /**
         * Whether a heap hands out blocks that were taken from another and given back there: eight are tried.
         */
        template <class From, class To>
        bool handsOutBlocksOf(const std::size_t a_size)
        {
            Blocks blocks{};
            for (auto& block : blocks) {
                block = From::take(a_size);
            }
            for (const auto* block : blocks) {
                From::give(const_cast<void*>(block), a_size);
            }
            return cameBack<To>(blocks, a_size) > 0;
        }

        /**
         * Judges blocks whose objects are gone. A heap that doesn't reuse its own blocks says nothing, nor does one that shares its memory with
         * the DLL's runtime, as a replaced manager can.
         */
        template <class Heap>
        void judgeBlocks(Checks& a_tally, const std::string_view a_name, const Blocks& a_blocks, const std::size_t a_size)
        {
            const auto back = cameBack<Heap>(a_blocks, a_size);
            if (back > 0 && handsOutBlocksOf<OwnRuntime, Heap>(a_size)) {
                a_tally.leave({ a_name }, "the heap hands out blocks of the DLL's own runtime");
                return;
            }
            if (back == 0 && !handsOutBlocksOf<Heap, Heap>(a_size)) {
                a_tally.leave({ a_name }, "the heap doesn't hand its own freed blocks of this size out again soon");
                return;
            }
            a_tally.check(a_name, back > 0, [&] {
                return std::format("none of {} freed blocks of {:#x} bytes is handed out again by the game's heap", a_blocks.size(), a_size);
            });
        }

        // ---- objects of the probe's own, made and freed with the class's operators

        /**
         * An object of zeros in a block of the class's own operator, for a class whose constructor is the engine's.
         */
        template <class T>
        T* zeros()
        {
            void* block = T::operator new(sizeof(T));
            std::memset(block, 0, sizeof(T));
            return static_cast<T*>(block);
        }

        /**
         * Eight counted objects whose last reference goes with a pointer of the mod's.
         */
        template <class T, class Make>
        void judgeCounted(Checks& a_tally, const std::string_view a_name, Make a_make)
        {
            Blocks blocks{};
            {
                std::array<RE::BSTSmartPointer<T>, OBJECTS> held;
                for (std::size_t i = 0; i < OBJECTS; ++i) {
                    held[i] = RE::BSTSmartPointer<T>(a_make());
                    blocks[i] = held[i].get();
                }
            }
            judgeBlocks<GameHeap>(a_tally, a_name, blocks, sizeof(T));
        }

        template <class T>
        void judgeCounted(Checks& a_tally, const std::string_view a_name)
        {
            judgeCounted<T>(a_tally, a_name, [] {
                return new T();
            });
        }

        /**
         * Eight objects a mod makes with new and frees with delete. a_size is that of their blocks.
         */
        template <class Heap, class Make>
        void judgeDeleted(Checks& a_tally, const std::string_view a_name, const std::size_t a_size, Make a_make)
        {
            std::array<decltype(a_make()), OBJECTS> made{};
            Blocks blocks{};
            for (std::size_t i = 0; i < OBJECTS; ++i) {
                made[i] = a_make();
                blocks[i] = made[i];
            }
            for (auto* one : made) {
                delete one;
            }
            judgeBlocks<Heap>(a_tally, a_name, blocks, a_size);
        }

        template <class T, class Heap = GameHeap>
        void judgeOwned(Checks& a_tally, const std::string_view a_name)
        {
            judgeDeleted<Heap>(a_tally, a_name, sizeof(T), [] {
                return new T();
            });
        }

        void judgeOwn(Checks& a_tally)
        {
            judgeCounted<RE::BSScript::Internal::EventRelay>(a_tally, "BSScript::Internal::EventRelay");
            judgeCounted<RE::BSScript::Internal::EventRelay::TargetList>(a_tally, "BSScript::Internal::EventRelay::TargetList");
            judgeCounted<RE::GameScript::Internal::DistanceEventData>(a_tally, "GameScript::Internal::DistanceEventData");
            judgeCounted<RE::GameScript::Internal::ScriptTimer>(a_tally, "GameScript::Internal::ScriptTimer");
            judgeCounted<Fragments::SceneFragments>(a_tally, "GameScript::FragmentSystem::SceneFragments");
            judgeCounted<Fragments::PackageFragments>(a_tally, "GameScript::FragmentSystem::PackageFragments");
            judgeCounted<Fragments::PerkFragments>(a_tally, "GameScript::FragmentSystem::PerkFragments");
            judgeCounted<Fragments::TerminalFragments>(a_tally, "GameScript::FragmentSystem::TerminalFragments");
            judgeCounted<RE::BSConnectPoint::Parent>(a_tally, "BSConnectPoint::Parent");
            judgeCounted<RE::BSFaceGenUtils::FaceGenData>(a_tally, "BSFaceGenUtils::FaceGenData", [] {
                return zeros<RE::BSFaceGenUtils::FaceGenData>();
            });
            judgeCounted<RE::BipedAnim>(a_tally, "BipedAnim", [] {
                return zeros<RE::BipedAnim>();
            });
            judgeCounted<RE::VATSCommand>(a_tally, "VATSCommand", [] {
                return zeros<RE::VATSCommand>();
            });
            judgeOwned<RE::MESSAGEBOX_BUTTON>(a_tally, "MESSAGEBOX_BUTTON");
            judgeOwned<RE::GROUP_REACTION>(a_tally, "GROUP_REACTION");
            judgeOwned<RE::RANK_DATA>(a_tally, "RANK_DATA");
            judgeOwned<RE::WeatherEntry>(a_tally, "WeatherEntry");
            judgeOwned<RE::BGSDecalGroup>(a_tally, "BGSDecalGroup");
            judgeOwned<RE::OcclusionPlaneLinkedRefData>(a_tally, "OcclusionPlaneLinkedRefData");
            judgeOwned<RE::TESWeather::WeatherSound>(a_tally, "TESWeather::WeatherSound");
            judgeOwned<RE::EffectItem>(a_tally, "EffectItem");
            judgeOwned<RE::BGSQuestInstanceText>(a_tally, "BGSQuestInstanceText");
            judgeOwned<RE::BSEffectShaderData>(a_tally, "BSEffectShaderData");
            judgeOwned<RE::QueuedItem>(a_tally, "QueuedItem");
            judgeOwned<RE::CombatController>(a_tally, "CombatController");
            judgeOwned<RE::WorkbenchMenuBase::InitParams>(a_tally, "WorkbenchMenuBase::InitParams");
            judgeOwned<RE::BSInputEnableLayer>(a_tally, "BSInputEnableLayer");
            judgeOwned<VM::PendingLatentReturn>(a_tally, "BSScript::Internal::VirtualMachine::PendingLatentReturn");
            constexpr std::size_t PAGE = 0x104;
            judgeDeleted<GameHeap>(a_tally, "BSScript::MemoryPage", PAGE, [] {
                return static_cast<RE::BSScript::MemoryPage*>(RE::BSScript::MemoryPage::operator new(PAGE));
            });
        }

        /**
         * Havok's classes whose destructor is the game's. The thread has a hkMemoryRouter: it is the game's.
         */
        void judgeHavok(Checks& a_tally)
        {
            judgeOwned<RE::hkGeometry, HavokHeap>(a_tally, "hkGeometry");
            judgeOwned<RE::hknpAllHitsCollector, HavokHeap>(a_tally, "hknpAllHitsCollector");
            judgeOwned<RE::hknpClosestHitCollector, HavokHeap>(a_tally, "hknpClosestHitCollector");
            judgeOwned<RE::hkpBallAndSocketConstraintData, HavokHeap>(a_tally, "hkpBallAndSocketConstraintData");
            judgeOwned<RE::hkpLimitedHingeConstraintData, HavokHeap>(a_tally, "hkpLimitedHingeConstraintData");
            judgeOwned<RE::hkpPrismaticConstraintData, HavokHeap>(a_tally, "hkpPrismaticConstraintData");
            judgeOwned<RE::hkpRagdollConstraintData, HavokHeap>(a_tally, "hkpRagdollConstraintData");
            judgeOwned<RE::hkpFixedConstraintData, HavokHeap>(a_tally, "hkpFixedConstraintData");
            judgeOwned<RE::hkpHingeConstraintData, HavokHeap>(a_tally, "hkpHingeConstraintData");
            judgeOwned<RE::hkpStiffSpringConstraintData, HavokHeap>(a_tally, "hkpStiffSpringConstraintData");
        }

        // ---- objects the game makes

        /**
         * Structs of the machine's, taken out of its list, so that the probe holds the last reference.
         */
        void judgeStructs(Checks& a_tally, VM& a_vm)
        {
            constexpr std::string_view NAME = "BSScript::Struct";
            std::vector<RE::BSFixedString> types;
            {
                const RE::BSAutoLock lock{ a_vm.typeInfoLock };
                for (const auto& entry : a_vm.structTypeMap) {
                    types.push_back(entry.first);
                }
            }
            RE::BSFixedString type;
            std::array<RE::BSTSmartPointer<RE::BSScript::Struct>, OBJECTS> held;
            for (const auto& name : types) {
                if (a_vm.CreateStruct(name, held[0]) && held[0]) {
                    type = name;
                    break;
                }
            }
            for (std::size_t i = 1; held[0] && i < OBJECTS; ++i) {
                static_cast<void>(a_vm.CreateStruct(type, held[i]));
            }
            if (!std::ranges::all_of(held, [](const auto& a_one) {
                    return static_cast<bool>(a_one);
                })) {
                a_tally.leave({ NAME }, "the machine makes no struct here");
                return;
            }
            const auto size = sizeof(RE::BSScript::Struct) + held[0]->type->variables.size() * sizeof(RE::BSScript::Variable);
            Blocks blocks{};
            std::size_t last = 0;
            {
                const RE::BSAutoLock lock{ a_vm.structsLock };
                for (std::size_t i = 0; i < OBJECTS; ++i) {
                    blocks[i] = held[i].get();
                    const auto listed = std::ranges::find(a_vm.allStructs, held[i]);
                    if (listed != a_vm.allStructs.end()) {
                        a_vm.allStructs.erase(listed);
                    }
                    last += held[i]->QRefCount() == 1;
                }
            }
            if (last != OBJECTS) {
                a_tally.leave({ NAME }, "something else holds the new structs");
                return;
            }
            held = {};
            judgeBlocks<GameHeap>(a_tally, NAME, blocks, size);
        }

        /**
         * A function of the type Form without an argument; null when it has none.
         */
        RE::BSTSmartPointer<RE::BSScript::IFunction> plainFunction(RE::BSScript::ObjectTypeInfo& a_type)
        {
            const auto* functions = a_type.GetMemberFuncIter();
            for (std::uint32_t i = 0; i < a_type.GetNumMemberFuncs(); ++i) {
                if (functions[i].func && functions[i].func->GetParamCount() == 0 && !functions[i].func->GetIsStatic()) {
                    return functions[i].func;
                }
            }
            return {};
        }

        /**
         * Stacks of the machine's with a frame each, taken out of the running ones. Each frame holds its function: when the stacks are gone
         * without having popped it, the function keeps their references.
         */
        void judgeStacks(Checks& a_tally, VM& a_vm)
        {
            constexpr std::string_view NAME = "BSScript::Stack";
            using RE::BSScript::Stack;
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
            const bool known = a_vm.GetScriptObjectTypeNoLoad("Form", type) && type;
            const auto function = known ? plainFunction(*type) : nullptr;
            if (!function) {
                a_tally.leave({ NAME, "BSScript::Stack::dtor" }, "the type Form has no function without an argument");
                return;
            }
            const auto before = function->QRefCount();
            Blocks blocks{};
            std::uint32_t during = 0;
            {
                std::array<RE::BSTSmartPointer<Stack>, OBJECTS> held;
                std::size_t ready = 0;
                for (std::size_t i = 0; i < OBJECTS; ++i) {
                    a_vm.CreateStack(Stack::StackType::kNormal, {}, {}, held[i]);
                    blocks[i] = held[i].get();
                    if (!held[i]) {
                        continue;
                    }
                    held[i]->SetState(Stack::State::kFinished, a_vm);
                    a_vm.CleanUpStack(held[i].get());
                    RE::BSScript::Variable self;
                    RE::BSScrapArray<RE::BSScript::Variable> arguments;
                    const auto status = held[i]->PushFrame(function, type, self, arguments);
                    ready += status == RE::BSScript::IMemoryPagePolicy::AllocationStatus::kSucceeded && held[i]->frames == 1 && held[i]->QRefCount() == 1;
                }
                during = function->QRefCount();
                if (ready != OBJECTS) {
                    a_tally.leave({ NAME, "BSScript::Stack::dtor" }, "a new stack has no frame, or something else holds it");
                    return;
                }
            }
            // running scripts may take or drop a reference meanwhile, but not half as many as the frames have
            const auto after = function->QRefCount();
            a_tally.check("BSScript::Stack::dtor", during > before + OBJECTS / 2 && during > after + OBJECTS / 2, [&] {
                return std::format("the frames' function has {} references before, {} with the frames and {} after", before, during, after);
            });
            judgeBlocks<GameHeap>(a_tally, NAME, blocks, sizeof(Stack));
        }

        /**
         * A fragment system with the two maps the probe fills; the rest of it is zeros.
         */
        class OwnFragments
        {
        public:
            OwnFragments()
            {
                std::construct_at(&_system->questFragments);
                std::construct_at(&_system->topicInfoFragments);
            }

            OwnFragments(const OwnFragments&) = delete;
            OwnFragments& operator=(const OwnFragments&) = delete;

            ~OwnFragments()
            {
                std::destroy_at(&_system->topicInfoFragments);
                std::destroy_at(&_system->questFragments);
            }

            Fragments* operator->()
            {
                return &*_system;
            }

        private:
            r43::Blank<Fragments> _system;
        };

        /**
         * Fragments the engine's setters put into a system of the probe's own, whose maps go with all they hold.
         */
        void judgeFragments(Checks& a_tally)
        {
            Blocks quests{};
            Blocks stages{};
            Blocks fragments{};
            Blocks pairs{};
            std::size_t found = 0;
            {
                OwnFragments own;
                const RE::BSFixedString script("REBenchHeapProbe");
                const RE::BSFixedString function("Fragment_Stage_0010_Item_00");
                for (std::uint32_t i = 0; i < OBJECTS; ++i) {
                    own->SetQuestFragment(0x100 + i, 10, 0, script, function);
                    own->SetTopicInfoBeginFragment(0x200 + i, script, function);
                    const auto quest = own->questFragments.find(0x100 + i);
                    const auto pair = own->topicInfoFragments.find(0x200 + i);
                    if (quest == own->questFragments.end() || !quest->second || quest->second->stageFragments.empty() || pair == own->topicInfoFragments.end()) {
                        continue;
                    }
                    quests[i] = quest->second.get();
                    pairs[i] = pair->second.get();
                    const auto& stage = quest->second->stageFragments.begin()->second;
                    stages[i] = stage.get();
                    if (stage && !stage->itemFragments.empty()) {
                        fragments[i] = stage->itemFragments.begin()->second.get();
                        ++found;
                    }
                }
            }
            if (found != OBJECTS) {
                a_tally.check("GameScript::FragmentSystem", false, "the setters left no fragment in the probe's own system");
                return;
            }
            judgeBlocks<GameHeap>(a_tally, "GameScript::FragmentSystem::QuestFragments", quests, sizeof(Fragments::QuestFragments));
            judgeBlocks<GameHeap>(a_tally, "GameScript::FragmentSystem::QuestStageFragments", stages, sizeof(Fragments::QuestStageFragments));
            judgeBlocks<GameHeap>(a_tally, "GameScript::FragmentSystem::Fragment", fragments, sizeof(Fragments::Fragment));
            judgeBlocks<GameHeap>(a_tally, "GameScript::FragmentSystem::BeginEndFragments", pairs, sizeof(Fragments::BeginEndFragments));
        }

        Step lastReferences(Context& ctx)
        {
            Checks tally;
            judgeOwn(tally);
            judgeHavok(tally);
            judgeFragments(tally);
            if (auto* machine = VM::GetSingleton()) {
                judgeStructs(tally, *machine);
                judgeStacks(tally, *machine);
            }
            return tally.result(ctx);
        }

        REBENCH_PROBE("R45", "last-references", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "objects of the game's kinds that a mod lets go come back out of the game's heap, and a script "
                               "stack pops its frames first",
            },
            lastReferences);
    }
}
