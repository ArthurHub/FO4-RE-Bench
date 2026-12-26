// Round r10: the 32 extra data classes' TYPE found by type on the game's own lists, a trace of the picking path that
// says which gate stops the casters (S19's two probes never saw a pick), and VR's per-frame UpdateHmdOffset seen by a
// hook on its start.

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <format>
#include <intrin.h>
#include <map>
#include <mutex>
#include <vector>

#include "REL/Guarded.h"
#include "core/common/FunctionStartHook.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::r10
{
    namespace
    {
        std::string classOf(const void* a_object)
        {
            const auto rtti = a_object ? re::rttiName(a_object) : std::nullopt;
            return rtti ? rtti->name : std::string{};
        }

        std::vector<std::uint8_t> fromHex(const std::string_view a_hex)
        {
            std::vector<std::uint8_t> bytes;
            for (std::size_t i = 0; i + 1 < a_hex.size(); i += 2) {
                bytes.push_back(static_cast<std::uint8_t>(std::stoi(std::string(a_hex.substr(i, 2)), nullptr, 16)));
            }
            return bytes;
        }

        /**
         * A function's first whole instructions on each runtime (hex), the start hook's expected bytes; empty where the
         * probe has no hook on that runtime.
         */
        struct Prologues
        {
            std::string_view og;
            std::string_view ng;
            std::string_view ae;
            std::string_view vr;

            [[nodiscard]] std::string_view here() const
            {
                if (REL::Module::IsVR()) {
                    return vr;
                }
                if (REL::Module::IsAE()) {
                    return ae;
                }
                return REL::Module::IsNG() ? ng : og;
            }
        };

        /**
         * Writes a start hook once a session (game thread); the failure, empty when written.
         */
        std::string hookOnce(bool& a_tried, std::string& a_failure, const std::uintptr_t a_function, const Prologues& a_prologues, const std::uintptr_t a_hook,
            std::uintptr_t& a_original, const char* a_name)
        {
            if (!a_tried) {
                a_tried = true;
                const auto bytes = fromHex(a_prologues.here());
                const auto hook = f4cf::common::writeFunctionStartHook(a_function, bytes, a_hook, a_original, a_name, f4cf::common::HookMoment::WhileRunning);
                a_failure = hook.written() ? std::string{} : hook.failure();
            }
            return a_failure;
        }

        // ---------------------------------------------------------------------------------------------------------
        // R10/extra-types: every BSExtraData class CL now gives a TYPE, found on the game's own lists by its RTTI

        /**
         * One class: its RTTI name, CL's TYPE, and CL's typed lookup on a list.
         */
        struct ExtraKind
        {
            const char* name;
            RE::EXTRA_DATA_TYPE type;
            const RE::BSExtraData* (*lookup)(const RE::ExtraDataList&);
        };

#define R10_EXTRA(T)                                                                     \
    ExtraKind                                                                            \
    {                                                                                    \
        #T, RE::T::TYPE, [](const RE::ExtraDataList& a_list) -> const RE::BSExtraData* { \
            return a_list.GetByType<RE::T>();                                            \
        }                                                                                \
    }

        const std::array EXTRA_KINDS{
            R10_EXTRA(ExtraActorCause),
            R10_EXTRA(ExtraAnimSounds),
            R10_EXTRA(ExtraAttachedArrows3D),
            R10_EXTRA(ExtraCachedScale),
            R10_EXTRA(ExtraCombatStyle),
            R10_EXTRA(ExtraCombinedRefs),
            R10_EXTRA(ExtraEnchantment),
            R10_EXTRA(ExtraEssentialProtected),
            R10_EXTRA(ExtraFlags),
            R10_EXTRA(ExtraForcedLandingMarker),
            R10_EXTRA(ExtraForcedTarget),
            R10_EXTRA(ExtraFromAlias),
            R10_EXTRA(ExtraGlobal),
            R10_EXTRA(ExtraHasNoRumors),
            R10_EXTRA(ExtraInitActions),
            R10_EXTRA(ExtraInteriorLODWorldspace),
            R10_EXTRA(ExtraInvestedGold),
            R10_EXTRA(ExtraLitWaterRefs),
            R10_EXTRA(ExtraModelSwap),
            R10_EXTRA(ExtraNavMeshPortal),
            R10_EXTRA(ExtraObjectBreakable),
            R10_EXTRA(ExtraOpenCloseActivateRef),
            R10_EXTRA(ExtraPackageData),
            R10_EXTRA(ExtraPortalRefData),
            R10_EXTRA(ExtraPrimitive),
            R10_EXTRA(ExtraProjectedDecalData),
            R10_EXTRA(ExtraRangedDistOverride),
            R10_EXTRA(ExtraRank),
            R10_EXTRA(ExtraScale),
            R10_EXTRA(ExtraSceneData),
            R10_EXTRA(ExtraVoiceType),
            R10_EXTRA(ExtraWaterLightRefs),
        };
#undef R10_EXTRA

        /**
         * One extra data the walk met: its list, the node and the type byte the node carries.
         */
        struct Met
        {
            const RE::ExtraDataList* list;
            const RE::BSExtraData* node;
            std::uint32_t form;
        };

        /**
         * Walks a list's nodes by their links (BaseExtraList's head at the list's +0x08, each node's next), under the
         * list's read lock, and keeps the first node of every class EXTRA_KINDS names (by RTTI) not met yet.
         */
        void walkList(const RE::ExtraDataList* a_list, const std::uint32_t a_form, std::map<std::string, Met>& a_met, std::size_t& a_nodes)
        {
            if (!a_list) {
                return;
            }
            const RE::BSAutoReadLock locker{ a_list->extraRWLock };
            auto* node = *reinterpret_cast<RE::BSExtraData* const*>(reinterpret_cast<std::uintptr_t>(a_list) + 0x08);
            for (std::size_t guard = 0; node && guard < 4096; node = node->next, ++guard) {
                ++a_nodes;
                const auto name = classOf(node);
                if (name.empty() || a_met.contains(name)) {
                    continue;
                }
                for (const auto& kind : EXTRA_KINDS) {
                    if (name == kind.name) {
                        a_met.emplace(name, Met{ a_list, node, a_form });
                        break;
                    }
                }
            }
        }

        /**
         * Every loaded reference's and cell's extra list (TESForm's map of all forms), and the player's inventory
         * stacks: the first node of each class is checked against CL's TYPE (the node's own type byte) and CL's
         * GetByType<T> on the same list (the list's presence bits, then its walk, as the engine's GetByType does).
         */
        Step extraTypes(Context& ctx)
        {
            std::map<std::string, Met> met;
            std::size_t nodes = 0;
            std::size_t lists = 0;
            {
                const auto [forms, lock] = RE::TESForm::GetAllForms();
                const RE::BSAutoReadLock locker(lock.get());
                if (forms) {
                    for (const auto& [id, form] : *forms) {
                        if (!form) {
                            continue;
                        }
                        const auto type = form->GetFormType();
                        if (type >= RE::ENUM_FORM_ID::kREFR && type <= RE::ENUM_FORM_ID::kPHZD) {
                            const auto* ref = static_cast<const RE::TESObjectREFR*>(form);
                            if (ref->extraList) {
                                ++lists;
                                walkList(ref->extraList.get(), id, met, nodes);
                            }
                        } else if (type == RE::ENUM_FORM_ID::kCELL) {
                            const auto* cell = static_cast<const RE::TESObjectCELL*>(form);
                            if (cell->extraList) {
                                ++lists;
                                walkList(cell->extraList.get(), id, met, nodes);
                            }
                        }
                    }
                }
            }
            if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->inventoryList) {
                const RE::BSAutoReadLock locker{ player->inventoryList->rwLock };
                for (const auto& item : player->inventoryList->data) {
                    for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                        if (stack->extra) {
                            ++lists;
                            walkList(stack->extra.get(), 0x14, met, nodes);
                        }
                    }
                }
            }
            ctx.note("walked", std::format("{} extra data in {} lists", nodes, lists));

            std::string wrong;
            std::string absent;
            std::size_t agreed = 0;
            for (const auto& kind : EXTRA_KINDS) {
                const auto found = met.find(kind.name);
                if (found == met.end()) {
                    absent += (absent.empty() ? "" : ", ") + std::string(kind.name);
                    continue;
                }
                const auto& [list, node, form] = found->second;
                const auto own = std::to_underlying(node->GetExtraType());
                const auto byType = kind.lookup(*list);
                const bool ok = own == std::to_underlying(kind.type) && byType && classOf(byType) == kind.name;
                if (ok) {
                    ++agreed;
                } else {
                    wrong += std::format("{}{} on {:08X}: its type byte {:X}, TYPE {:X}, GetByType gives {}",
                        wrong.empty() ? "" : "; ",
                        kind.name,
                        form,
                        own,
                        std::to_underlying(kind.type),
                        byType ? classOf(byType) : "null");
                }
            }
            ctx.note("found by type", std::format("{} of {}", agreed, EXTRA_KINDS.size()));
            if (!absent.empty()) {
                ctx.note("on no list here", absent);
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            if (agreed == 0) {
                return Step::fail("none of the 32 classes is on a loaded list");
            }
            return Step::pass(std::format("{} classes found on the game's lists by RTTI agree with their TYPE and GetByType<T>", agreed));
        }

        // ---------------------------------------------------------------------------------------------------------
        // R10/pick-trace: where the activation pick stops, from hooks on the pick update and the cast

        using Hook1 = std::uintptr_t (*)(std::uintptr_t);
        using Hook5 = std::uintptr_t (*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
        using Hook6 = std::uintptr_t (*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);

        /**
         * What the hooks saw: calls of the update (and VR's wand path) and of the cast, the last cast's arguments, and
         * the caster's pick right after it. The game thread writes; the probe reads on the game thread.
         */
        struct PickTrace
        {
            bool tried[3]{};
            std::string failure[3];
            std::uintptr_t original[3]{};
            std::atomic<std::uint32_t> updates = 0;
            std::atomic<std::uint32_t> wandPaths = 0;
            std::atomic<std::uint32_t> casts = 0;
            std::mutex lock;
            std::uintptr_t caster = 0;
            std::uintptr_t world = 0;
            RE::NiPoint3 origin;
            RE::NiPoint3 direction;
            std::uint32_t layer = 0;
            float length = 0.0f;
            std::uint32_t pickAfter = 0;
        };

        PickTrace& trace()
        {
            static PickTrace all;
            return all;
        }

        // the caster whose casts the probe follows: flat's look caster, VR's primary wand caster
        std::uintptr_t followedCaster()
        {
#ifdef ENABLE_FALLOUT_VR
            return reinterpret_cast<std::uintptr_t>(RE::ViewCasterPrimaryWand::GetSingleton());
#else
            return reinterpret_cast<std::uintptr_t>(RE::ViewCaster::GetSingleton());
#endif
        }

        void noteCast(const std::uintptr_t a_caster, const std::uintptr_t a_world, const std::uintptr_t a_origin, const std::uintptr_t a_direction, const std::uint32_t a_layer,
            const float a_length)
        {
            if (a_caster != followedCaster()) {
                return;
            }
            auto& t = trace();
            ++t.casts;
            const std::scoped_lock guard(t.lock);
            t.caster = a_caster;
            t.world = a_world;
            if (const auto* from = reinterpret_cast<const RE::NiPoint3*>(a_origin)) {
                t.origin = *from;
            }
            if (const auto* along = reinterpret_cast<const RE::NiPoint3*>(a_direction)) {
                t.direction = *along;
            }
            t.layer = a_layer;
            t.length = a_length;
        }

        void notePickAfter(const std::uintptr_t a_caster)
        {
            if (a_caster != followedCaster()) {
                return;
            }
            auto* caster = reinterpret_cast<RE::ViewCasterBase*>(a_caster);
            const auto pick = caster->QActivatePickRef().native_handle();
            const std::scoped_lock guard(trace().lock);
            trace().pickAfter = pick;
        }

        std::uintptr_t updateHook(const std::uintptr_t a_player)
        {
            ++trace().updates;
            return reinterpret_cast<Hook1>(trace().original[0])(a_player);
        }

#ifdef ENABLE_FALLOUT_VR
        std::uintptr_t wandPathHook(const std::uintptr_t a_player)
        {
            ++trace().wandPaths;
            return reinterpret_cast<Hook1>(trace().original[2])(a_player);
        }

        // VR 0x9D37A0: (caster, bhkWorld, origin, direction, layer word, reach as a float in the sixth slot)
        std::uintptr_t castHook(const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c, const std::uintptr_t d, const std::uintptr_t e, const std::uintptr_t f)
        {
            float length = 0.0f;
            const auto bits = static_cast<std::uint32_t>(f);
            std::memcpy(&length, &bits, sizeof(length));
            noteCast(a, b, c, d, static_cast<std::uint32_t>(e), length);
            const auto result = reinterpret_cast<Hook6>(trace().original[1])(a, b, c, d, e, f);
            notePickAfter(a);
            return result;
        }
#else
        // OG 795749 / NG and AE 2219554: (caster, bhkWorld, origin, direction, layer word)
        std::uintptr_t castHook(const std::uintptr_t a, const std::uintptr_t b, const std::uintptr_t c, const std::uintptr_t d, const std::uintptr_t e)
        {
            noteCast(a, b, c, d, static_cast<std::uint32_t>(e), 0.0f);
            const auto result = reinterpret_cast<Hook5>(trace().original[1])(a, b, c, d, e);
            notePickAfter(a);
            return result;
        }
#endif

        /**
         * The pick update (flat OG 37890 / NG, AE 2233116, VR 0xF210E0, the AutoAim_PickRef job's), VR's wand path
         * (0xF214F0) and the cast (OG 795749 / NG, AE 2219554, VR 0x9D37A0), each hooked on its start once a session.
         */
        std::string installPickHooks()
        {
            auto& t = trace();
            std::string failed;
            const auto add = [&](const std::string& a_failure, const char* a_name) {
                if (!a_failure.empty()) {
                    failed += std::format("{}{}: {}", failed.empty() ? "" : "; ", a_name, a_failure);
                }
            };
            const REL::Relocation<std::uintptr_t> update{ REL::VariantID(37890, 2233116, 0xF210E0) };
            const REL::Relocation<std::uintptr_t> cast{ REL::VariantID(795749, 2219554, 0x9D37A0) };
            add(hookOnce(t.tried[0],
                    t.failure[0],
                    update.address(),
                    { "488bc45556", "4055535657", "4055535657", "405557488d6c24e8" },
                    reinterpret_cast<std::uintptr_t>(&updateHook),
                    t.original[0],
                    "r10 pick update"),
                "the pick update");
            add(hookOnce(t.tried[1],
                    t.failure[1],
                    cast.address(),
                    { "4c8bdc4d894b20", "4c8bdc4d894b20", "4c8bdc4d894b20", "488bc44c894820" },
                    reinterpret_cast<std::uintptr_t>(&castHook),
                    t.original[1],
                    "r10 pick cast"),
                "the cast");
#ifdef ENABLE_FALLOUT_VR
            const REL::Relocation<std::uintptr_t> wandPath{ REL::VariantID(0, 0, 0xF214F0) };
            add(hookOnce(t.tried[2],
                    t.failure[2],
                    wandPath.address(),
                    { "", "", "", "488bc4554154" },
                    reinterpret_cast<std::uintptr_t>(&wandPathHook),
                    t.original[2],
                    "r10 wand pick path"),
                "the wand path");
#endif
            return failed;
        }

        // Fallout4.esm's toolbox (a container without items, scripts or respawn): small, with havok collision
        constexpr RE::TESFormID TOOLBOX = 0x1930B;
        constexpr std::uint32_t WATCH_FRAMES = 30;
        constexpr std::uint32_t PICK_FRAMES = 300;

        /**
         * The gates the flat update tests before its cast (OG 37890): the camera's enabled flag and state, the cell's
         * havok world; and VR's (0xF214F0): the camera test, player+8A4, the global at 5BBEAB0, the primary grab.
         */
        std::string pickGates()
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* cell = player ? player->GetParentCell() : nullptr;
            auto gates = std::format("camera enabled {}, state {}, cell havok world {}",
                camera && camera->enabled,
                camera && camera->currentState ? classOf(camera->currentState.get()) : "none",
                cell && cell->GetbhkWorld() ? "set" : "none");
#ifdef ENABLE_FALLOUT_VR
            const auto base = REL::Module::get().base();
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(player);
            gates += std::format(", player+8A4 {:.2f}, global 5BBEAB0 {}, primary grab {}",
                *reinterpret_cast<const float*>(bytes + 0x8A4),
                *reinterpret_cast<const std::uintptr_t*>(base + 0x5BBEAB0) ? "set" : "null",
                *reinterpret_cast<const std::uint32_t*>(bytes + 0x9E8));
#endif
            return gates;
        }

        /**
         * Hooks the pick path, counts its calls over WATCH_FRAMES, then places a toolbox on the cast's own last ray (its
         * own origin and direction, 60 units out) and waits for the followed caster to pick it. The verdict names the
         * first step that didn't happen: the update, the cast, the container's collision, the pick.
         */
        Step pickTrace(Context& ctx)
        {
            struct State
            {
                RE::ObjectRefHandle placed;
                std::uint32_t formId = 0;
                std::uint32_t castsAtPlace = 0;
            };

            auto& state = ctx.state<State>();
            auto& t = trace();
            if (ctx.step() == 0) {
#ifndef ENABLE_FALLOUT_VR
                // the third person's cast starts behind the player and passes over what lies before it
                const auto* camera = RE::PlayerCamera::GetSingleton();
                if (!camera || !camera->currentState || classOf(camera->currentState.get()) != "FirstPersonState") {
                    return Step::skip("the camera is in the third person: go to the first person and run it again");
                }
#endif
                if (const auto failed = installPickHooks(); !failed.empty()) {
                    return Step::fail("hooks not written: " + failed);
                }
                t.updates = 0;
                t.wandPaths = 0;
                t.casts = 0;
                return Step::next();
            }
            if (ctx.step() < WATCH_FRAMES) {
                return Step::next();
            }
            if (ctx.step() == WATCH_FRAMES) {
                ctx.note("in 30 frames", std::format("updates {}, wand paths {}, casts {}", t.updates.load(), t.wandPaths.load(), t.casts.load()));
                ctx.note("gates", pickGates());
                if (t.updates == 0) {
                    return Step::fail("the pick update never ran: the AutoAim_PickRef job isn't run in this state");
                }
                if (t.casts == 0) {
                    return Step::fail("the update ran but never reached the followed caster's cast: a gate in the notes stops it");
                }
                RE::NiPoint3 origin;
                RE::NiPoint3 along;
                {
                    const std::scoped_lock guard(t.lock);
                    origin = t.origin;
                    along = t.direction;
                    ctx.note("last cast",
                        std::format("from {:.0f} {:.0f} {:.0f} along {:.2f} {:.2f} {:.2f}, layer word {:X}, reach {:.0f}, pick after {:08X}",
                            origin.x,
                            origin.y,
                            origin.z,
                            along.x,
                            along.y,
                            along.z,
                            t.layer,
                            t.length,
                            t.pickAfter));
                }
                auto* toolbox = RE::TESForm::GetFormByID<RE::TESObjectCONT>(TOOLBOX);
                const auto lengthSquared = along.x * along.x + along.y * along.y + along.z * along.z;
                if (!toolbox || lengthSquared < 0.5f) {
                    return Step::fail(toolbox ? "the cast's direction isn't a unit vector" : "no toolbox base");
                }
                const auto& bounds = toolbox->boundData;
                const RE::NiPoint3 middle{ (bounds.boundMin.x + bounds.boundMax.x) / 2.0f,
                    (bounds.boundMin.y + bounds.boundMax.y) / 2.0f,
                    (bounds.boundMin.z + bounds.boundMax.z) / 2.0f };
                state.placed = f4cf::game::placeInWorld(*toolbox, origin + along * 60.0f - middle, 0.0f);
                const auto reference = state.placed.get();
                if (!reference) {
                    return Step::fail("the toolbox wasn't placed");
                }
                state.formId = reference->GetFormID();
                ctx.ownRef(state.formId);
                state.castsAtPlace = t.casts;
                return Step::next();
            }
            const auto reference = state.placed.get();
            const bool picked = reference && reference->GetHandle().native_handle() == [&] {
                const std::scoped_lock guard(t.lock);
                return t.pickAfter;
            }();
            if (!picked && ctx.step() < WATCH_FRAMES + PICK_FRAMES) {
                return Step::next();
            }
            const auto* root = reference ? reference->Get3D() : nullptr;
            ctx.note("toolbox",
                std::format("3D {}, collision object {}, casts since placed {}",
                    root ? classOf(root) : "none",
                    root && root->collisionObject ? classOf(root->collisionObject.get()) : "none",
                    t.casts.load() - state.castsAtPlace));
            {
                const std::scoped_lock guard(t.lock);
                ctx.note("pick after the last cast", std::format("{:08X}", t.pickAfter));
            }
            if (reference) {
                ctx.destroyRef(state.formId, [&] {
                    f4cf::game::deleteReference(*reference);
                });
            }
            if (picked) {
                return Step::pass("the followed caster's cast picks a toolbox placed 60 units along its own ray");
            }
            return Step::fail(root && root->collisionObject ? "the cast ran with the toolbox on its ray and never picked it: its hit handling refuses it"
                                                            : "the toolbox has no collision object: nothing for the cast to hit");
        }

