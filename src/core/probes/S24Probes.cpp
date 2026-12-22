// Slice S24: extra data and inventory. The probes check the engine's ExtraDataList functions against the extra each one
// makes or reads, found by its type and named by its RTTI, and the new Extra* layouts against those engine functions.
// What they change is their own: a placed bobby pin, a dropped misc item, a weapon the player had none of.

#include "core/common/CommonUtils.h"
#include "core/game/Inventory.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

#include <cmath>
#include <cstring>
#include <map>

namespace re_bench::probe
{
    namespace
    {
        using Type = RE::EXTRA_DATA_TYPE;

        constexpr std::uint32_t BOBBY_PIN = 0xA;
        constexpr std::uint32_t STIMPAK = 0x23736;

        /**
         * The class each new extra type has, by the RTTI of the object the engine keeps.
         */
        const std::map<Type, const char*>& expectedClasses()
        {
            static const std::map<Type, const char*> classes{
                { Type::kAction, "ExtraAction" },
                { Type::kAshpileRef, "ExtraAshPileRef" },
                { Type::kAttachRef, "ExtraAttachRef" },
                { Type::kAttachRefChildren, "ExtraAttachRefChildren" },
                { Type::kBadPosition, "ExtraBadPosition" },
                { Type::kCount, "ExtraCount" },
                { Type::kCreatureAwakeSound, "ExtraCreatureAwakeSound" },
                { Type::kDecalGroup, "ExtraDecalGroup" },
                { Type::kCellDetachTime, "ExtraDetachTime" },
                { Type::kDroppedItemList, "ExtraDroppedItemList" },
                { Type::kEncounterZone, "ExtraEncounterZone" },
                { Type::kFollower, "ExtraFollower" },
                { Type::kHeadTrackTarget, "ExtraHeadingTarget" },
                { Type::kItemDropper, "ExtraItemDropper" },
                { Type::kLevCreaMod, "ExtraLevCreaModifier" },
                { Type::kModRank, "ExtraModRank" },
                { Type::kMultiboundRef, "ExtraMultiBoundRef" },
                { Type::kObjectHealth, "ExtraObjectHealth" },
                { Type::kOwnership, "ExtraOwnership" },
                { Type::kPackage, "ExtraPackage" },
                { Type::kPersistentCell, "ExtraPersistentCell" },
                { Type::kPlayerCrimeList, "ExtraPlayerCrimeList" },
                { Type::kSound, "ExtraSound" },
                { Type::kStartingPosition, "ExtraStartingPosition" },
                { Type::kTimeLeft, "ExtraTimeLeft" },
                { Type::kKeywords, "ExtraKeywords" },
            };
            return classes;
        }

        /**
         * Whether the extra's RTTI names the class its type stands for; empty when it does, else what is wrong.
         */
        std::string checkClass(const RE::BSExtraData* extra, Type type)
        {
            const auto name = re::rttiName(extra);
            if (!name) {
                return std::format("type {:#x}: no RTTI", std::to_underlying(type));
            }
            const auto& classes = expectedClasses();
            const auto expected = classes.find(type);
            if (expected != classes.end() && name->name != std::format("RE::{}", expected->second) && name->name != expected->second) {
                return std::format("type {:#x} is {}, not {}", std::to_underlying(type), name->name, expected->second);
            }
            return {};
        }

        /**
         * Checks every extra on a list for the types the slice declares; counts what it saw in seen.
         */
        std::string checkList(RE::ExtraDataList& list, std::map<Type, int>& seen)
        {
            const auto& classes = expectedClasses();
            for (const auto& [type, name] : classes) {
                const auto* extra = list.GetByType(type);
                if (!extra) {
                    continue;
                }
                ++seen[type];
                if (extra->GetExtraType() != type) {
                    return std::format("GetByType({:#x}) gave an extra of type {:#x}", std::to_underlying(type), std::to_underlying(extra->GetExtraType()));
                }
                if (auto wrong = checkClass(extra, type); !wrong.empty()) {
                    return wrong;
                }
            }
            return {};
        }

        bool sameFloat(float a, float b)
        {
            return std::abs(a - b) < 0.001f;
        }

        /**
         * A keyword the bobby pin's base doesn't have.
         */
        RE::BGSKeyword* anyKeyword()
        {
            auto& keywords = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSKeyword>();
            return keywords.empty() ? nullptr : keywords[keywords.size() / 2];
        }

        /**
         * ExtraKeywords' entry for a keyword, read as the engine keeps it: 16-byte {keyword, removed} pairs from +0x18,
         * the count at +0x28. Null without one.
         */
        const std::byte* keywordEntry(const RE::BSExtraData* extra, const RE::BGSKeyword* keyword)
        {
            const auto* base = reinterpret_cast<const std::byte*>(extra);
            const auto* data = *reinterpret_cast<const std::byte* const*>(base + 0x18);
            const auto count = *reinterpret_cast<const std::uint32_t*>(base + 0x28);
            for (std::uint32_t i = 0; i < count; ++i) {
                if (*reinterpret_cast<const RE::BGSKeyword* const*>(data + i * 0x10) == keyword) {
                    return data + i * 0x10;
                }
            }
            return nullptr;
        }

