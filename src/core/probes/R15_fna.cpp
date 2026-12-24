// r15c fna: the ExtraDataList accessors and the Actor / AIProcess / TESForm / PlayerCamera functions whose og and VR
// twins r15c found by place, each judged through a tested binding, the extra's own bytes or an engine invariant.

#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <numbers>
#include <string>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"

namespace re_bench::probe::r15_fna
{
    namespace
    {
        using Type = RE::EXTRA_DATA_TYPE;

        // a toolbox without items, scripts or respawn (every runtime has it)
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        // TESForm flag bits SetDestroyed / SetInitialized write (og 721430: bit 23; og 589757: bit 3)
        constexpr std::uint32_t DESTROYED = 1u << 23;
        constexpr std::uint32_t INITIALIZED = 1u << 3;

        template <class T>
        T& at(void* a_base, std::size_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_base) + a_offset);
        }

        RE::NiPointer<RE::TESObjectREFR> place(Context& ctx, const float a_side)
        {
            const auto base = RE::TESForm::GetFormByID<RE::TESBoundObject>(TOOLBOX);
            if (!base) {
                return nullptr;
            }
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 150.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 150.0f - std::sin(heading) * a_side;
            const auto handle = f4cf::game::placeInWorld(*base, position, 0.0f);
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

        struct Boxes
        {
            RE::NiPointer<RE::TESObjectREFR> a;
            RE::NiPointer<RE::TESObjectREFR> b;
        };

        /**
         * The getters on a fresh reference that has none of their extras: each must give its documented default.
         */
        std::string defaults(RE::ExtraDataList& a_list)
        {
            RE::BSSoundHandle sound;
            sound.soundID = 7;
            a_list.GetCreatureMovementSound(sound);
            std::string bad;
            const auto check = [&](bool a_ok, const char* a_what) {
                if (!a_ok) {
                    bad += std::format(" {}", a_what);
                }
            };
            check(a_list.GetSoul() == 0, "GetSoul");
            check(a_list.GetSeedIndex() == 0xFF, "GetSeedIndex");
            check(a_list.GetTeleportNameMessage() == nullptr, "GetTeleportNameMessage");
            check(a_list.GetExtraLevelItemFormID() == 0, "GetExtraLevelItemFormID");
            check(!a_list.GetOriginalReference().get(), "GetOriginalReference");
            check(a_list.GetOwnerNPC() == a_list.GetOwnerAsNPC(), "GetOwnerNPC (against the tested GetOwnerAsNPC)");
            check(a_list.GetOcclusionShape() == nullptr, "GetOcclusionShape");
            check(a_list.GetPortal() == nullptr, "GetPortal");
            check(a_list.GetRoom() == nullptr, "GetRoom");
            check(a_list.GetRoomLinkedRoomRefList() == nullptr, "GetRoomLinkedRoomRefList");
            check(a_list.GetRoomLinkedPortalRefList() == nullptr, "GetRoomLinkedPortalRefList");
            check(sound.soundID == static_cast<std::uint32_t>(-1), "GetCreatureMovementSound");
            return bad;
        }

        /**
         * ExtraEnableStateParent's flags byte under the four setters, read back through the extra's own byte (+0x18)
         * and the tested IsEnableStateInverse / ShouldPopInWhenEnabledByParent.
         */
        std::string enableFlags(RE::ExtraDataList& a_list, const RE::ObjectRefHandle& a_parent)
        {
            a_list.SetEnableStateParent(a_parent);
            auto* extra = a_list.GetByType(Type::kEnableStateParent);
            if (!extra) {
                return " the tested SetEnableStateParent made no extra";
            }
            std::string bad;
            for (std::uint8_t pattern = 0; pattern < 8; ++pattern) {
                a_list.SetEnableStateParentFlags(pattern);
                const auto byte = at<std::uint8_t>(extra, 0x18);
                if (byte != pattern || a_list.IsEnableStateInverse() != ((pattern & 1) != 0) || a_list.ShouldPopInWhenEnabledByParent() != ((pattern & 2) != 0)) {
                    bad += std::format(" SetEnableStateParentFlags({}) -> byte {}", pattern, byte);
                }
            }
            a_list.SetEnableStateParentFlags(0);
            a_list.SetEnableStateInverse(true);
            const auto one = at<std::uint8_t>(extra, 0x18);
            a_list.SetPopInWhenEnabledByParent(true);
            const auto three = at<std::uint8_t>(extra, 0x18);
            a_list.SetPopOutWhenDisabledByParent(true);
            const auto seven = at<std::uint8_t>(extra, 0x18);
            a_list.SetEnableStateInverse(false);
            const auto six = at<std::uint8_t>(extra, 0x18);
            if (one != 1 || three != 3 || seven != 7 || six != 6) {
                bad += std::format(" the bit setters gave {} {} {} {} (want 1 3 7 6)", one, three, seven, six);
            }
            a_list.SetEnableStateParent(RE::ObjectRefHandle());
            return bad;
        }

        /**
         * Links a to b with a keyword (the tested SetLinkedRefData) and b's children to a by hand: GetIsLinkedTo,
         * GetLinkedRefChild, AddLinkedRefChild and RemoveLinkedRefChild against ExtraLinkedRefChildren's own entries.
         */
        std::string links(RE::TESObjectREFR& a_a, RE::TESObjectREFR& a_b, RE::BGSKeyword* a_keyword)
        {
            std::string bad;
            auto& listA = *a_a.extraList;
            auto& listB = *a_b.extraList;
            listA.SetLinkedRefData(&a_b, a_keyword, false);
            RE::BGSKeyword* keyword = nullptr;
            if (!listA.GetIsLinkedTo(&a_b, &keyword) || keyword != a_keyword) {
                bad += " GetIsLinkedTo(b) after SetLinkedRefData";
            }
            if (listA.GetIsLinkedTo(&a_a, nullptr)) {
                bad += " GetIsLinkedTo(a) is true";
            }
            const auto handleA = a_a.GetHandle();
            listB.RemoveLinkedRefChild(handleA, a_keyword);
            listB.AddLinkedRefChild(handleA, a_keyword);
            const auto has = [&] {
                const auto* children = listB.GetByType<RE::ExtraLinkedRefChildren>();
                if (!children) {
                    return false;
                }
                for (const auto& child : children->Children()) {
                    if (child.keyword == a_keyword && child.child.get().get() == &a_a) {
                        return true;
                    }
                }
                return false;
            };
            if (!has()) {
                bad += " AddLinkedRefChild left no entry";
            }
            if (listB.GetLinkedRefChild(a_keyword) != &a_a) {
                bad += " GetLinkedRefChild(keyword) isn't a";
            }
            if (listB.GetLinkedRefChild(a_keyword, &a_a) != nullptr) {
                bad += " GetLinkedRefChild(keyword, a) found one after a";
            }
            listB.RemoveLinkedRefChild(handleA, a_keyword);
            if (has() || listB.GetLinkedRefChild(a_keyword) != nullptr) {
                bad += " RemoveLinkedRefChild left the entry";
            }
            listB.RemoveAttachRefChild(handleA); // no ExtraAttachRefChildren: nothing to take off
            return bad;
        }

        /**
         * Two toolboxes of the probe's own: the defaults, the teleport message, the enable-state flags, the links and
         * SetDestroyed / SetInitialized on a's form flags; then both are deleted.
         */
        Step extraAccessors(Context& ctx)
        {
            auto& boxes = ctx.state<Boxes>();
            if (ctx.step() == 0) {
                boxes.a = place(ctx, -60.0f);
                boxes.b = place(ctx, 60.0f);
                return boxes.a && boxes.b ? Step::next() : Step::skip("the toolbox couldn't be placed");
            }
            auto& a = *boxes.a;
            auto& b = *boxes.b;
            if (!a.extraList || !b.extraList) {
                return ctx.step() < 30 ? Step::next() : Step::fail("the toolboxes have no extra list");
            }
            std::string bad = defaults(*a.extraList);
            auto& handler = *RE::TESDataHandler::GetSingleton();
            auto& messages = handler.GetFormArray<RE::BGSMessage>();
            if (!messages.empty()) {
                a.extraList->SetTeleportNameMessage(messages[0]);
                if (a.extraList->GetTeleportNameMessage() != messages[0]) {
                    bad += " GetTeleportNameMessage after SetTeleportNameMessage";
                }
                a.extraList->SetTeleportNameMessage(nullptr);
            }
            bad += enableFlags(*a.extraList, b.GetHandle());
            auto& keywords = handler.GetFormArray<RE::BGSKeyword>();
            if (!keywords.empty()) {
                bad += links(a, b, keywords[0]);
            }
            const auto flags = a.formFlags;
            a.SetDestroyed(true);
            const bool destroyed = (a.formFlags & DESTROYED) != 0;
            a.SetDestroyed(false);
            const bool cleared = (a.formFlags & DESTROYED) == 0;
            a.SetInitialized((flags & INITIALIZED) == 0);
            const bool flipped = ((a.formFlags ^ flags) & INITIALIZED) != 0;
            a.SetInitialized((flags & INITIALIZED) != 0);
            if (!destroyed || !cleared || !flipped || ((a.formFlags ^ flags) & (INITIALIZED | DESTROYED)) != 0) {
                bad += " SetDestroyed / SetInitialized didn't set and clear their bit";
            }
            remove(ctx, boxes.a);
            remove(ctx, boxes.b);
            return bad.empty() ? Step::pass("defaults, teleport message, enable-state flags, links, form flags") : Step::fail(bad);
        }

        /**
         * The player's race, camera and process: AvoidsRoads follows bit 31 of the race's flags (flipped for one call
         * and put back), GetActorPackageThatIsRunning's package is the tested GetPackageThatIsRunning's, the adjusted
         * world FOV is worldFOV while adjustFOV is off, and the form statics answer as the tested lookups do.
         */
        Step actorForm(Context& ctx)
        {
            auto& player = *RE::PlayerCharacter::GetSingleton();
            std::string bad;
            if (auto* race = player.race) {
                auto& raceFlags = at<std::uint32_t>(race, 0x1A0);
                const bool before = player.AvoidsRoads();
                raceFlags ^= 0x80000000u;
                const bool after = player.AvoidsRoads();
                raceFlags ^= 0x80000000u;
                if (before == after || before != ((raceFlags >> 31) != 0)) {
                    bad += " AvoidsRoads doesn't follow the race's bit 31";
                }
            }
            const auto traversal = player.GetTraversalFlags();
            if (traversal > 0x1F) {
                bad += std::format(" GetTraversalFlags {:#x} has bits past 0x10", traversal);
            }
            ctx.note("player DoesStrafe / GetTraversalFlags", std::format("{} / {:#x}", player.DoesStrafe(), traversal));
            if (auto* process = player.currentProcess) {
                const auto* running = process->GetActorPackageThatIsRunning();
                if (!running || running->package != process->GetPackageThatIsRunning()) {
                    bad += " GetActorPackageThatIsRunning's package isn't GetPackageThatIsRunning's";
                }
            }
            if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && !camera->adjustFOV) {
                if (!f4cf::common::fEqual(camera->GetAdjustedWorldFOV(), camera->worldFOV)) {
                    bad += " GetAdjustedWorldFOV isn't worldFOV while adjustFOV is off";
                }
            }
            constexpr std::uint32_t WEAP = 'W' | ('E' << 8) | ('A' << 16) | ('P' << 24);
            if (RE::TESForm::GetFormTypeFromFormString(WEAP) != RE::ENUM_FORM_ID::kWEAP || RE::TESForm::GetFormTypeFromString("WEAP") != RE::ENUM_FORM_ID::kWEAP) {
                bad += " GetFormTypeFromFormString('WEAP') isn't kWEAP";
            }
            if (RE::TESForm::GetFormByString("14", ':') != RE::TESForm::GetFormByID(0x14)) {
                bad += " GetFormByString(\"14\") isn't the player reference";
            }
            return bad.empty() ? Step::pass("race bit, package, FOV, form type, form by string") : Step::fail(bad);
        }
    }

    REBENCH_PROBE("R15", "fna-extra-accessors", Safety::Mutating,
        { .needs = { "world" }, .frameBudget = 60, .description = "ExtraDataList accessors r15c bound, on two toolboxes of the probe's own" }, extraAccessors);
    REBENCH_PROBE("R15", "fna-actor-form", Safety::Mutating,
        { .needs = { "world" }, .description = "Actor/AIProcess/TESForm/PlayerCamera functions r15c bound, on the player (a race flag flipped for one call)" }, actorForm);
}
