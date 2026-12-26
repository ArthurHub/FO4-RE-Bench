// Round 28: Havok's containers and registries as a mod uses them, its heap behind them, the pose of a skeleton, the
// distance tests on bare vertices, and saving an object and loading it again.

#include "R28_common.h"
#include "core/probes/DCommon.h"

namespace re_bench::probe::r28
{
    namespace
    {
        // ---- arrays, bit fields, packed floats

        /**
         * An allocator of the probe's own that counts what is still out.
         */
        class CountingAllocator : public RE::hkMemoryAllocator
        {
        public:
            void* BlockAlloc(const std::int32_t a_bytes) override
            {
                bytes += a_bytes;
                ++calls;
                return ::operator new(static_cast<std::size_t>(a_bytes), std::align_val_t{ 16 });
            }

            void BlockFree(void* a_memory, const std::int32_t a_bytes) override
            {
                bytes -= a_bytes;
                ::operator delete(a_memory, std::align_val_t{ 16 });
            }

            void GetMemoryStatistics(MemoryStatistics& a_stats) const override
            {
                a_stats = {};
                a_stats.inUse = bytes;
            }

            std::int32_t GetAllocatedSize(const void*, const std::int32_t a_bytes) const override
            {
                return a_bytes;
            }

            std::int64_t bytes = 0;
            std::uint32_t calls = 0;
        };

        template <class Array>
        std::string judgeArray(Array& a_array)
        {
            for (std::int32_t i = 0; i < 100; ++i) {
                a_array.push_back(i);
            }
            if (a_array.size() != 100 || a_array[0] != 0 || a_array[99] != 99 || a_array.capacity() < 100) {
                return "push_back lost elements";
            }
            a_array.resize(10);
            a_array.resize(300, 7);
            if (a_array.size() != 300 || a_array[9] != 9 || a_array[10] != 7 || a_array[299] != 7) {
                return "resize doesn't fill with its value";
            }
            a_array.pop_back();
            const auto capacity = a_array.capacity();
            a_array.clear();
            if (!a_array.empty() || a_array.capacity() != capacity) {
                return "clear doesn't keep the memory";
            }
            a_array.push_back(5);
            a_array.clear_and_deallocate();
            return a_array.empty() && a_array.capacity() == 0 ? std::string() : "clear_and_deallocate leaves something";
        }

        Step arrays(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread");
            }
            RE::hkArray<std::int32_t> heap;
            RE::hkArray<std::int32_t, RE::hkContainerTempAllocator> temp;
            for (auto wrong = judgeArray(heap); !wrong.empty();) {
                return Step::fail("in the container heap: " + wrong);
            }
            for (auto wrong = judgeArray(temp); !wrong.empty();) {
                return Step::fail("in the temp heap: " + wrong);
            }
            CountingAllocator counting;
            RE::hkArrayBase<std::int32_t> counted;
            for (std::int32_t i = 0; i < 100; ++i) {
                counted.push_back(counting, i);
            }
            const auto out = counting.bytes;
            counted.clear_and_deallocate(counting);
            ctx.note("an allocator of the probe's own", std::format("{} calls, {} bytes for 100 elements, {} after", counting.calls, out, counting.bytes));
            if (out < 400 || counting.bytes != 0) {
                return Step::fail("the array doesn't use the allocator it is given");
            }
            // on the thread's stack: the same place each time, and the heap when it outgrows it
            const void* first = nullptr;
            {
                RE::hkLocalArray<std::int32_t> local(16);
                first = local.data();
                RE::hkLocalArray<std::int32_t> above(16);
                for (std::int32_t i = 0; i < 16; ++i) {
                    local.push_back(i);
                }
                if (local.WasReallocated() || above.data() == local.data()) {
                    return Step::fail("a local array leaves the stack before it is full");
                }
                local.push_back(16);
                if (!local.WasReallocated() || local.size() != 17 || local[16] != 16 || local[3] != 3) {
                    return Step::fail("a local array doesn't grow into the heap");
                }
            }
            const RE::hkLocalArray<std::int32_t> again(16);
            return again.data() == first ? Step::pass() : Step::fail("a local array doesn't give its block of the stack back");
        }

        template <class Field>
        std::string judgeField(Field& a_field, const std::vector<std::int32_t>& a_bits)
        {
            for (const auto bit : a_bits) {
                a_field.Set(bit);
            }
            std::vector<std::int32_t> found;
            a_field.ForEachSet([&](const std::int32_t a_bit) {
                found.push_back(a_bit);
            });
            if (found != a_bits || a_field.CountSet() != static_cast<std::int32_t>(a_bits.size())) {
                return std::format("{} bits set, {} found", a_bits.size(), found.size());
            }
            a_field.Clear(a_bits.front());
            return !a_field.Get(a_bits.front()) && a_field.Get(a_bits.back()) && !a_field.Get(a_field.GetSize()) && !a_field.Get(-1) ? std::string() : "Clear or Get is wrong";
        }