#ifdef ENABLE_FALLOUT_VR
        // ---------------------------------------------------------------------------------------------------------
        // R10/hmd-offset (VR): VRWorldData::UpdateHmdOffset. The exe calls it from four functions (0xB65720 +0x84,
        // Main::OnIdle +0xDC, 0xD8D5B0 +0x21, and tail jumps in 0xFC3C60): twice a frame in qasmoke (OnIdle's and
        // 0xD8D5B0's). F4VRComfortSwim redirects OnIdle's call on the VR install and calls on.

        struct HmdTrace
        {
            bool tried = false;
            std::string failure;
            std::uintptr_t original = 0;
            std::atomic<std::uint32_t> calls = 0;
            std::atomic<std::uint32_t> wrongThis = 0;
            std::mutex lock;
            std::map<std::uintptr_t, std::uint32_t> callers; // return address -> calls
        };

        HmdTrace& hmd()
        {
            static HmdTrace all;
            return all;
        }

        std::uintptr_t hmdHook(const std::uintptr_t a_world)
        {
            auto& h = hmd();
            ++h.calls;
            if (a_world != reinterpret_cast<std::uintptr_t>(RE::VRWorldData::GetSingleton())) {
                ++h.wrongThis;
            }
            {
                const std::scoped_lock guard(h.lock);
                if (h.callers.size() < 16) {
                    ++h.callers[reinterpret_cast<std::uintptr_t>(_ReturnAddress())];
                }
            }
            return reinterpret_cast<Hook1>(h.original)(a_world);
        }

        Step hmdOffset(Context& ctx)
        {
            auto& h = hmd();
            if (ctx.step() == 0) {
                const REL::Relocation<std::uintptr_t> function{ REL::VariantID(0, 0, 0x1BA7A80) };
                if (const auto failed = hookOnce(h.tried,
                        h.failure,
                        function.address(),
                        { "", "", "", "40534883ec50" },
                        reinterpret_cast<std::uintptr_t>(&hmdHook),
                        h.original,
                        "r10 UpdateHmdOffset");
                    !failed.empty()) {
                    return Step::fail("hook not written: " + failed);
                }
                h.calls = 0;
                h.wrongThis = 0;
                {
                    const std::scoped_lock guard(h.lock);
                    h.callers.clear();
                }
                return Step::next();
            }
            if (ctx.step() < 60) {
                return Step::next();
            }
            const auto calls = h.calls.load();
            ctx.note("calls in 59 frames", std::format("{}, {} with another this than VRWorldData's singleton", calls, h.wrongThis.load()));
            {
                // each return address as an exe RVA, or the module outside the exe it returns into (a mod's redirect)
                const auto& module = REL::Module::get();
                std::string callers;
                const std::scoped_lock guard(h.lock);
                for (const auto& [address, count] : h.callers) {
                    const auto text = module.segment(REL::Segment::text);
                    const bool inExe = address >= text.address() && address < text.address() + text.size();
                    callers += std::format("{}{} {}", callers.empty() ? "" : ", ", inExe ? std::format("exe+{:X}", address - module.base()) : "outside the exe", count);
                }
                ctx.note("returns to", callers);
            }
            if (h.wrongThis > 0) {
                return Step::fail("UpdateHmdOffset was called with another object than VRWorldData's singleton");
            }
            // at least once a frame on the main thread; a frame hook and the game's frame can drift by one
            if (calls + 2 < 59) {
                return Step::fail(std::format("{} calls in 59 frames, fewer than one a frame", calls));
            }
            return Step::pass(std::format("the game calls UpdateHmdOffset at least once a frame ({} in 59) on VRWorldData's singleton", calls));
        }
#endif
    }

    REBENCH_PROBE("R10", "extra-types", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 2,
            .description = "The 32 extra data classes given a TYPE: each one met on a loaded reference's, cell's or the player's stack's extra list (by its "
                           "RTTI) carries that type byte, and GetByType<T> on that list finds it",
        },
        extraTypes);

    REBENCH_PROBE("R10", "pick-trace", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 360,
            .byName = true,
            .description = "HOOKS the pick update and the caster's cast (VR: and the wand path), counts them for 30 frames, then places a toolbox 60 units "
                           "along the cast's own last ray and waits for the pick; notes the gates and the cast's arguments",
        },
        pickTrace);

#ifdef ENABLE_FALLOUT_VR
    REBENCH_PROBE("R10", "hmd-offset", Safety::Safe,
        {
            .kind = Kind::Event,
            .needs = { "world" },
            .frameBudget = 70,
            .description = "HOOKS VRWorldData::UpdateHmdOffset's start: the game calls it at least once a frame on VRWorldData's singleton; notes where each call returns to",
        },
        hmdOffset);
#endif
}