        /**
         * ExtraDataList's getters against the extras they read, found by type and read through the new layouts; without
         * the extra, against the getter's default. Every getter is called, extra or not.
         */
        std::string compareGetters(RE::ExtraDataList& list)
        {
            const auto* handles = list.GetByType<RE::ExtraReferenceHandles>();
            if (list.GetOriginalReferenceHandle() != (handles ? handles->originalRef : RE::ObjectRefHandle()) ||
                list.GetContainerReferenceHandle() != (handles ? handles->containerRef : RE::ObjectRefHandle())) {
                return "GetOriginal/ContainerReferenceHandle differ from ExtraReferenceHandles";
            }
            const auto* package = list.GetByType<RE::ExtraPackage>();
            if (list.GetPackageExtra() != (package ? package->package : nullptr) || (package && list.GetPackageExtraTarget() != package->target)) {
                return "GetPackageExtra/Target differ from ExtraPackage's fields";
            }
            if (!package) {
                [[maybe_unused]] const auto target = list.GetPackageExtraTarget();
            }
            const auto* teleport = list.GetByType<RE::ExtraTeleport>();
            if (list.GetTeleport() != (teleport ? teleport->teleportData : nullptr)) {
                return "GetTeleport differs from ExtraTeleport";
            }
            const auto* cell = list.GetByType<RE::ExtraPersistentCell>();
            if (list.GetPersistentCell() != (cell ? cell->persistentCell : nullptr)) {
                return "GetPersistentCell differs from ExtraPersistentCell";
            }
            const auto* owner = list.GetByType<RE::ExtraOwnership>();
            const bool ownerRef = list.HasOwnerRef();
            const bool noCrime = list.GetOwnedNoCrime();
            auto* ownerForm = list.GetOwner();
            auto* ownerActor = list.GetOwnerAsRef();
            if (!owner && (ownerRef || noCrime || ownerForm || ownerActor)) {
                return "an owner getter answers without ExtraOwnership";
            }
            if (owner && (ownerRef != (owner->ownerRefID != 0) || noCrime != owner->noCrime || (owner->ownerRefID == 0 && (ownerForm != owner->owner || ownerActor)))) {
                return "ExtraDataList's owner getters differ from ExtraOwnership";
            }
            const auto* ash = list.GetByType<RE::ExtraAshPileRef>();
            if (list.GetAshPileRef() != (ash ? ash->ashPileRef : RE::ObjectRefHandle())) {
                return "GetAshPileRef differs from ExtraAshPileRef";
            }
            const auto* dropper = list.GetByType<RE::ExtraItemDropper>();
            if (list.GetItemDropper() != (dropper ? dropper->dropper : RE::ObjectRefHandle())) {
                return "GetItemDropper differs from ExtraItemDropper";
            }
            const auto* health = list.GetByType<RE::ExtraObjectHealth>();
            if (!sameFloat(list.GetObjectHealth(), health ? health->health : -1.0f)) {
                return "GetObjectHealth differs from ExtraObjectHealth";
            }
            const auto* detach = list.GetByType<RE::ExtraDetachTime>();
            if (list.GetDetachTime() != (detach ? detach->detachTime : 0)) {
                return "GetDetachTime differs from ExtraDetachTime";
            }
            const auto* bound = list.GetByType<RE::ExtraMultiBoundRef>();
            if (list.GetMultiBoundRef() != (bound ? bound->multiBoundRef : nullptr)) {
                return "GetMultiBoundRef differs from ExtraMultiBoundRef";
            }
            const auto* action = list.GetByType<RE::ExtraAction>();
            const std::uint32_t flags = action ? action->actionFlags : 1;
            if (flags != 0 && !list.GetAction(flags)) {
                return "GetAction differs from ExtraAction's flags";
            }
            const auto* rank = list.GetByType<RE::ExtraModRank>();
            if (list.GetModRank() != (rank ? rank->rank : -1)) {
                return "GetModRank differs from ExtraModRank";
            }
            return {};
        }

        /**
         * A stand-in for an object the engine only keeps the address of: ExtraPlayerCrimeList stores and compares the
         * pointer, and its destructor frees the nodes without reading what they hold.
         */
        alignas(16) std::byte crimeStandIn[0x100]{};

        /**
         * The setters that need an object of their own (a crime, a decal group, follower and link targets, sounds) and the
         * getters of the extras they make, on the placed pin's list.
         */
        std::string setAndGetMore(Context& ctx, RE::TESObjectREFR& pin, RE::ExtraDataList& list)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();

            // sound: SetSound makes ExtraSound, GetSound copies its handle out; soundID -1 removes it
            RE::BSSoundHandle sound;
            sound.soundID = 0x7FFF1234;
            sound.assumeSuccess = true;
            list.SetSound(sound);
            RE::BSSoundHandle read;
            const auto* soundExtra = list.GetByType<RE::ExtraSound>();
            if (!list.GetSound(read) || read.soundID != sound.soundID || !read.assumeSuccess || !soundExtra || soundExtra->sound.soundID != sound.soundID) {
                return "SetSound then GetSound don't give the handle back";
            }
            list.SetSound(RE::BSSoundHandle{});
            if (list.HasType(Type::kSound)) {
                return "SetSound(soundID -1) left ExtraSound";
            }

