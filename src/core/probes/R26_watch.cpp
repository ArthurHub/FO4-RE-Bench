// Round 26 (R26), the rest seen: bindings of actors, items, hits and shapes that the engine calls by itself. Their watches
// are written at plugin load, so they see its calls while the session loads and the other probes play their scenes.

#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/Detection.h"

#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"
#include "core/re/Watch.h"

namespace re_bench::probe::r26_watch
{
    namespace
    {
        using namespace d_common;
        using Call = re::WatchCall;

        /**
         * One watched binding: why a call isn't what the binding says, or nothing. Asked right after the call, while its
         * arguments still live, for the first calls only.
         */
        struct Watched
        {
            re::WatchSpec spec;
            std::function<std::string(const Call&)> why;
        };

        struct Judged
        {
            std::atomic<std::uint32_t> held{ 0 };
            std::atomic<std::uint32_t> own{ 0 };
            std::mutex lock;
            std::string wrong;
        };

        constexpr std::uint32_t JUDGED_CALLS = 500;

        template <class T>
        const T* arg(const Call& a_call, const std::size_t a_index)
        {
            return reinterpret_cast<const T*>(a_call.args[a_index]);
        }

        std::string isClass(const Call& a_call, const std::size_t a_index, const std::string_view a_class)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name == a_class ? "" : std::format("argument {} is a {}, not a {}", a_index, name, a_class);
        }

        std::string answersClass(const Call& a_call, const std::string_view a_class)
        {
            const auto name = className(reinterpret_cast<const void*>(a_call.result));
            return name == a_class ? "" : std::format("its answer is a {}, not a {}", name, a_class);
        }

        std::string endsIn(const Call& a_call, const std::size_t a_index, const std::string_view a_end)
        {
            const auto name = className(arg<void>(a_call, a_index));
            return name.ends_with(a_end) ? "" : std::format("argument {} is a {}, no {}", a_index, name, a_end);
        }

        std::string isNode(const std::uint64_t a_value, const std::string_view a_what)
        {
            auto* object = reinterpret_cast<RE::NiAVObject*>(a_value);
            return object && !className(object).empty() && object->IsNode() == object ? "" : std::format("{} is no node", a_what);
        }

        std::string isReference(const Call& a_call, const std::size_t a_index)
        {
            const auto name = className(arg<void>(a_call, a_index));
            static constexpr std::array REFERENCES{ "TESObjectREFR", "Actor", "PlayerCharacter", "Hazard", "Explosion" };
            const bool is = name.ends_with("Projectile") || std::ranges::any_of(REFERENCES, [&](const char* a_class) {
                return name == a_class;
            });
            return is ? "" : std::format("argument {} is a {}, not a reference", a_index, name);
        }

        std::string is(const Call& a_call, const std::size_t a_index, const void* a_want, const std::string_view a_what)
        {
            return arg<void>(a_call, a_index) == a_want ? "" : std::format("argument {} isn't {}", a_index, a_what);
        }

        std::string isBool(const std::uint64_t a_value, const std::string_view a_what)
        {
            return (a_value & 0xFF) <= 1 ? "" : std::format("{} is {}, not a bool", a_what, a_value & 0xFF);
        }

        std::string isPoint(const Call& a_call, const std::size_t a_index)
        {
            const auto* point = arg<RE::NiPoint3>(a_call, a_index);
            return point && std::isfinite(point->x) && std::abs(point->x) < 1.0e7F && std::abs(point->z) < 1.0e7F ? "" : std::format("argument {} is no place", a_index);
        }

        /**
         * The first of some answers that names something wrong.
         */
        std::string first(const std::initializer_list<std::string> a_answers)
        {
            for (const auto& answer : a_answers) {
                if (!answer.empty()) {
                    return answer;
                }
            }
            return {};
        }

        /**
         * The largest and the smallest radius GetFireConeRadiusExtents gave, in radians.
         */
        std::string extents(const Call& a_call)
        {
            const auto* high = arg<float>(a_call, 1);
            const auto* low = arg<float>(a_call, 2);
            return low && high && *low >= 0.0F && *low <= *high && *high < 1.6F ? ""
                                                                                : std::format("its extents aren't in order: {} to {}", low ? *low : -1.0F, high ? *high : -1.0F);
        }

