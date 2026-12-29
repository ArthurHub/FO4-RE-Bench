// Calls on lists, flags and objects of the bench's own, or on the engine's while they hold nothing but what the bench put there.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "RE/Bethesda/BGSInventoryItem.h"
#include "RE/Bethesda/CELLJobs.h"
#include "RE/Bethesda/MagicCaster.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/Bethesda/TESWorldSpace.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/NetImmerse/NiCloningProcess.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the build budget

        void judgeBudget(Checks& a_tally)
        {
            static const REL::Relocation<std::uint32_t*> triangles{ REL::RelocationID(325157, 2689871, 325157, 4797162) };
            static const REL::Relocation<std::uint32_t*> mostTriangles{ REL::RelocationID(644577, 2689954, 644577, 4797248) };
            static const REL::Relocation<std::uint32_t*> draws{ REL::RelocationID(1006485, 2689872, 1006485, 4797163) };
            static const REL::Relocation<std::uint32_t*> mostDraws{ REL::RelocationID(956986, 2689960, 956986, 4797252) };
            const Swapped first(*triangles, 0U);
            const Swapped second(*mostTriangles, 1000U);
            const Swapped third(*draws, 0U);
            const Swapped fourth(*mostDraws, 400U);

            struct Case
            {
                std::uint32_t triangles;
                std::uint32_t draws;
                float wanted;
            };

            for (const auto& one : { Case{ 250, 40, 0.25F }, Case{ 250, 300, 0.75F }, Case{ 0, 0, 0.0F }, Case{ 1500, 40, 1.0F }, Case{ 10, 900, 1.0F } }) {
                *triangles = one.triangles;
                *draws = one.draws;
                const float share = RE::Workshop::GetBudgetFraction();
                a_tally.check("Workshop::GetBudgetFraction", isNear(share, one.wanted, 1e-5F), [&] {
                    return std::format("{} of 1000 triangles and {} of 400 draws are {}, not {}", one.triangles, one.draws, share, one.wanted);
                });
            }
        }

        // ---- the references the cell jobs collect

        /**
         * An entry of the cell jobs' list; FO4VR's has 8 bytes more.
         */
        struct JobEntry
        {
            RE::NiAVObject* object;
#ifdef ENABLE_FALLOUT_VR
            std::array<std::uint64_t, 3> rest;
#else
            std::array<std::uint64_t, 2> rest;
#endif
        };

        /**
         * An own node in the list of the cell jobs loses the list's reference, and the list its memory when it is told so. What the jobs have
         * collected is away for that time.
         */
        void judgeCellJobs(Checks& a_tally)
        {
            static const REL::Relocation<std::byte*> list{ REL::RelocationID(752608, 2690847, 752608, 4798136) };
            using Array = RE::BSTArray<JobEntry>;
            auto& entries = *reinterpret_cast<Array*>(list.get());
            const Swapped collected(*reinterpret_cast<std::array<std::uint64_t, sizeof(Array) / 8>*>(list.get()), {});
            const RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
            for (const bool free : { false, true }) {
                for (std::uint32_t i = 0; i < 2; ++i) {
                    node->IncRefCount();
                    entries.push_back(JobEntry{ .object = node.get(), .rest = {} });
                }
                const std::uint32_t before = node->refCount;
                RE::CELLJobs::Clear(free);
                const auto* memory = readAt<void*>(list.get(), 0);
                a_tally.check("CELLJobs::Clear", before == 3 && node->refCount == 1 && entries.empty() && (memory == nullptr) == free, [&] {
                    return std::format("after Clear({}) the node has {} references of {}, the list {} entries and memory {}",
                        free,
                        static_cast<std::uint32_t>(node->refCount),
                        before,
                        entries.size(),
                        memory != nullptr);
                });
            }
        }

        // ---- the forms another file made

        // the engine's table of form IDs and the files they belong to, as far as the function reads it
        struct Owner
        {
            Owner* next = nullptr;
            std::uint32_t id = 0;
            const RE::TESFile* file = nullptr;
        };

        struct Table
        {
            const std::uintptr_t* vtable = nullptr;
            std::uint32_t size = 1;
            Owner** buckets = nullptr;
            std::uint32_t count = 1;
        };

        std::uint32_t ownHash(const void*, std::uint32_t)
        {
            return 0;
        }

        bool ownEqual(const void*, const std::uint32_t a_one, const std::uint32_t a_other)
        {
            return a_one == a_other;
        }

        /**
         * A table of the bench's own in place of the engine's, for the calls alone: an ID belongs to one file, and only that file, or one whose
         * topmost parent it is, may load it.
         */
        void judgeTempID(Checks& a_tally)
        {
            constexpr std::uint32_t ID = 0xFF123456;
            constexpr std::size_t PARENT = 0x8;
            static const REL::Relocation<void**> table{ REL::RelocationID(1388331, 2689138, 1388331, 4796425) };
            static std::array<Blank<RE::TESFile>, 3> files;
            auto* root = &*files[0];
            auto* child = &*files[1];
            auto* stranger = &*files[2];
            at<RE::TESFile*>(child, PARENT) = root;
            const std::array<std::uintptr_t, 3> vtable{ 0, reinterpret_cast<std::uintptr_t>(&ownHash), reinterpret_cast<std::uintptr_t>(&ownEqual) };
            Owner owner{ .next = nullptr, .id = ID, .file = root };
            Owner* bucket = &owner;
            Table own{ .vtable = vtable.data(), .size = 1, .buckets = &bucket };
            if (*table) {
                // the engine's functions, so that a loader that files an ID in it meanwhile finds all of them
                own.vtable = readAt<const std::uintptr_t*>(*table, 0);
            }
            const Swapped swapped(*table, static_cast<void*>(&own));
            const auto look = [&](const std::uint32_t a_id, RE::TESFile* a_file, const bool a_wanted, const char* a_what) {
                a_tally.answer("TESFile::GetTempIDCanLoadFromFile", RE::TESFile::GetTempIDCanLoadFromFile(a_id, a_file), a_wanted, [&] {
                    return std::string(a_what);
                });
            };
            look(ID, root, true, "the owner");
            look(ID, child, true, "a file whose parent is the owner");
            look(ID, stranger, false, "another file");
            look(ID + 1, stranger, true, "an ID nobody owns");
            owner.file = child;
            look(ID, child, false, "an owner that has a parent, whose place its own requests take");
        }

        // ---- the map's camera

        /**
         * The end of a change to the map's look that has nothing left to take back: only the flags that hold it.
         */
        void judgeTransition(Checks& a_tally)
        {
            static const REL::Relocation<bool*> began{ REL::RelocationID(1289129, 2693721, 1289129, 4801013) };
            static const REL::Relocation<bool*> worldIsChanged{ REL::RelocationID(838774, 2693719, 838774, 4801011) };
            static const REL::Relocation<bool*> cameraIsBack{ REL::RelocationID(1063844, 2693720, 1063844, 4801012) };
            static const REL::Relocation<bool*> held{ REL::RelocationID(96918, 2693288, 96918, 4800580) };
            if (*began || *worldIsChanged) {
                return a_tally.leave({ "WorldCameraMode::UndoImmediateTransition" }, "the map is changing its look");
            }
            const Swapped first(*began, false);
            const Swapped second(*cameraIsBack, true);
            const Swapped third(*held, true);
            RE::WorldCameraMode::UndoImmediateTransition();
            const bool untouched = *held;
            *began = true;
            RE::WorldCameraMode::UndoImmediateTransition();
            a_tally.check("WorldCameraMode::UndoImmediateTransition", untouched && !*began && !*held, [&] {
                return std::format("without a change the flag stays {}; with one the change is still on {} and the flag {}", untouched, *began, *held);
            });
        }

        // ---- the clones' names

        void judgeAppendChar(Checks& a_tally)
        {
            const Swapped type(RE::NiCloningProcess::GetDefaultCopyType(), RE::NiCloningProcess::CopyType::kCopyUnique);
            const Swapped letter(RE::NiCloningProcess::GetDefaultAppendChar(), '#');
            const RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
            node->name = "REBench";
            const RE::NiPointer<RE::NiObject> clone(node->Clone());
            const auto* named = clone ? static_cast<RE::NiNode*>(clone.get()) : nullptr;
            a_tally.check("NiCloningProcess::GetDefaultAppendChar", named && named->name == "REBench#", [&] {
                return std::format("the clone's name is \"{}\"", named ? named->name.c_str() : "no clone");
            });
        }

        // ---- the sounds of a spell

        struct SoundCaster
        {
            const std::uintptr_t* vtable = nullptr;
            std::vector<std::pair<std::uint32_t, const RE::MagicItem*>> asked;
        };

        void ownPrepareSound(SoundCaster* a_caster, const std::uint32_t a_sound, const RE::MagicItem* a_spell)
        {
            a_caster->asked.emplace_back(a_sound, a_spell);
        }

        /**
         * A caster with nothing but PrepareSound: it has to be asked for the five sounds of the spell, in their order.
         */
        void judgeCastingSounds(Checks& a_tally)
        {
            constexpr std::size_t PREPARE_SOUND = 0x1C;
            std::array<std::uintptr_t, PREPARE_SOUND + 1> vtable{};
            vtable[PREPARE_SOUND] = reinterpret_cast<std::uintptr_t>(&ownPrepareSound);
            SoundCaster caster{ .vtable = vtable.data(), .asked = {} };
            Blank<RE::SpellItem> spell;
            reinterpret_cast<RE::MagicCaster*>(&caster)->PrepareCastingSounds(&*spell);
            bool holds = caster.asked.size() == 5;
            for (std::uint32_t i = 0; holds && i < 5; ++i) {
                holds = caster.asked[i].first == i && caster.asked[i].second == &*spell;
            }
            a_tally.check("MagicCaster::PrepareCastingSounds", holds, [&] {
                return std::format("the caster is asked for {} sounds", caster.asked.size());
            });
        }

        // ---- the stacks of an item

        /**
         * An own item of four stacks: two alike become one, an empty one goes, and one that is flagged otherwise stays.
         */
        void judgeStacks(Checks& a_tally)
        {
            using Stack = RE::BGSInventoryItem::Stack;
            auto* list = RE::PlayerCharacter::GetSingleton()->inventoryList;
            const Stack* source = nullptr;
            if (list) {
                const RE::BSAutoReadLock lock{ list->rwLock };
                for (const auto& item : list->data) {
                    source = source ? source : item.stackData.get();
                }
            }
            if (!source) {
                return a_tally.leave({ "BGSInventoryItem::FinishLoadGame" }, "the player has no item to copy a stack of");
            }
            const auto make = [&](const std::uint32_t a_count, const Stack::Flag a_flags) {
                RE::BSTSmartPointer<Stack> stack;
                source->MakeDeepCopy(stack);
                stack->nextStack = nullptr;
                stack->extra = RE::BSTSmartPointer<RE::ExtraDataList>(new RE::ExtraDataList());
                stack->count = a_count;
                stack->flags = a_flags;
                return stack;
            };
            constexpr auto NONE = static_cast<Stack::Flag>(0);
            RE::BGSInventoryItem item;
            item.object = RE::TESForm::GetFormByID<RE::TESBoundObject>(0xF);
            item.stackData = make(3, NONE);
            item.stackData->nextStack = make(5, Stack::Flag::kTemporary);
            item.stackData->nextStack->nextStack = make(0, NONE);
            item.stackData->nextStack->nextStack->nextStack = make(4, NONE);
            item.FinishLoadGame();
            std::uint32_t stacks = 0;
            std::uint32_t joined = 0;
            std::uint32_t kept = 0;
            for (const auto* stack = item.stackData.get(); stack && stacks < 10; stack = stack->nextStack.get()) {
                ++stacks;
                (stack->flags.any(Stack::Flag::kTemporary) ? kept : joined) += stack->count;
            }
            a_tally.check("BGSInventoryItem::FinishLoadGame", stacks == 2 && joined == 7 && kept == 5, [&] {
                return std::format("{} stacks are left, with {} and {} copies", stacks, joined, kept);
            });
        }

        // ---- the special references of a location

        /**
         * Every reference of a type in the locations with the most of them, dead, disabled, reserved and destroyed ones too: the location's own
         * list in its order, then the ones made in game.
         */
        void judgeSpecialRefs(Checks& a_tally)
        {
            constexpr auto BINDING = "BGSLocation::FindUnloadedSpecialRefs";
            std::size_t found = 0;
            for (auto* location : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
                if (!location || location->specialRefs.size() < 5 || found > 200) {
                    continue;
                }
                auto* type = location->specialRefs[location->specialRefs.size() / 2].type;
                std::vector<std::uint32_t> wanted;
                for (const auto& one : location->specialRefs) {
                    if (one.type == type) {
                        wanted.push_back(one.refData.refID);
                    }
                }
                for (const auto& one : location->newSpecialRefs) {
                    if (one.first == type) {
                        wanted.push_back(one.second);
                    }
                }
                RE::BSTArray<RE::SpecialRefData> refs;
                RE::BGSLocation::UnloadedSpecialRefQuery
                    query{ .refs = &refs, .type = type, .alias = nullptr, .allowDead = true, .allowDisabled = true, .allowReserved = true, .allowDestroyed = true };
                location->FindUnloadedSpecialRefs(query);
                const bool holds = std::ranges::equal(refs, wanted, [&](const RE::SpecialRefData& a_seen, const std::uint32_t a_wanted) {
                    return a_seen.type == type && a_seen.refData.refID == a_wanted;
                });
                a_tally.check(BINDING, holds, [&] {
                    return std::format("location {:08X} gives {} references of one type, not its {}", location->GetFormID(), refs.size(), wanted.size());
                });
                found += refs.size();
            }
            a_tally.check(BINDING, found > 0, "no location has a reference");
        }

        Step ownLists(Context& ctx)
        {
            Checks tally;
            judgeBudget(tally);
            judgeCellJobs(tally);
            judgeTempID(tally);
            judgeTransition(tally);
            judgeAppendChar(tally);
            judgeCastingSounds(tally);
            judgeStacks(tally);
            judgeSpecialRefs(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-lists", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "the build budget, the cell jobs' list, the owners of form IDs, the map camera's flags, a clone's name, a caster's sounds, an item's stacks and a "
                               "location's special references, on values of the bench's own or against the records",
            },
            ownLists);
    }
}