            // the awake sound: copied in, copied out
            RE::BGSAwakeSoundData awake;
            awake.sound.soundID = 0x7FFF4321;
            awake.soundFormID = 0x1234;
            awake.volume = 0.5f;
            awake.state = RE::BGSAwakeSoundData::State::kPaused;
            list.SetCreatureAwakeSound(&awake);
            RE::BGSAwakeSoundData awakeRead;
            const auto* awakeExtra = list.GetByType<RE::ExtraCreatureAwakeSound>();
            if (!list.GetCreatureAwakeSound(awakeRead) || awakeRead.sound.soundID != 0x7FFF4321 || awakeRead.soundFormID != 0x1234 || !sameFloat(awakeRead.volume, 0.5f) ||
                awakeRead.state != RE::BGSAwakeSoundData::State::kPaused || !awakeExtra || awakeExtra->soundFormID != 0x1234 || awakeExtra->state != 1) {
                return "SetCreatureAwakeSound then GetCreatureAwakeSound don't give the data back";
            }
            list.SetCreatureAwakeSound(nullptr);
            if (list.HasType(Type::kCreatureAwakeSound)) {
                return "SetCreatureAwakeSound(null) left the extra";
            }

            // crimes: the list keeps the pointer once
            auto* crime = reinterpret_cast<RE::Crime*>(crimeStandIn);
            list.AddToPlayerCrimeList(crime, 0.0f);
            list.AddToPlayerCrimeList(crime, 0.0f);
            const auto* crimes = list.GetPlayerCrimeList();
            const auto* crimeExtra = list.GetByType<RE::ExtraPlayerCrimeList>();
            const bool sameList = crimes && crimeExtra && crimes == crimeExtra->crimes;

            struct CrimeNode
            {
                RE::Crime* crime;
                const CrimeNode* next;
            };

            int listed = 0;
            for (const auto* node = sameList ? reinterpret_cast<const CrimeNode*>(crimes) : nullptr; node; node = node->next) {
                listed += node->crime == crime ? 1 : 0;
            }
            // the stand-in leaves the pin's list before anything else can read it
            list.RemoveExtra(Type::kPlayerCrimeList);
            if (list.HasType(Type::kPlayerCrimeList)) {
                return "ExtraPlayerCrimeList is still there after RemoveExtra";
            }
            if (!sameList) {
                return "GetPlayerCrimeList isn't ExtraPlayerCrimeList's list";
            }
            if (listed != 1) {
                return std::format("the crime is listed {} times after two adds", listed);
            }

            // followers: the engine refuses the player's handle; any other handle is stored as it is (the pin's own here)
            list.AddFollower(player.GetActorHandle(), 1.0f);
            if (const auto* refused = list.GetByType<RE::ExtraFollower>(); refused && !refused->followers.empty()) {
                return "AddFollower stored the player's handle";
            }
            const RE::ActorHandle follower{ pin.GetHandle().native_handle() };
            list.AddFollower(follower, 1.0f);
            const auto* followers = list.GetByType<RE::ExtraFollower>();
            if (!followers || followers->followers.size() != 1 || followers->followers[0].actor != follower || !sameFloat(followers->followers[0].unk4, 1.0f)) {
                return "AddFollower: ExtraFollower doesn't hold the handle and the float";
            }
            list.RemoveFollower(follower);
            followers = list.GetByType<RE::ExtraFollower>();
            if (followers && !followers->followers.empty()) {
                return "RemoveFollower left the handle on the list";
            }

            // the dropper: the engine sets it only for an actor that isn't the player (SetDroppedItemData, OG 273652), so an
            // ExtraItemDropper made as its constructor (OG 113351) makes it, on the game's heap, holds the player's handle
            if (auto* mem = static_cast<std::byte*>(RE::malloc(sizeof(RE::ExtraItemDropper)))) {
                std::memset(mem, 0, sizeof(RE::ExtraItemDropper));
                auto* dropperExtra = reinterpret_cast<RE::ExtraItemDropper*>(mem);
                RE::stl::emplace_vtable(dropperExtra);
                mem[0x12] = static_cast<std::byte>(Type::kItemDropper);
                dropperExtra->dropper = player.GetHandle();
                list.AddExtra(dropperExtra);
                const auto dropper = list.GetItemDropper();
                list.RemoveExtra(Type::kItemDropper);
                if (dropper != player.GetHandle()) {
                    return "GetItemDropper doesn't give ExtraItemDropper's handle";
                }
            }

            // power links: a link to the player by form ID
            list.AddPowerLink(player, 1);
            bool linked = false;
            if (const auto* links = list.GetByType<RE::ExtraPowerLinks>()) {
                for (const auto& link : links->powerLinks) {
                    linked = linked || (link.formID == player.GetFormID() && link.linkType == 1);
                }
            }
            if (!linked) {
                return "AddPowerLink: ExtraPowerLinks has no link to the player";
            }

            // the decal group: the extra owns it and frees the one it replaces
            auto* first = std::construct_at(RE::malloc<RE::BGSDecalGroup>());
            auto* second = std::construct_at(RE::malloc<RE::BGSDecalGroup>());
            list.SetDecalGroup(first);
            const auto* decal = list.GetByType<RE::ExtraDecalGroup>();
            if (!decal || decal->decalGroup != first) {
                return "SetDecalGroup: ExtraDecalGroup doesn't hold the group";
            }
            list.SetDecalGroup(second);
            decal = list.GetByType<RE::ExtraDecalGroup>();
            if (!decal || decal->decalGroup != second) {
                return "SetDecalGroup didn't replace the group";
            }
            list.SetDecalGroup(nullptr);
            if (list.HasType(Type::kDecalGroup)) {
                return "SetDecalGroup(null) left the extra";
            }