        template <class Id>
        std::uintptr_t address(const Id& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        std::vector<Watched> watchedBindings()
        {
            return {
                { { .binding = "Actor::Request360LOS",
                      .function = address(REL::RelocationID(425371, 2230188)),
                      .prologues = { "40534883EC20", "40534883EC20", "40534883EC20", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::PlayFireSound",
                      .function = address(REL::VariantID(831387, 2232492, 0xECD680)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), (c.args[2] & 0xFFFFFFFF) <= 4 ? "" : "its index is no equip index" });
                    } },
                { { .binding = "AIProcess::SetFurniture",
                      .function = address(REL::RelocationID(374187, 2232440)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), c.args[2] ? "" : "it has no handle" });
                    } },
                { { .binding = "AIProcess::SitOrSleep",
                      .function = address(REL::RelocationID(646262, 2232356)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), isBool(c.result, "its answer") });
                    } },
                { { .binding = "AIProcess::FindAttackData",
                      .function = address(REL::RelocationID(1024106, 2232006)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), c.args[2] && c.args[3] ? "" : "it lacks the event or the result", isBool(c.result, "its answer") });
                    } },
                { { .binding = "AimModel::GetFireConeRadiusExtents",
                      .function = address(REL::RelocationID(1391756, 2214973)),
                      .prologues = { "488BC448895810", "488BC45355", "488BC45355", "488BC448895810" } },
                    [](const Call& c) -> std::string {
                        return first({ extents(c) });
                    } },
                { { .binding = "ActorUtils::ShouldRedressForObject",
                      .function = address(REL::RelocationID(987365, 2227201)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[1] ? "" : "it has no object", isBool(c.result, "its answer") });
                    } },
                { { .binding = "PlayerCharacter::UpdateMapMarkerArray",
                      .function = address(REL::VariantID(518370, 2233162, 0xF25A90)),
                      .prologues = { "4883EC2848896C2440", "4883EC3848895C2440", "4883EC3848895C2440", "4883EC2848896C2440" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "PlayerCharacter") });
                    } },
                { { .binding = "TaskQueueInterface::QueueActorHitMe",
                      .function = address(REL::RelocationID(1142570, 2229193)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), c.args[2] ? "" : "it has no hit" });
                    } },
                { { .binding = "ExtraDataList::SetExtraFlag",
                      .function = address(REL::RelocationID(723287, 2190560)),
                      .prologues = { "48895C2410", "48895C2410", "48895C2410", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no list", isBool(c.args[2], "its third argument") });
                    } },
                { { .binding = "TESObjectREFR::CanCollectObject",
                      .function = address(REL::RelocationID(55415, 2201025)),
                      .prologues = { "40534883EC30", "40534883EC30", "40534883EC30", "40534883EC30" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESObjectREFR::InitAnimation",
                      .function = address(REL::RelocationID(1314665, 2201485)),
                      .prologues = { "40574883EC70", "40574883EC70", "40574883EC70", "40574883EC70" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0) });
                    } },
                { { .binding = "BGSConstructibleObject::RefHasRequiredItems",
                      .function = address(REL::RelocationID(107365, 2197320)),
                      .prologues = { "48895C2408", "48895C2410", "48895C2410", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 1), isBool(c.args[3], "its last argument"), isBool(c.result, "its answer") });
                    } },
                { { .binding = "TESTopic::GetMatchingInfo",
                      .function = address(REL::RelocationID(433331, 2208361)),
                      .prologues = { "40534883EC40", "40534883EC40", "40534883EC40", "40534883EC40" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "TESTopic"), c.args[1] ? isReference(c, 1) : "", c.result ? answersClass(c, "TESTopicInfo") : "" });
                    } },
                { { .binding = "TESObjectREFR_Events::SendHit",
                      .function = address(REL::VariantID(1133049, 2201638, 0x41E5E0)),
                      .prologues = { "40534881EC30010000", "40534881EC30010000", "40534881EC30010000", "40534881EC30010000" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no hit" });
                    } },
                { { .binding = "TESObjectREFR_Events::SendBookRead",
                      .function = address(REL::VariantID(503178, 2201567, 0x41D180)),
                      .prologues = { "4883EC38488B01", "4883EC38488B01", "4883EC38488B01", "4883EC38488B01" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no reference" });
                    } },
                { { .binding = "BGSAnimationSystemUtils::IsIdleLoading",
                      .function = address(REL::RelocationID(686648, 2236391)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isBool(c.result, "its answer") });
                    } },
                { { .binding = "SplineUtils::GetSplineSnapPointLocation",
                      .function = address(REL::RelocationID(1195302, 2195066)),
                      .prologues = { "48895C2420", "48895C2418", "48895C2418", "48895C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), isPoint(c, 2) });
                    } },
                { { .binding = "RadioManager::RegisterRadioTransmitterImpl",
                      .function = address(REL::RelocationID(498557, 2227696)),
                      .prologues = { "44884C2420", "488BC448897818", "488BC448897818", "44884C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ isReference(c, 0), c.args[2] ? isReference(c, 2) : "" });
                    } },
                { { .binding = "Projectile::GetMaterialAtImpact",
                      .function = address(REL::RelocationID(1176004, 2237041)),
                      .prologues = { "48895C2408", "48895C2408", "48895C2408", "48895C2408" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Projectile"), c.args[1] ? isReference(c, 1) : "", isPoint(c, 2), c.result ? answersClass(c, "BGSMaterialType") : "" });
                    } },
                { { .binding = "Projectile::IsValidImpact",
                      .function = address(REL::RelocationID(1509644, 2237061)),
                      .prologues = { "44894C2420", "48895C2410", "48895C2410", "44894C2420" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? isReference(c, 0) : "", isBool(c.result, "its answer") });
                    } },
                { { .binding = "Explosion::ApplyImpactDecals",
                      .function = address(REL::RelocationID(1540997, 2236666)),
                      .prologues = { "40554154488DAC24C8F3FFFF", "48894C2408", "48894C2408", "40554154488DAC24C8F3FFFF" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "Explosion") });
                    } },
                { { .binding = "BSFaceGenNiNode::UpdateAllChildrenMorphData",
                      .function = address(REL::RelocationID(213436, 2209481)),
                      .prologues = { "4C8BDC534881EC90000000", "4C8BDC534881EC90000000", "4C8BDC534881EC90000000", "4C8BDC534881EC90000000" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BSFaceGenNiNode"), isBool(c.args[1], "its argument") });
                    } },
                { { .binding = "BSGraphics::WaitBufferUntilReady",
                      .function = address(REL::RelocationID(21070, 2276803)),
                      .prologues = { "40534883EC20", "", "", "40534883EC20" } },
                    [](const Call& c) -> std::string {
                        return first({ c.args[0] ? "" : "it has no buffer", isBool(c.args[1], "its second argument") });
                    } },
                { { .binding = "BSParabolicCullingProcess::TestParabolicCulling",
                      .function = address(REL::RelocationID(580593, 2321127, 580593, 4507619)),
                      .prologues = { "F30F100AF30F104208", "F30F10224533C0", "F30F10224533C0", "F30F100AF30F104208" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "CullingProcess"), isPoint(c, 1), (c.result & 0xFFFFFFFF) <= 3 ? "" : "its answer is above 3" });
                    } },
                { { .binding = "BSDismember::AttachSkinPart",
                      .function = address(REL::RelocationID(275531, 2196672)),
                      .prologues = { "488BC448895010", "4889542410", "4889542410", "488BC448895010" } },
                    [](const Call& c) -> std::string {
                        return first({ endsIn(c, 0, "TriShape"), c.args[1] ? endsIn(c, 1, "Node") : "" });
                    } },
                { { .binding = "BSConnectPoint::FindOrCreateNode",
                      .function = address(REL::RelocationID(629285, 2277627)),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        return first({ isNode(c.args[0], "argument 0"), c.result ? isNode(c.result, "its answer") : "" });
                    } },
                { { .binding = "AiFormulas::CalculateDetectionFormula",
                      .function = address(REL::RelocationID(1267425, 2208963)),
                      .prologues = { "488BC448895808", "488BC448895808", "488BC448895808", "488BC448895808" } },
                    [](const Call& c) -> std::string {
                        const auto* data = arg<RE::DetectionFormulaData>(c, 2);
                        const bool filled = data && data->targetDistance >= 0.0F && std::isfinite(data->visualDetectionLevel) && std::isfinite(data->soundDetectionLevel);
                        return first({ isReference(c, 0), isReference(c, 1), filled ? "" : "its data's distance and levels aren't filled" });
                    } },
                { { .binding = "RadioManager::RadioSound",
                      .function = address(REL::RelocationID(359086, 2227676)),
                      .prologues = { "488BC44C894018", "488BC44C894018", "488BC44C894018", "488BC44C894018" },
                      .shape = re::WatchShape::ThreeIntsFloat },
                    [](const Call& c) -> std::string {
                        const auto* scene = RE::TESForm::GetFormByID(static_cast<std::uint32_t>(c.args[0]));
                        return first({ scene && scene->GetFormType() == RE::ENUM_FORM_ID::kSCEN ? "" : "argument 0 is no scene's form ID",
                            isReference(c, 1),
                            isClass(c, 2, "BGSSoundDescriptorForm") });
                    } },
                { { .binding = "RadioManager::StopSceneSounds",
                      .function = address(REL::RelocationID(674538, 2227678)),
                      .prologues = { "48895C2418", "48895C2418", "48895C2418", "48895C2418" } },
                    [](const Call& c) -> std::string {
                        const auto* scene = RE::TESForm::GetFormByID(static_cast<std::uint32_t>(c.args[0]));
                        return scene && scene->GetFormType() == RE::ENUM_FORM_ID::kSCEN ? "" : "argument 0 is no scene's form ID";
                    } },
                { { .binding = "BGSScene::DisplayPlayerSpeechChallenge",
                      .function = address(REL::RelocationID(1526859, 2206872)),
                      .prologues = { "48895C2410", "4889742420", "4889742420", "48895C2410" } },
                    [](const Call& c) -> std::string {
                        return first({ isClass(c, 0, "BGSScene"), isBool(c.result, "its answer") });
                    } },
            };
        }

        std::vector<std::unique_ptr<Judged>>& judgedCalls()
        {
            static std::vector<std::unique_ptr<Judged>> judged;
            return judged;
        }

        /**
         * Writes the watches, once a session, and has each judge its first calls while they run.
         */
        std::vector<Watched>& watchAll(const bool a_atLoad)
        {
            static auto bindings = watchedBindings();
            auto& judged = judgedCalls();
            if (!judged.empty()) {
                return bindings;
            }
            for (const auto& binding : bindings) {
                auto& own = *judged.emplace_back(std::make_unique<Judged>());
                auto& watch = re::installWatch(binding.spec, a_atLoad);
                if (!watch.written()) {
                    continue;
                }
                watch.setAfter([&own, why = binding.why](const Call& a_call) {
                    if (r26_common::isOwnCall) {
                        ++own.own;
                        return;
                    }
                    if (own.held.load(std::memory_order_relaxed) >= JUDGED_CALLS) {
                        return;
                    }
                    const auto wrong = why(a_call);
                    const std::scoped_lock lock(own.lock);
                    if (wrong.empty()) {
                        ++own.held;
                    } else if (own.wrong.empty()) {
                        own.wrong = wrong;
                    }
                });
            }
            return bindings;
        }

        Step watch(Context& ctx)
        {
            const auto& bindings = watchAll(false);
            if (ctx.step() < 30) {
                return Step::next();
            }
            std::uint32_t seen = 0;
            std::string wrong;
            for (std::size_t i = 0; i < bindings.size(); ++i) {
                const auto& installed = re::installWatch(bindings[i].spec);
                const std::string name(bindings[i].spec.binding);
                if (!installed.written()) {
                    ctx.note(name, "no hook: " + installed.failure());
                    continue;
                }
                auto& judged = *judgedCalls()[i];
                const std::scoped_lock lock(judged.lock);
                ctx.note(name, std::format("{} calls", installed.calls() - judged.own.load()));
                if (!judged.wrong.empty()) {
                    wrong += std::format("{}{}: {} ({} calls held)", wrong.empty() ? "" : "; ", name, judged.wrong, judged.held.load());
                } else if (judged.held > 0) {
                    ++seen;
                }
            }
            if (!wrong.empty()) {
                return Step::fail(wrong);
            }
            return seen ? Step::pass(std::format("{} of {} bindings seen, each called as declared", seen, bindings.size())) : Step::skip("the engine called none of them");
        }
    }

    REBENCH_PROBE("R26", "watch-calls", Safety::Mutating,
        {
            .kind = Kind::Load,
            .frameBudget = 60,
            .description = "the engine's own calls of the round's bindings that no other probe calls, since the game started, each judged by its arguments while it ran: run it "
                           "after the scenes that make them",
            .atLoad =
                [] {
                    watchAll(true);
                },
        },
        watch);
}