        Step bitsAndFloats(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread");
            }
            RE::hkBitField field;
            field.Resize(100);
            const auto inHeap = judgeField(field, { 0, 31, 32, 63, 99 });
            field.Resize(200, true);
            const bool filled = field.GetSize() == 200 && field.Get(99) && !field.Get(98) && field.Get(128) && field.Get(199);
            field.storage.words.clear_and_deallocate();
            RE::hkLocalBitField local(70, true);
            const bool allSet = local.CountSet() == 70;
            local.AssignAll(false);
            const auto onStack = judgeField(local, { 1, 64, 69 });
            RE::hkOffsetBitFieldLocal offset(1000, 1100);
            const auto shifted = judgeField(offset, { 1000, 1023, 1024, 1099 });
            const bool below = offset.Get(10);
            if (!inHeap.empty() || !onStack.empty() || !shifted.empty() || !filled || !allSet || below) {
                return Step::fail(std::format("heap: {}; stack: {}; offset: {}; filled {}, all set {}, below the offset {}", inHeap, onStack, shifted, filled, allSet, below));
            }
            // the engine's table of packed floats goes up, by 0.01 below 0.07 and then by 7 %, and Set takes the first that isn't below
            float before = -1.0F;
            for (std::uint32_t i = 0; i < 256; ++i) {
                const RE::hkUFloat8 packed{ static_cast<std::uint8_t>(i) };
                const float value = packed.ToFloat();
                if (value <= before) {
                    return Step::fail(std::format("the table's value {} is {}, after {}", i, value, before));
                }
                before = value;
            }
            ctx.note("the largest packed float", std::format("{}", before));
            for (const float value : { 0.02F, 0.5F, 1.0F, 3.7F, 100.0F, 12345.0F }) {
                RE::hkUFloat8 packed{};
                packed.Set(value);
                RE::hkUFloat8 less{ static_cast<std::uint8_t>(packed.value - 1) };
                if (packed.ToFloat() < value * 0.999F || less.ToFloat() > value * 1.001F || packed.ToFloat() > (std::max)(value * 1.08F, value + 0.0101F)) {
                    return Step::fail(std::format("{} is packed as {}", value, packed.ToFloat()));
                }
                const auto half = RE::hkHalf::FromFloat(value).ToFloat();
                if (half > value || half < value * (1.0F - 1.0F / 128.0F)) {
                    return Step::fail(std::format("{} is halved as {}", value, half));
                }
            }
            return Step::pass();
        }

        // ---- the registries and their maps

        Step registries(Context& ctx)
        {
            auto* builtin = RE::hkBuiltinTypeRegistry::GetSingleton();
            const auto* names = RE::hkDefaultClassNameRegistry::GetSingleton();
            const auto* types = RE::hkTypeInfoRegistry::GetSingleton();
            const auto* vtables = RE::hkVtableClassRegistry::GetSingleton();
            const auto* deprecated = RE::hkSerializeDeprecated::GetSingleton();
            if (!builtin || !names || !types || !vtables || !deprecated) {
                return Step::fail("a registry's singleton is null");
            }
            if (className(names).find("hkDefaultClassNameRegistry") == std::string::npos || className(types).find("hkTypeInfoRegistry") == std::string::npos ||
                className(deprecated).find("hkSerializeDeprecated") == std::string::npos) {
                return Step::fail(std::format("the singletons are {}, {}, {}", className(names), className(types), className(deprecated)));
            }
            if (callSlot<const void*>(builtin, 5) != names || callSlot<const void*>(builtin, 4) != types || callSlot<const void*>(builtin, 6) != vtables) {
                return Step::fail("the builtin registry has other registries");
            }
            ctx.note("old formats", std::format("{}, enabled {}", className(deprecated), deprecated->IsEnabled()));
            // each pair of each map, against the registry's own lookup
            std::string wrong;
            std::int32_t seen = 0;
            names->classes.ForEach([&](const char* a_name, const RE::hkClass* a_class) {
                ++seen;
                if (callSlot<const RE::hkClass*>(names, 5, a_name) != a_class || names->classes.GetWithDefault(a_name, nullptr) != a_class ||
                    std::strcmp(a_class->name, a_name) != 0) {
                    wrong = std::format("class {}", a_name);
                }
            });
            if (!wrong.empty() || seen != names->classes.size() || seen < 100 || names->classes.GetWithDefault("no such class", nullptr)) {
                return Step::fail(std::format("the classes' map: {} pairs, {} by its count; {}", seen, names->classes.size(), wrong));
            }
            ctx.note("classes", std::to_string(seen));
            seen = 0;
            types->typeInfos.ForEach([&](const char* a_name, const RE::hkTypeInfo* a_info) {
                ++seen;
                if (callSlot<const RE::hkTypeInfo*>(types, 8, a_name) != a_info) {
                    wrong = std::format("type {}", a_name);
                }
            });
            if (!wrong.empty() || seen != types->typeInfos.size() || seen < 100) {
                return Step::fail(std::format("the types' map: {} pairs, {} by its count; {}", seen, types->typeInfos.size(), wrong));
            }
            ctx.note("types", std::to_string(seen));
            seen = 0;
            vtables->vtableToClass.ForEach([&](const void* a_vtable, const RE::hkClass* a_class) {
                ++seen;
                if (vtables->GetClassFromVtable(a_vtable) != a_class || vtables->vtableToClass.GetWithDefault(a_vtable, nullptr) != a_class) {
                    wrong = std::format("vtable {}", a_class ? a_class->name : "null");
                }
            });
            ctx.note("vtables", std::to_string(seen));
            const bool none = vtables->vtableToClass.Contains(&seen);
            return wrong.empty() && seen == vtables->vtableToClass.size() && seen > 100 && !none
                       ? Step::pass()
                       : Step::fail(std::format("the vtables' map: {} pairs, {} by its count; {}", seen, vtables->vtableToClass.size(), wrong));
        }

        // ---- counted objects of the mod's own

        std::uint32_t g_deleted = 0;

        class OwnObject : public RE::hkReferencedObject
        {
        public:
            HK_HEAP_REDEFINE_NEW()

            explicit OwnObject(const std::uint32_t a_value)
                : value(a_value)
            {}

            ~OwnObject() override
            {
                ++g_deleted;
            }

            std::uint32_t value;
        };

        Step ownObjects(Context& ctx)
        {
            if (!hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread");
            }
            g_deleted = 0;
            {
                const auto first = RE::hkMakeReferenced<OwnObject>(42U);
                const auto second = first;
                if (first->value != 42 || referencesOf(first.get()) != 2) {
                    return Step::fail("a copied pointer doesn't count");
                }
            }
            if (g_deleted != 1) {
                return Step::fail(std::format("{} deleted after the last pointer", g_deleted));
            }
            // the engine holds one: a hinge keeps its motor's reference and never looks at a motor that is off
            auto* hinge = RE::hkpLimitedHingeConstraintData::Create();
            {
                const auto kept = RE::hkMakeReferenced<OwnObject>(7U);
                hinge->SetMotor(reinterpret_cast<RE::hkpConstraintMotor*>(kept.get()));
                if (referencesOf(kept.get()) != 2) {
                    hinge->RemoveReference();
                    return Step::fail("the engine doesn't count the object");
                }
            }
            const auto whileHeld = g_deleted;
            hinge->RemoveReference();
            ctx.note("deleted", std::format("{} while the engine held it, {} after", whileHeld, g_deleted));
            return whileHeld == 1 && g_deleted == 2 ? Step::pass() : Step::fail("the engine's last reference doesn't delete the object through its own destructor");
        }

        // ---- the memory system

        Step memorySystem(Context& ctx)
        {
            auto* system = RE::bhkMemorySystem::GetSingleton();
            if (const auto module = system ? d_common::moduleOf(*reinterpret_cast<const void* const*>(system)) : std::string(); system && module != "game") {
                return Step::skip(std::format("{} puts its own memory system in place of the game's", module));
            }
            if (!system || className(system).find("bhkMemorySystem") == std::string::npos) {
                return Step::fail("the memory system is a " + className(system));
            }
            auto* router = RE::hkMemoryRouter::GetInstancePtr();
            if (router != &system->mainRouter) {
                return Step::skip("the probe doesn't run on the thread that started Havok");
            }
            const std::array<std::pair<const void*, std::string_view>, 3> members{ {
                { &system->heap, "bhkThreadMemorySource" },
                { &system->solverAllocator, "hkSolverAllocator" },
                { &system->mainThread, "hkThreadMemory" },
            } };
            for (const auto& [member, name] : members) {
                if (const auto found = className(member); found.find(name) == std::string::npos) {
                    return Step::fail(std::format("a {} where {} should be", found, name));
                }
            }
            auto& thread = system->mainThread;
            if (router->heap != &thread || thread.memory != &system->heap || router->solver != &system->solverAllocator) {
                return Step::fail("the router, the thread's cache and the heap aren't linked");
            }
            // each small size finds a row that has room for it
            for (std::int32_t size = 16; size <= 8192; size += 16) {
                const auto row = size <= 640 ? static_cast<std::int32_t>(thread.smallSizeToRow[size / 16]) : thread.largeSizeToRow[(size - 1) / 1024];
                if (row < 0 || row >= 17 || thread.rowToSize[row] < size) {
                    return Step::fail(std::format("{} bytes go to row {}", size, row));
                }
            }
            // a freed block waits in its row, and the next one of the size gets it
            const auto row = static_cast<std::size_t>(thread.smallSizeToRow[96 / 16]);
            auto* block = RE::hkHeap::Alloc(96);
            const auto cached = thread.freeLists[row].numElements;
            RE::hkHeap::Free(block, 96);
            const auto after = thread.freeLists[row].numElements;
            const bool first = thread.freeLists[row].head == block;
            auto* again = RE::hkHeap::Alloc(96);
            RE::hkHeap::Free(again, 96);
            ctx.note("a block of 96 bytes", std::format("row {} of {} bytes, {} cached, {} when freed", row, thread.rowToSize[row], cached, after));
            if (after != cached + 1 || !first || again != block || (reinterpret_cast<std::uintptr_t>(block) & 15) != 0) {
                return Step::fail("the freed block isn't the first of its row");
            }
            return Step::pass();
        }

        /**
         * The DLL that has a_object's virtual function a_slot, or whose jump stands at its start; empty when it is the game's own.
         */
        std::string replacedBy(const void* a_object, const std::size_t a_slot)
        {
            const auto* function = static_cast<const std::uint8_t* const* const*>(a_object)[0][a_slot];
            if (const auto module = d_common::moduleOf(function); module != "game") {
                return module;
            }
            const bool isJump = function[0] == 0xE9 || (function[0] == 0xFF && function[1] == 0x25) || (function[0] == 0x48 && function[1] == 0xB8);
            return isJump ? "a mod's jump" : "";
        }

        /**
         * The heap behind the threads' caches: its numbers follow a large block. Buffout 4 and Addictol put their own allocator in
         * its place, and then its members stay zero.
         */
        Step threadHeap(Context& ctx)
        {
            auto* system = RE::bhkMemorySystem::GetSingleton();
            if (const auto module = system ? d_common::moduleOf(*reinterpret_cast<const void* const*>(system)) : std::string(); system && module != "game") {
                return Step::skip(std::format("{} puts its own memory system in place of the game's", module));
            }
            if (!system || className(&system->heap).find("bhkThreadMemorySource") == std::string::npos) {
                return Step::fail("no bhkThreadMemorySource in the memory system");
            }
            if (const auto mod = replacedBy(&system->heap, 1); !mod.empty()) {
                ctx.note("BlockAlloc", mod);
                return system->heap.heapBegin ? Step::fail("a mod's allocator, but the game's heap was made") : Step::skip("a mod's allocator is in place of the heap");
            }
            // a large block comes from the heap itself, whose numbers go up by it
            constexpr std::int32_t LARGE = 0x400000;
            RE::hkMemoryAllocator::MemoryStatistics before;
            RE::hkMemoryAllocator::MemoryStatistics during;
            const auto usedBefore = system->heap.allocated;
            system->heap.GetMemoryStatistics(before);
            auto* large = static_cast<std::byte*>(RE::hkHeap::Alloc(LARGE));
            const auto used = system->heap.allocated;
            system->heap.GetMemoryStatistics(during);
            const bool inside = large >= system->heap.heapBegin && large + LARGE <= system->heap.heapEnd;
            RE::hkHeap::Free(large, LARGE);
            ctx.note("the heap",
                std::format("{} MB of addresses, {} KB in use, {} KB with 4 MB more, {} KB after; {} blocks, {} rows; statistics {} and {}",
                    system->heap.heapSize >> 20,
                    usedBefore >> 10,
                    used >> 10,
                    system->heap.allocated >> 10,
                    system->heap.numBlocks,
                    system->heap.numRows,
                    before.inUse,
                    during.inUse));
            if (!inside || (reinterpret_cast<std::uintptr_t>(system->heap.heapBegin) & 0x3FFFF) != 0) {
                return Step::fail("the block isn't between the heap's ends");
            }
            // other threads use the heap too
            constexpr std::int32_t SLACK = 0x200000;
            return used - usedBefore > LARGE - SLACK && used - system->heap.allocated > LARGE - SLACK ? Step::pass() : Step::fail("the heap's count doesn't follow the block");
        }

        // ---- a skeleton's pose

        const RE::hkaSkeleton* playerSkeleton()
        {
            RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player->GetAnimationGraphManagerImpl(manager) || !manager) {
                return nullptr;
            }
            for (const auto& graph : manager->graph) {
                const auto* setup = graph ? graph->character.setup.get() : nullptr;
                const auto* skeleton = setup ? setup->animationSkeleton.get() : nullptr;
                if (skeleton && skeleton->bones.size() > 10) {
                    return skeleton;
                }
            }
            return nullptr;
        }

        bool isNearly(const RE::hkQsTransformf& a_left, const RE::hkQsTransformf& a_right, const float a_epsilon)
        {
            const auto& l = a_left.rotation.vec;
            const auto& r = a_right.rotation.vec;
            const float dot = l.x * r.x + l.y * r.y + l.z * r.z + l.w * r.w;
            return lengthOf(minus(a_left.translation, a_right.translation)) < a_epsilon && std::fabs(dot) > 0.999F;
        }

        /**
         * A point turned by a quaternion.
         */
        RE::hkVector4f turned(const RE::hkQuaternionf& a_rotation, const RE::hkVector4f& a_point)
        {
            const auto& q = a_rotation.vec;
            const RE::hkVector4f t{ 2.0F * (q.y * a_point.z - q.z * a_point.y), 2.0F * (q.z * a_point.x - q.x * a_point.z), 2.0F * (q.x * a_point.y - q.y * a_point.x) };
            return { a_point.x + q.w * t.x + q.y * t.z - q.z * t.y, a_point.y + q.w * t.y + q.z * t.x - q.x * t.z, a_point.z + q.w * t.z + q.x * t.y - q.y * t.x };
        }

        Step pose(Context& ctx)
        {
            const auto* skeleton = playerSkeleton();
            if (!skeleton || !hasHavokHeap()) {
                return Step::skip("the player has no graph with a skeleton");
            }
            const auto count = skeleton->bones.size();
            const auto* parents = skeleton->parentIndices.data();
            ctx.note("skeleton", std::format("{}, {} bones", skeleton->name.data(), count));
            RE::hkaPose posed(skeleton);
            const auto& local = posed.GetSyncedPoseLocalSpace();
            const auto& model = posed.GetSyncedPoseModelSpace();
            if (local.size() != count || model.size() != count) {
                return Step::fail("the pose has another number of bones");
            }
            std::vector<RE::hkQsTransformf> whole(count);
            RE::hkaSkeletonUtils::TransformLocalPoseToModelPose(count, parents, skeleton->referencePose.data(), whole.data());
            for (std::int32_t i = 0; i < count; ++i) {
                if (!isNearly(local[i], skeleton->referencePose[i], 0.001F) || !isNearly(model[i], whole[i], 0.01F)) {
                    return Step::fail(std::format("bone {} isn't where the reference pose has it", i));
                }
                // by hand: the parent's rotation turns the bone's place, where nothing is scaled
                const auto parent = parents[i];
                const auto& scale = parent >= 0 ? model[parent].scale : model[i].scale;
                if (parent >= 0 && isNear(scale.x, 1.0F) && isNear(scale.y, 1.0F) && isNear(scale.z, 1.0F)) {
                    const auto offset = turned(model[parent].rotation, local[i].translation);
                    if (lengthOf(minus(minus(model[i].translation, model[parent].translation), offset)) > 0.01F) {
                        return Step::fail(std::format("bone {} isn't at its place on its parent", i));
                    }
                }
            }
            // the skeleton's tree, by the functions and by the parents
            std::int32_t deepest = 0;
            std::int32_t depth = 0;
            for (std::int32_t i = 0; i < count; ++i) {
                std::int32_t steps = 0;
                for (std::int32_t bone = i; parents[bone] >= 0; bone = parents[bone]) {
                    ++steps;
                }
                if (steps > depth) {
                    deepest = i;
                    depth = steps;
                }
            }
            std::int32_t middle = deepest;
            for (std::int32_t i = 0; i < depth / 2; ++i) {
                middle = parents[middle];
            }
            const auto isUnder = [&](std::int32_t a_bone) {
                for (; a_bone >= 0; a_bone = parents[a_bone]) {
                    if (a_bone == middle) {
                        return true;
                    }
                }
                return false;
            };
            RE::hkArray<std::int16_t> chain;
            RE::hkArray<std::int16_t> below;
            RE::hkArray<std::int16_t> above;
            const bool linked = RE::hkaSkeletonUtils::GetBoneChain(*skeleton, static_cast<std::int16_t>(middle), static_cast<std::int16_t>(deepest), chain);
            RE::hkaSkeletonUtils::GetDescendants(*skeleton, static_cast<std::int16_t>(middle), below);
            RE::hkaSkeletonUtils::GetAncestors(*skeleton, static_cast<std::int16_t>(deepest), above);
            std::int32_t under = -1;
            for (std::int32_t i = 0; i < count; ++i) {
                under += isUnder(i) ? 1 : 0;
            }
            const bool chainRight = linked && chain.size() == depth / 2 + 1 && chain[0] == middle && chain[chain.size() - 1] == deepest;
            const bool belowRight = below.size() == under && std::ranges::all_of(below, [&](const auto a_bone) {
                return a_bone != middle && isUnder(a_bone);
            });
            const bool aboveRight = above.size() == depth && above[0] == parents[deepest] && parents[above[above.size() - 1]] < 0;
            ctx.note("the tree",
                std::format("bone {} is {} deep; {} in the chain from bone {}, {} below that ({} by the parents), {} above",
                    deepest,
                    depth,
                    chain.size(),
                    middle,
                    below.size(),
                    under,
                    above.size()));
            chain.clear_and_deallocate();
            below.clear_and_deallocate();
            above.clear_and_deallocate();
            if (!chainRight || !belowRight || !aboveRight) {
                return Step::fail("a chain, the descendants or the ancestors aren't those of the parents");
            }
            // a bone moved by 10: its children go with it, or stay
            std::string wrong;
            for (const bool propagate : { true, false }) {
                posed.SetToReferencePose();
                (void)posed.GetSyncedPoseModelSpace();
                posed.AccessBoneModelSpace(middle, propagate).translation.z += 10.0F;
                (void)posed.GetSyncedPoseLocalSpace();
                const auto& moved = posed.GetSyncedPoseModelSpace();
                for (std::int32_t i = 0; i < count; ++i) {
                    auto expected = whole[i];
                    expected.translation.z += i == middle || (propagate && isUnder(i)) ? 10.0F : 0.0F;
                    if (!isNearly(moved[i], expected, 0.02F)) {
                        wrong = std::format("bone {} after bone {} moved, with its children {}", i, middle, propagate);
                    }
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            // whole poses put in: in the skeleton's space with everything 3 higher, and the reference pose in the parents'
            RE::hkArray<RE::hkQsTransformf> given;
            for (const auto& bone : whole) {
                given.push_back(bone);
                given[given.size() - 1].translation.z += 3.0F;
            }
            posed.SetPoseModelSpace(given);
            const auto& raised = posed.GetSyncedPoseLocalSpace();
            for (std::int32_t i = 0; i < count; ++i) {
                auto expected = skeleton->referencePose[i];
                expected.translation.z += parents[i] < 0 ? 3.0F : 0.0F;
                if (!isNearly(raised[i], expected, 0.02F)) {
                    wrong = std::format("bone {} on its parent after the whole pose went up", i);
                }
            }
            RE::hkaSkeletonUtils::TransformModelPoseToLocalPose(count, parents, whole.data(), given.data());
            posed.SetPoseLocalSpace(given);
            // one bone moved on its parent takes what hangs on it along, and nothing else
            posed.AccessBoneLocalSpace(middle).translation = whole[0].translation;
            const auto& hung = posed.GetSyncedPoseModelSpace();
            for (std::int32_t i = 0; i < count; ++i) {
                if (!isNearly(given[i], skeleton->referencePose[i], 0.02F) || (!isUnder(i) && !isNearly(hung[i], whole[i], 0.02F))) {
                    wrong = std::format("bone {} after the reference pose was put back", i);
                }
            }
            const auto shift = minus(hung[middle].translation, whole[middle].translation);
            for (std::int32_t i = 0; i < count; ++i) {
                if (isUnder(i) && lengthOf(minus(minus(hung[i].translation, whole[i].translation), shift)) > 0.02F) {
                    wrong = std::format("bone {} doesn't follow bone {} moved on its parent", i, middle);
                }
            }
            given.clear_and_deallocate();
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            // to the world and back, and half way between two poses
            RE::hkQsTransformf world{ { 100.0F, 50.0F, -20.0F }, {}, { 1.0F, 1.0F, 1.0F, 1.0F } };
            world.rotation.vec = { 0.0F, 0.0F, std::sqrt(0.5F), std::sqrt(0.5F) };
            std::vector<RE::hkQsTransformf> inWorld(count);
            std::vector<RE::hkQsTransformf> back(count);
            std::vector<RE::hkQsTransformf> backLocal(count);
            RE::hkaSkeletonUtils::TransformModelPoseToWorldPose(count, world, whole.data(), inWorld.data());
            RE::hkaSkeletonUtils::TransformWorldPoseToModelPose(count, world, inWorld.data(), back.data());
            RE::hkaSkeletonUtils::TransformWorldPoseToLocalPose(count, parents, world, inWorld.data(), backLocal.data());
            RE::hkQsTransformf single{};
            RE::hkaSkeletonUtils::TransformLocalBoneToModelBone(deepest, parents, skeleton->referencePose.data(), single);
            auto shifted = whole;
            for (auto& bone : shifted) {
                bone.translation.x += 4.0F;
            }
            std::vector<RE::hkQsTransformf> half(count);
            RE::hkaSkeletonUtils::BlendPoses(static_cast<std::uint32_t>(count), whole.data(), shifted.data(), 0.5F, half.data());
            for (std::int32_t i = 0; i < count; ++i) {
                auto expected = whole[i].translation;
                expected.x += 2.0F;
                const auto place = turned(world.rotation, whole[i].translation);
                if (!isNearly(back[i], whole[i], 0.05F) || !isNearly(backLocal[i], skeleton->referencePose[i], 0.05F) || lengthOf(minus(half[i].translation, expected)) > 0.01F ||
                    lengthOf(minus(minus(inWorld[i].translation, world.translation), place)) > 0.05F) {
                    return Step::fail(std::format("bone {} isn't back from the world, or not half way between the poses", i));
                }
            }
            return isNearly(single, whole[deepest], 0.01F) ? Step::pass() : Step::fail("one bone alone gets another place than in the whole pose");
        }

        // ---- distances and rays on bare vertices

        Step gsk(Context& ctx)
        {
            // a cube of side 1 around the origin
            alignas(16) std::array<RE::hkcdVertex, 8> cube;
            for (std::uint32_t i = 0; i < cube.size(); ++i) {
                cube[i].x = (i & 1) != 0 ? 0.5F : -0.5F;
                cube[i].y = (i & 2) != 0 ? 0.5F : -0.5F;
                cube[i].z = (i & 4) != 0 ? 0.5F : -0.5F;
                cube[i].w = std::bit_cast<float>(0x3F000000 | i);
            }
            constexpr auto COUNT = 8;
            using Status = RE::hkcdGsk::Status;
            RE::hkcdGsk::ClosestPointInput input;
            RE::hkcdGsk::ClosestPointOutput output{};
            RE::hkcdGsk::Cache cache;
            input.aFromB.translation = { 3.0F, 0.2F, 0.1F, 0.0F };
            const auto apart = RE::hkcdGsk::GetClosestPoint(cube.data(), COUNT, cube.data(), COUNT, input, cache, output);
            ctx.note("3 apart",
                std::format("status {}, distance {:.4f}, normal {:.3f} {:.3f} {:.3f}, point {:.3f} {:.3f} {:.3f}, cache of {} and {} vertices",
                    std::to_underlying(apart),
                    output.distance.x,
                    output.normalInA.x,
                    output.normalInA.y,
                    output.normalInA.z,
                    output.pointOnA.x,
                    output.pointOnA.y,
                    output.pointOnA.z,
                    cache.GetNumVerticesA(),
                    cache.GetNumVerticesB()));
            if (apart != Status::kApart || !isNear(output.distance.x, 2.0F) || !isNear(output.normalInA.x, -1.0F) || !isNear(output.pointOnA.x, 0.5F) ||
                cache.GetNumVerticesA() < 1 || cache.GetNumVerticesB() < 1) {
                return Step::fail("the cubes aren't 2 apart along x");
            }
            RE::hkcdGsk::ClosestPointOutput cached{};
            if (RE::hkcdGsk::GetClosestPoint(cube.data(), COUNT, cube.data(), COUNT, input, cache, cached) != Status::kApart || !isNear(cached.distance.x, 2.0F)) {
                return Step::fail("the cache gives another distance");
            }
            input.tolerance = { 1.0F, 1.0F, 1.0F, 1.0F };
            RE::hkcdGsk::Cache fresh;
            const auto tooFar = RE::hkcdGsk::GetClosestPoint(cube.data(), COUNT, cube.data(), COUNT, input, fresh, cached);
            input.tolerance = { 100.0F, 100.0F, 100.0F, 100.0F };
            input.aFromB.translation = { 0.9F, 0.0F, 0.0F, 0.0F };
            RE::hkcdGsk::Cache deep;
            const auto inside = RE::hkcdGsk::GetClosestPoint(cube.data(), COUNT, cube.data(), COUNT, input, deep, output);
            ctx.note("past the tolerance, and 0.1 into each other",
                std::format("status {}; status {}, distance {:.4f}", std::to_underlying(tooFar), std::to_underlying(inside), output.distance.x));
            if (tooFar != Status::kTooFar || (inside != Status::kPenetrating && inside != Status::kPenetratingRoughly) || !isNear(output.distance.x, -0.1F, 0.01F)) {
                return Step::fail("the statuses of far and touching cubes are wrong");
            }
            RE::hkcdGsk::RayCastOutput hit;
            const bool met = RE::hkcdGsk::RayCast(cube.data(), COUNT, { { -3.0F, 0.1F, 0.2F }, { 6.0F, 0.0F, 0.0F } }, hit);
            RE::hkcdGsk::RayCastOutput missed;
            const bool past = RE::hkcdGsk::RayCast(cube.data(), COUNT, { { -3.0F, 2.0F, 0.2F }, { 6.0F, 0.0F, 0.0F } }, missed);
            RE::hkcdGsk::RayCastOutput rounded;
            const bool metRound = RE::hkcdGsk::RayCast(cube.data(), COUNT, { { -3.0F, 0.1F, 0.2F }, { 6.0F, 0.0F, 0.0F }, 0.5F }, rounded);
            ctx.note("rays", std::format("at {:.4f}, normal {:.3f}; past it {}; with a radius of 0.5 at {:.4f}", hit.fraction.x, hit.normal.x, past, rounded.fraction.x));
            if (!met || !isNear(hit.fraction.x, 2.5F / 6.0F, 0.002F) || !isNear(hit.normal.x, -1.0F, 0.01F) || past) {
                return Step::fail("the ray doesn't meet the cube's side");
            }
            return metRound && isNear(rounded.fraction.x, 2.0F / 6.0F, 0.002F) ? Step::pass() : Step::fail("the ray doesn't take the radius");
        }

        // ---- saving and loading

        /**
         * A stream of the probe's own that keeps what the engine writes.
         */
        class MemoryWriter : public RE::hkStreamWriter
        {
        public:
            HK_HEAP_REDEFINE_NEW()

            RE::hkBool IsOk() const override
            {
                return true;
            }

            std::int32_t Write(const void* a_buffer, const std::int32_t a_bytes) override
            {
                const auto* from = static_cast<const char*>(a_buffer);
                bytes.insert(bytes.end(), from, from + a_bytes);
                return a_bytes;
            }

            std::vector<char> bytes;
        };

        class MemoryReader : public RE::hkSeekableStreamReader
        {
        public:
            HK_HEAP_REDEFINE_NEW()

            explicit MemoryReader(std::vector<char> a_bytes)
                : bytes(std::move(a_bytes))
            {}

            RE::hkBool IsOk() const override
            {
                return ok;
            }

            std::int32_t Read(void* a_buffer, const std::int32_t a_bytes) override
            {
                const auto left = static_cast<std::int32_t>(bytes.size()) - at;
                const auto count = (std::min)(a_bytes, left);
                std::memcpy(a_buffer, bytes.data() + at, static_cast<std::size_t>(count));
                at += count;
                ok = count == a_bytes;
                return count;
            }

            std::int32_t Peek(void* a_buffer, const std::int32_t a_bytes) override
            {
                const auto place = at;
                const auto count = Read(a_buffer, a_bytes);
                at = place;
                ok = true;
                return count;
            }

            RE::hkResult Seek(const std::int32_t a_offset, const SeekWhence a_whence) override
            {
                const auto size = static_cast<std::int32_t>(bytes.size());
                const auto place = a_offset + (a_whence == SeekWhence::kSet ? 0 : a_whence == SeekWhence::kCur ? at : size);
                if (place < 0 || place > size) {
                    return { RE::hkResultEnum::kFailure };
                }
                at = place;
                ok = true;
                return { RE::hkResultEnum::kSuccess };
            }

            std::int32_t Tell() const override
            {
                return at;
            }

            std::vector<char> bytes;
            std::int32_t at = 0;
            bool ok = true;
        };

        /**
         * What a loaded resource holds, against the hinge that was saved. Empty when all is right.
         */
        std::string judgeLoaded(const RE::hkResource* a_resource)
        {
            constexpr auto CLASS = "hkpLimitedHingeConstraintData";
            if (!a_resource) {
                return "nothing was loaded";
            }
            const auto* contents = callSlot<const char*>(a_resource, 8);
            if (!contents || std::strcmp(contents, CLASS) != 0) {
                return std::format("a {} was loaded", contents ? contents : "null");
            }
            const auto* hinge = static_cast<const RE::hkpLimitedHingeConstraintData*>(callSlot<const void*>(a_resource, 7, CLASS, RE::hkTypeInfoRegistry::GetSingleton()));
            if (!hinge || className(hinge).find(CLASS) == std::string::npos) {
                return "the contents are a " + className(hinge);
            }
            const auto* motor = static_cast<const RE::hkpPositionConstraintMotor*>(hinge->motor);
            if (!isNear(hinge->minAngle, -0.25F) || !isNear(hinge->maxAngle, 0.75F) || !isNear(hinge->transformB[3].x, 1.5F)) {
                return "the hinge's numbers didn't come back";
            }
            return motor && className(motor).find("hkpPositionConstraintMotor") != std::string::npos && isNear(motor->maxForce, 123.0F)
                       ? std::string()
                       : "the hinge's motor is a " + className(motor);
        }

        Step serialize(Context& ctx)
        {
            const auto* names = RE::hkDefaultClassNameRegistry::GetSingleton();
            const auto* hingeClass = names ? callSlot<const RE::hkClass*>(names, 5, "hkpLimitedHingeConstraintData") : nullptr;
            if (!hingeClass || !hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread, or no class for a hinge");
            }
            if (hingeClass->objectSize != static_cast<std::int32_t>(sizeof(RE::hkpLimitedHingeConstraintData))) {
                return Step::fail(std::format("the engine's size of the class is {:#x}", hingeClass->objectSize));
            }
            using Util = RE::hkSerializeUtil;
            auto* motor = RE::hkpPositionConstraintMotor::Create(123.0F);
            auto* hinge = RE::hkpLimitedHingeConstraintData::Create();
            const RE::hkVector4f x{ 1.0F, 0.0F, 0.0F };
            const RE::hkVector4f y{ 0.0F, 1.0F, 0.0F };
            hinge->SetInBodySpace({}, { 1.5F, 0.0F, 0.0F }, y, y, x, x);
            hinge->SetLimits(-0.25F, 0.75F);
            hinge->SetMotor(motor);
            motor->RemoveReference();
            const auto binary = RE::hkMakeReferenced<MemoryWriter>();
            const auto text = RE::hkMakeReferenced<MemoryWriter>();
            const auto saved = Util::Save(hinge, *hingeClass, binary.get());
            const auto savedText = Util::Save(hinge, *hingeClass, text.get(), Util::SaveFlag::kText);
            hinge->RemoveReference();
            const std::string xml(text->bytes.begin(), text->bytes.end());
            ctx.note("saved", std::format("{} bytes, {} as text", binary->bytes.size(), xml.size()));
            if (saved != RE::hkResultEnum::kSuccess || savedText != RE::hkResultEnum::kSuccess || binary->bytes.empty()) {
                return Step::fail("Save fails");
            }
            if (xml.find("<?xml") == std::string::npos || xml.find("hkpLimitedHingeConstraintData") == std::string::npos) {
                return Step::fail("the text isn't XML with the hinge's class");
            }
            // from memory, by a stream of the probe's own, and in one block
            std::string wrong;
            const auto load = [&](const std::string_view a_how, RE::hkResource* a_resource, const Util::ErrorDetails& a_error) {
                const auto judged = judgeLoaded(a_resource);
                ctx.note(std::format("loaded {}", a_how), std::format("{}, error {}", className(a_resource), std::to_underlying(a_error.id.get())));
                if (!judged.empty()) {
                    wrong = std::format("{}: {}", a_how, judged);
                }
                if (a_resource) {
                    a_resource->RemoveReference();
                }
            };
            {
                Util::ErrorDetails error;
                load("from memory", Util::LoadOnHeap(binary->bytes.data(), static_cast<std::int32_t>(binary->bytes.size()), &error), error);
            }
            {
                Util::ErrorDetails error;
                const auto reader = RE::hkMakeReferenced<MemoryReader>(binary->bytes);
                load("by a stream", Util::LoadOnHeap(reader.get(), &error), error);
            }
            {
                Util::ErrorDetails error;
                const auto reader = RE::hkMakeReferenced<MemoryReader>(text->bytes);
                load("from the text", Util::LoadOnHeap(reader.get(), &error), error);
            }
            {
                Util::ErrorDetails error;
                const auto reader = RE::hkMakeReferenced<MemoryReader>(binary->bytes);
                load("in one block", Util::Load(reader.get(), &error), error);
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            const std::array<char, 64> garbage{ 'n', 'o', 't', ' ', 'H', 'a', 'v', 'o', 'k' };
            Util::ErrorDetails error;
            const auto* none = Util::LoadOnHeap(garbage.data(), static_cast<std::int32_t>(garbage.size()), &error);
            ctx.note("garbage", std::format("error {}: {}", std::to_underlying(error.id.get()), error.message.data() ? error.message.data() : ""));
            return !none && error.id != Util::ErrorDetails::ErrorID::kNone ? Step::pass() : Step::fail("garbage loads without an error");
        }

        REBENCH_PROBE("R28", "havok-arrays", Safety::Safe, { .kind = Kind::Call, .description = "Arrays of the container, the temp and an own allocator, and on the stack" },
            arrays);
        REBENCH_PROBE("R28", "havok-bits-floats", Safety::Safe, { .kind = Kind::Call, .description = "Bit fields on the heap, on the stack and from an offset; the packed floats" },
            bitsAndFloats);
        REBENCH_PROBE("R28", "havok-registries", Safety::Safe, { .kind = Kind::Call, .description = "Havok's registries, each pair of their maps against their own lookup" },
            registries);
        REBENCH_PROBE("R28", "havok-own-object", Safety::Mutating, { .kind = Kind::Call, .description = "A counted object of the probe's own that the engine deletes" },
            ownObjects);
        REBENCH_PROBE("R28", "havok-memory-system", Safety::Mutating,
            { .kind = Kind::Call, .description = "The game's Havok memory: its parts, a block in the thread's cache, one of the heap" }, memorySystem);
        REBENCH_PROBE("R28", "havok-pose", Safety::Safe,
            { .kind = Kind::Call, .needs = { "world" }, .description = "A pose of the player's skeleton in both spaces, moved, blended, and its tree of bones" }, pose);
        REBENCH_PROBE("R28", "havok-gsk", Safety::Safe, { .kind = Kind::Call, .description = "Distance, overlap and rays on a cube's bare vertices" }, gsk);
        REBENCH_PROBE("R28", "havok-heap", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .description = "bhkThreadMemorySource: a 4 MB block lies between the heap's ends, and the bytes in use go up and down by it",
            },
            threadHeap);

        REBENCH_PROBE("R28", "havok-serialize", Safety::Mutating, { .kind = Kind::Call, .description = "A hinge with its motor saved as binary and text, loaded four ways" },
            serialize);
    }
}