            // the ragdoll data, taken from the player
            list.SetRagDollData(&player);
            const auto* ragdoll = list.GetByType<RE::ExtraRagDollData>();
            ctx.note("ragdoll", ragdoll && ragdoll->ragDollData ? "made from the player" : "none");
            if (!ragdoll || !ragdoll->ragDollData) {
                return "SetRagDollData(player) made no ExtraRagDollData";
            }
            list.SetRagDollData(nullptr);
            if (list.HasType(Type::kRagdollData)) {
                return "SetRagDollData(null) left the extra";
            }

            // a location ref type
            auto& refTypes = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocationRefType>();
            if (!refTypes.empty()) {
                list.AddLocationRefType(refTypes[0]);
                const auto* refType = list.GetByType(Type::kLocationRefType);
                const auto name = refType ? re::rttiName(refType) : std::nullopt;
                if (!name || name->name.find("ExtraLocationRefType") == std::string::npos) {
                    return "AddLocationRefType made no ExtraLocationRefType";
                }
            }

            // the trespass package: no setter can be given a TrespassPackage (the extra owns and deletes one, and FO4-CommonLib
            // doesn't declare it), so a stand-in extra of the type, with ExtraModRank's vtable, holds a marker the engine's
            // getter must read back; it is unlinked again in the same call, without being destroyed. It is static, so a
            // failed unlink leaves no pointer to the stack. Added last, its removal is also RemoveExtra's tail case: the
            // engine's next add must still be found.
            list.SetModRank(1);
            if (const auto* model = list.GetByType<RE::ExtraModRank>()) {
                struct StandIn
                {
                    const void* vtable;
                    void* next;
                    std::uint16_t flags;
                    std::uint8_t type;
                    std::uint8_t pad13[5];
                    void* pack;
                };

                static_assert(sizeof(StandIn) == 0x20);
                static StandIn standIn{};
                standIn = { *reinterpret_cast<const void* const*>(model), nullptr, 0, static_cast<std::uint8_t>(Type::kTrespassPackage), {}, crimeStandIn };
                list.AddExtra(reinterpret_cast<RE::BSExtraData*>(&standIn));
                auto* got = list.GetTrespassPackage();
                auto* unlinked = list.RemoveExtra(Type::kTrespassPackage).release();
                if (unlinked != reinterpret_cast<RE::BSExtraData*>(&standIn) || list.HasType(Type::kTrespassPackage) || standIn.next) {
                    return "RemoveExtra didn't unlink the stand-in";
                }
                if (reinterpret_cast<void*>(got) != crimeStandIn) {
                    return "GetTrespassPackage doesn't read the extra's +0x18";
                }
                list.SetLevCreaModifier(2);
                const bool found = list.GetByType<RE::ExtraLevCreaModifier>() != nullptr;
                list.SetLevCreaModifier(4);
                if (!found) {
                    return "after RemoveExtra of the last extra, the engine's next add isn't in the list";
                }
            }
            list.SetModRank(-1);
            (void)pin;
            return {};
        }

        /**
         * The engine's setters on a placed bobby pin's list, each checked through the extra it leaves (type, RTTI and
         * the new layout) and, where there is one, the engine's getter.
         */
        std::string setAndGet(Context& ctx, RE::TESObjectREFR& pin)
        {
            auto* list = pin.extraList.get();
            if (!list) {
                return "the placed pin has no extra data list";
            }
            auto& player = *RE::PlayerCharacter::GetSingleton();

            if (auto wrong = compareGetters(*list); !wrong.empty()) {
                return wrong;
            }
            // the getters' answers without the extra
            if (!sameFloat(list->GetObjectHealth(), -1.0f) || list->GetPowerArmorState() != 7 || list->GetModRank() != -1 || list->GetDetachTime() != 0 || !list->GetAction(1) ||
                list->GetPlayerCrimeList() || list->GetMultiBoundRef() || list->GetPersistentCell()) {
                return "a getter's answer without its extra isn't the engine's default";
            }
            RE::BSSoundHandle sound;
            RE::REFR_LIGHT light{};
            RE::BGSAwakeSoundData awake{};
            if (list->GetSound(sound) || list->GetLight(light) || list->GetCreatureAwakeSound(awake)) {
                return "GetSound, GetLight or GetCreatureAwakeSound found an extra the pin hasn't";
            }
            list->SetPowerArmorState(3);
            if (list->GetPowerArmorState() != 7) {
                return "SetPowerArmorState made an ExtraPowerArmor";
            }

            list->SetModRank(5);
            const auto* rank = list->GetByType<RE::ExtraModRank>();
            if (!rank || rank->rank != 5 || list->GetModRank() != 5) {
                return "SetModRank(5): no ExtraModRank of 5";
            }
            list->SetModRank(-1);
            if (list->HasType(Type::kModRank)) {
                return "SetModRank(-1) left the extra";
            }

            list->SetTimeLeft(12.5f);
            const auto* time = list->GetByType<RE::ExtraTimeLeft>();
            if (!time || !sameFloat(time->timeLeft, 12.5f)) {
                return "SetTimeLeft(12.5): ExtraTimeLeft doesn't hold it";
            }

            list->SetLevCreaModifier(2);
            const auto* modifier = list->GetByType<RE::ExtraLevCreaModifier>();
            if (!modifier || modifier->modifier != 2) {
                return "SetLevCreaModifier(2): ExtraLevCreaModifier doesn't hold it";
            }
            list->SetLevCreaModifier(4);
            if (list->HasType(Type::kLevCreaMod)) {
                return "SetLevCreaModifier(4) left the extra";
            }

            if (auto* location = player.GetCurrentLocation()) {
                list->SetLocation(location);
                const auto* extra = list->GetByType<RE::ExtraLocation>();
                if (!extra || extra->location != location) {
                    return "SetLocation: ExtraLocation doesn't hold it";
                }
                list->SetLocation(nullptr);
                if (list->HasType(Type::kLocation)) {
                    return "SetLocation(null) left the extra";
                }
            }
            auto& zones = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSEncounterZone>();
            if (!zones.empty()) {
                list->SetEncounterZone(zones[0]);
                const auto* extra = list->GetByType<RE::ExtraEncounterZone>();
                if (!extra || extra->encounterZone != zones[0]) {
                    return "SetEncounterZone: ExtraEncounterZone doesn't hold it";
                }
                list->SetEncounterZone(nullptr);
            }

            const auto playerHandle = player.GetHandle();
            list->SetHeadTrackTargetExtra(playerHandle);
            const auto* heading = list->GetByType<RE::ExtraHeadingTarget>();
            if (!heading || heading->target != playerHandle) {
                return "SetHeadTrackTargetExtra: ExtraHeadingTarget doesn't hold the player";
            }

            RE::NiTransform transform;
            transform.translate = { 1.0f, 2.0f, 3.0f };
            transform.scale = 2.0f;
            list->SetAttachNodeInitialTransform(transform);
            const auto* children = list->GetByType<RE::ExtraAttachRefChildren>();
            if (!children || !sameFloat(children->initialTransform.translate.y, 2.0f) || !sameFloat(children->initialTransform.scale, 2.0f)) {
                return "SetAttachNodeInitialTransform: ExtraAttachRefChildren's initialTransform doesn't hold it";
            }

            list->AddBadPositionExtra();
            if (!list->HasType<RE::ExtraBadPosition>()) {
                return "AddBadPositionExtra added nothing";
            }

            const auto* start = list->SetStartingPositionPtr(&pin);
            if (!start || start != list->GetByType<RE::ExtraStartingPosition>() || start->position.GetDistance(pin.data.location) > 1.0f ||
                !sameFloat(start->angle.z, pin.data.angle.z)) {
                return "SetStartingPositionPtr: ExtraStartingPosition isn't the pin's place";
            }

            list->SetMultiBoundRef(&player);
            const auto* multiBound = list->GetByType<RE::ExtraMultiBoundRef>();
            if (list->GetMultiBoundRef() != &player || !multiBound || multiBound->multiBoundRef != &player) {
                return "GetMultiBoundRef doesn't give what SetMultiBoundRef set";
            }

            float thickness = 3.0f;
            float slack = 0.5f;
            list->SetBendableSplineInfo(&thickness, &slack);
            float readThickness = 0.0f;
            float readSlack = 0.0f;
            if (!list->GetBendableSplineInfo(&readThickness, &readSlack) || !sameFloat(readThickness, 3.0f) || !sameFloat(readSlack, 0.5f)) {
                return std::format("GetBendableSplineInfo gives {} and {} for 3 and 0.5", readThickness, readSlack);
            }

            RE::NiPointer<RE::TESObjectREFR> attached;
            list->GetAttachRef(attached);
            if (attached) {
                return "GetAttachRef found a reference the pin isn't attached to";
            }

            // keywords: the engine's pairs, with the byte that says the keyword is taken away
            if (auto* keyword = anyKeyword()) {
                list->AddKeywordOverride(*keyword, false);
                const auto* extra = list->GetByType(Type::kKeywords);
                const auto* entry = extra ? keywordEntry(extra, keyword) : nullptr;
                if (!entry || std::to_integer<int>(entry[8]) != 1) {
                    return "AddKeywordOverride(false): no ExtraKeywords pair with the removed byte set";
                }
                list->AddKeywordOverride(*keyword, true);
                entry = keywordEntry(list->GetByType(Type::kKeywords), keyword);
                if (!entry || std::to_integer<int>(entry[8]) != 0) {
                    return "AddKeywordOverride(true) didn't clear the removed byte";
                }
                list->RemoveKeywordOverride(*keyword);
                if (list->HasType(Type::kKeywords)) {
                    return "RemoveKeywordOverride left an empty ExtraKeywords";
                }
            }

            if (auto wrong = setAndGetMore(ctx, pin, *list); !wrong.empty()) {
                return wrong;
            }

            std::map<Type, int> seen;
            if (auto wrong = checkList(*list, seen); !wrong.empty()) {
                return wrong;
            }
            ctx.note("types", std::to_string(seen.size()));
            return {};
        }
    }

    REBENCH_PROBE("S24", "set-and-get", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "ExtraDataList's setters and getters on a placed bobby pin, checked through the extra each leaves (type, RTTI, layout)",
        },
        [](Context& ctx) -> Step {
            struct Placed
            {
                RE::ObjectRefHandle handle;
            };
            auto& placed = ctx.state<Placed>();
            auto finish = [&](Step answer) {
                if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return answer;
            };
            if (ctx.step() == 0) {
                auto* pin = RE::TESForm::GetFormByID<RE::TESBoundObject>(BOBBY_PIN);
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 100.0f;
                position.y += std::cos(player.data.angle.z) * 100.0f;
                placed.handle = pin ? f4cf::game::placeInWorld(*pin, position, 0.0f) : RE::ObjectRefHandle();
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no bobby pin placed");
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = placed.handle.get();
            if (!reference) {
                return finish(Step::fail("the placed pin is gone"));
            }
            if (auto wrong = setAndGet(ctx, *reference); !wrong.empty()) {
                return finish(Step::fail(wrong));
            }
            return finish(Step::pass("each setter leaves its extra, of its class, holding what was set; the getters read it back"));
        });

    // The getters against the extras the engine made: on the player and every reference of the player's cell
    REBENCH_PROBE("S24", "reference-extras", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "On the cell's references: each extra's type has its class's RTTI, and ExtraDataList's getters give the new layouts' fields",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto* cell = player.GetParentCell();
            if (!cell) {
                return Step::fail("the player has no cell");
            }
            std::vector<RE::TESObjectREFR*> references{ &player };
            for (const auto& reference : cell->references) {
                if (reference) {
                    references.push_back(reference.get());
                }
            }
            std::map<Type, int> seen;
            int questItems = 0;
            for (auto* reference : references) {
                auto* list = reference->extraList.get();
                if (!list) {
                    continue;
                }
                if (auto wrong = checkList(*list, seen); !wrong.empty()) {
                    return Step::fail(std::format("{:08X}: {}", reference->GetFormID(), wrong));
                }
                questItems += list->HasQuestObjectAlias() ? 1 : 0;
                if (auto wrong = compareGetters(*list); !wrong.empty()) {
                    return Step::fail(std::format("{:08X}: {}", reference->GetFormID(), wrong));
                }
            }
            for (const auto& [type, count] : seen) {
                ctx.note(expectedClasses().at(type), std::to_string(count));
            }
            ctx.note("references", std::to_string(references.size()));
            ctx.note("questItems", std::to_string(questItems));
            return Step::pass(std::format("{} types seen on {} references, each of its class; the getters agree with the layouts", seen.size(), references.size()));
        });

    namespace
    {
        /**
         * A misc item the player has none of, with a name: for a probe to give and drop.
         */
        RE::TESObjectMISC* freshMisc()
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (misc && misc->GetFormID() < 0x01000000 && misc->GetFormID() != BOBBY_PIN && !std::string_view(RE::TESFullName::GetFullName(*misc)).empty() &&
                    player.GetInventoryObjectCount(misc) == 0) {
                    return misc;
                }
            }
            return nullptr;
        }
    }

    namespace
    {
        /**
         * Gives five of a misc item and drops them, then checks the dropped reference's extras and the player's list.
         */
        Step dropAndPick(Context& ctx)
        {
            struct Dropped
            {
                RE::TESObjectMISC* misc = nullptr;
                RE::ObjectRefHandle handle;
            };

            auto& dropped = ctx.state<Dropped>();
            auto& player = *RE::PlayerCharacter::GetSingleton();
            auto finish = [&](Step answer) {
                if (const auto reference = dropped.handle ? dropped.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                if (dropped.misc) {
                    for (const auto& stack : f4cf::game::getInventoryStacks(player, *dropped.misc)) {
                        f4cf::game::removeStack(player, stack);
                    }
                }
                return answer;
            };
            if (ctx.step() == 0) {
                dropped.misc = freshMisc();
                if (!dropped.misc) {
                    return Step::fail("the player has every misc item");
                }
                ctx.note("item", std::format("{:08X}", dropped.misc->GetFormID()));
                if (f4cf::game::addToInventory(player, *dropped.misc, 5) != 5) {
                    return finish(Step::fail("the five weren't given"));
                }
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 80.0f;
                position.y += std::cos(player.data.angle.z) * 80.0f;
                RE::TESObjectREFR::RemoveItemData data(static_cast<RE::TESBoundObject*>(dropped.misc), 5);
                data.reason = RE::ITEM_REMOVE_REASON::KDropping;
                data.dropLoc = &position;
                dropped.handle = player.RemoveItem(data);
                const auto reference = dropped.handle ? dropped.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return finish(Step::fail("RemoveItem dropped nothing"));
                }
                ctx.ownRef(reference->GetFormID());
                return Step::next();
            }
            const auto reference = dropped.handle.get();
            auto* list = reference ? reference->extraList.get() : nullptr;
            if (!list) {
                return finish(Step::fail("the dropped reference has no extra data"));
            }
            const auto* count = list->GetByType<RE::ExtraCount>();
            if (!count || count->count != 5) {
                return finish(Step::fail(std::format("the dropped reference's ExtraCount is {}, not 5", count ? count->count : 0)));
            }
            if (auto wrong = checkClass(count, Type::kCount); !wrong.empty()) {
                return finish(Step::fail(wrong));
            }
            const auto* dropper = list->GetByType<RE::ExtraItemDropper>();
            // the engine records no dropper for the player's own drops (SetDroppedItemData, OG 273652)
            if (dropper || list->GetItemDropper()) {
                return finish(Step::fail("the player's dropped reference has a dropper"));
            }
            auto* items = player.extraList ? player.extraList->GetDroppedItemList() : nullptr;
            const auto* droppedList = player.extraList ? player.extraList->GetByType<RE::ExtraDroppedItemList>() : nullptr;
            if ((droppedList ? &droppedList->droppedItems : nullptr) != items) {
                return finish(Step::fail("GetDroppedItemList isn't ExtraDroppedItemList's list"));
            }

            // the list's nodes, {handle, next}, walked by hand: BSSimpleList's iterators warn (C4864) when instantiated
            struct Node
            {
                RE::ObjectRefHandle handle;
                const Node* next;
            };

            bool named = false;
            for (const auto* node = reinterpret_cast<const Node*>(items); node; node = node->next) {
                named = named || node->handle == dropped.handle;
            }
            // SetDroppedItemData adds to the dropper's list for other actors only: noted
            ctx.note("the player's dropped-item list", droppedList ? (named ? "names it" : "doesn't name it") : "none");
            return finish(Step::pass("ExtraCount 5, no dropper for the player's drop, GetDroppedItemList is ExtraDroppedItemList's"));
        }
    }

    REBENCH_PROBE("S24", "drop-and-pick", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 60,
            .description =
                "Five of a misc item given and dropped: the dropped reference's ExtraCount is 5, no dropper for the player, GetDroppedItemList is ExtraDroppedItemList's",
        },
        [](Context& ctx) -> Step {
            return dropAndPick(ctx);
        });

    namespace
    {
        /**
         * A write functor that only remembers the stack it was given: what StackDataWriteFunctor::WriteData passes on.
         */
        class SeenStack final : public RE::BGSInventoryItem::StackDataWriteFunctor
        {
        public:
            void WriteDataImpl(RE::TESBoundObject& a_baseObj, RE::BGSInventoryItem::Stack& a_stack) override
            {
                object = &a_baseObj;
                stack = &a_stack;
            }

            RE::TESBoundObject* object = nullptr;
            RE::BGSInventoryItem::Stack* stack = nullptr;
        };

        /**
         * The player's item for an object, null without one.
         */
        RE::BGSInventoryItem* findItem(RE::TESBoundObject* object)
        {
            auto* inventory = RE::PlayerCharacter::GetSingleton()->inventoryList;
            if (!inventory) {
                return nullptr;
            }
            for (auto& item : inventory->data) {
                if (item.object == object) {
                    return &item;
                }
            }
            return nullptr;
        }

        std::string checkItem(Context& ctx, RE::BGSInventoryItem& item)
        {
            auto* scratch = RE::BGSInventoryItem::GetScratchItem();
            if (!scratch || scratch != RE::BGSInventoryItem::GetScratchItem()) {
                return "GetScratchItem isn't one item kept for the thread";
            }
            bool anyInstance = false;
            bool anyLocked = false;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                anyInstance = anyInstance || (stack->extra && stack->extra->HasType(Type::kInstanceData));
                anyLocked = anyLocked || stack->flags.any(RE::BGSInventoryItem::Stack::Flag::kEquipStateLocked);
            }
            if (item.HasExtra(Type::kInstanceData) != anyInstance || item.HasExtra(Type::kModRank)) {
                return "HasExtra doesn't agree with the stacks' lists";
            }
            if (item.IsAnyStackFlagged(3) != anyLocked) {
                return "IsAnyStackFlagged(3) doesn't agree with the stacks' kEquipStateLocked";
            }
            // -1: the first stack's ExtraFavorite slot, -2 without one (a removed stack's favorite can come back with the item)
            std::int8_t firstFavorite = -2;
            for (auto* stack = item.stackData.get(); stack && firstFavorite == -2; stack = stack->nextStack.get()) {
                if (const auto* favorite = stack->extra ? stack->extra->GetByType<RE::ExtraFavorite>() : nullptr) {
                    firstFavorite = favorite->quickkeyIndex;
                }
            }
            const auto anyIndex = item.GetQuickkeyIndex(static_cast<std::uint32_t>(-1));
            ctx.note("GetQuickkeyIndex(-1)", std::format("{} (ExtraFavorite {})", anyIndex, firstFavorite));
            if (anyIndex != firstFavorite) {
                return "GetQuickkeyIndex(-1) isn't the first stack's ExtraFavorite slot";
            }
            auto* stack = item.stackData.get();
            if (stack && stack->extra) {
                stack->extra->SetFavorite(2);
                const auto index = item.GetQuickkeyIndex(0);
                const auto listIndex = stack->extra->GetQuickkeyIndex();
                stack->extra->ClearFavorite();
                if (index != 2 || listIndex != 2) {
                    return std::format("after SetFavorite(2) the item gives {} and the list {}", index, listIndex);
                }
            } else {
                ctx.note("favorite", "the weapon's stack has no extra data: not tried");
            }
            if (auto* stimpak = RE::TESForm::GetFormByID<RE::AlchemyItem>(STIMPAK)) {
                // any AlchemyItem goes: the functor stores the pointer and the doses
                item.Poison(stimpak, 3);
                auto* first = item.stackData.get();
                const auto* poison = first && first->extra ? first->extra->GetByType<RE::ExtraPoison>() : nullptr;
                if (!poison || poison->poison != stimpak || poison->count != 3) {
                    return "Poison(stimpak, 3) left no ExtraPoison of 3 stimpaks on the first stack";
                }
                stack = first;
            }
            if (stack) {
                SeenStack seen;
                seen.WriteData(*item.object, *stack);
                if (seen.stack != stack || seen.object != item.object) {
                    return "WriteData didn't pass the object and the stack to WriteDataImpl";
                }
            }
            return {};
        }
    }

    REBENCH_PROBE("S24", "inventory-stacks", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "BGSInventoryItem's HasExtra, IsAnyStackFlagged, GetQuickkeyIndex, GetScratchItem and the functor's WriteData on a weapon given for it",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            RE::TESObjectWEAP* weapon = nullptr;
            // the 10mm pistol, the laser gun and the pipe gun
            for (const RE::TESFormID id : { 0x4822u, 0x9983Bu, 0x24F55u }) {
                auto* candidate = RE::TESForm::GetFormByID<RE::TESObjectWEAP>(id);
                if (candidate && player.GetInventoryObjectCount(candidate) == 0) {
                    weapon = candidate;
                    break;
                }
            }
            if (!weapon) {
                return Step::fail("the player has each of the three weapons");
            }
            f4cf::game::addToInventory(player, *weapon, 1);
            std::string wrong;
            if (auto* item = findItem(weapon)) {
                wrong = checkItem(ctx, *item);
            } else {
                wrong = "the given weapon isn't in the inventory";
            }
            for (const auto& stack : f4cf::game::getInventoryStacks(player, *weapon)) {
                f4cf::game::removeStack(player, stack);
            }
            return wrong.empty() ? Step::pass("the item's functions agree with its stacks") : Step::fail(wrong);
        });

    REBENCH_PROBE("S24", "update-equipment", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "AIProcess::DoUpdate3dModel on the player: its 3D and its weapon are there a few frames later",
        },
        [](Context& ctx) -> Step {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            struct Before
            {
                RE::TESForm* weapon = nullptr;
            };
            auto& before = ctx.state<Before>();
            if (ctx.step() == 0) {
                if (!player.currentProcess) {
                    return Step::fail("the player has no process");
                }
                before.weapon = player.GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).object;
                player.currentProcess->DoUpdate3dModel(&player, 0);
                return Step::next();
            }
            if (ctx.step() < 5) {
                return Step::next();
            }
            if (!player.Get3D() || player.GetCurrentWeapon(RE::BGSEquipIndex{ 0 }).object != before.weapon) {
                return Step::fail("after DoUpdate3dModel the player lost its 3D or its weapon");
            }
            return Step::pass("the player keeps its 3D and its weapon");
        });

    REBENCH_PROBE("S24", "spell-cost", Safety::Safe,
        {
            .kind = Kind::Call,
            .frameBudget = 10,
            .description = "MagicItem::GetCost without a caster: never below 0, and a spell whose record overrides the cost gives that cost",
        },
        [](Context& ctx) -> Step {
            int overriding = 0;
            int equal = 0;
            int spells = 0;
            for (auto* spell : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::SpellItem>()) {
                if (!spell) {
                    continue;
                }
                ++spells;
                const float cost = spell->GetCost(nullptr);
                if (cost < 0.0f) {
                    return Step::fail(std::format("{:08X} costs {}", spell->GetFormID(), cost));
                }
                const auto* data = spell->GetData();
                if (data && (data->flags & 1) != 0) {
                    ++overriding;
                    equal += sameFloat(cost, static_cast<float>(data->costOverride)) ? 1 : 0;
                }
            }
            ctx.note("spells", std::to_string(spells));
            ctx.note("overriding", std::format("{} ({} give their record's cost)", overriding, equal));
            if (overriding > 0 && equal == 0) {
                return Step::fail("no spell that overrides its cost gives that cost");
            }
            return Step::pass(std::format("{} spells, none below 0; {} of {} overriding give their record's cost", spells, equal, overriding));
        });

    namespace
    {
        struct PlacedLight
        {
            RE::ObjectRefHandle handle;
            std::uint32_t waited = 0;
        };

        /**
         * Places a light, waits for its 3D to give it ExtraLight, and checks GetLight's copy against that extra.
         */
        Step placedLight(Context& ctx)
        {
            constexpr std::uint32_t MOST_FRAMES = 120;
            auto& placed = ctx.state<PlacedLight>();
            auto finish = [&](Step answer) {
                if (const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                return answer;
            };
            if (ctx.step() == 0) {
                auto& lights = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>();
                if (lights.empty()) {
                    return Step::fail("the game has no light forms");
                }
                auto* light = lights[0];
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                auto position = player.data.location;
                position.x += std::sin(player.data.angle.z) * 150.0f;
                position.y += std::cos(player.data.angle.z) * 150.0f;
                position.z += 100.0f;
                placed.handle = f4cf::game::placeInWorld(*light, position, 0.0f);
                const auto reference = placed.handle ? placed.handle.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail("no light placed");
                }
                ctx.ownRef(reference->GetFormID());
                ctx.note("light", std::format("{:08X}", light->GetFormID()));
                return Step::next();
            }
            const auto reference = placed.handle.get();
            auto* list = reference ? reference->extraList.get() : nullptr;
            const auto* extra = list ? list->GetByType<RE::ExtraLight>() : nullptr;
            if (!extra || !extra->lightData.light) {
                if (++placed.waited <= MOST_FRAMES) {
                    return Step::next();
                }
                return finish(Step::fail(std::format("the placed light has no ExtraLight with a light after {} frames", MOST_FRAMES)));
            }
            RE::REFR_LIGHT copy{};
            if (!list->GetLight(copy) || copy.light.get() != extra->lightData.light.get() || copy.bsLight.get() != extra->lightData.bsLight.get()) {
                return finish(Step::fail("GetLight's copy isn't the ExtraLight's light"));
            }
            if (auto wrong = checkClass(extra, RE::EXTRA_DATA_TYPE::kLight); !wrong.empty()) {
                return finish(Step::fail(wrong));
            }
            ctx.note("frames", std::to_string(placed.waited));
            return finish(Step::pass("GetLight copies the placed light's ExtraLight"));
        }
    }

    REBENCH_PROBE("S24", "placed-light", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 150,
            .description = "A light placed by the probe gets ExtraLight once its 3D loads; ExtraDataList::GetLight copies that light",
        },
        [](Context& ctx) -> Step {
            return placedLight(ctx);
        });
}
