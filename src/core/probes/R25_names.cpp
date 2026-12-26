// Round 25 (R25), names: members that got their name and type from round 25's held groups, read where a live object has them:
// extra data on every loaded form, the world's materials, lights and extra data, the sky, the cameras, the story teller, the
// input devices, and an effect's event.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSStoryManagerTreeForm.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSInputDeviceManager.h"
#include "RE/Bethesda/BSLight.h"
#include "RE/Bethesda/BSShaderManager.h"
#include "RE/Bethesda/BSShaderMaterial.h"
#include "RE/Bethesda/BSShaderProperty.h"
#include "RE/Bethesda/ShadowSceneNode.h"
#include "RE/Bethesda/Sky.h"
#include "RE/Bethesda/SkyObject.h"
#include "RE/Bethesda/TESCamera.h"
#include "RE/NetImmerse/NiExtraData.h"
#include "RE/NetImmerse/NiLight.h"

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R26_common.h"

namespace re_bench::probe::r25_names
{
    namespace
    {
        using namespace d_common;
        using r26_common::Checks;
        using r26_common::Heard;
        using r26_common::isNear;

        /**
         * How often each member was read and how often it didn't fit, with the first misfit.
         */
        class Census
        {
        public:
            void that(const std::string_view a_member, const bool a_fits, const std::string_view a_seen)
            {
                auto& entry = _entries[std::string(a_member)];
                ++entry.seen;
                if (!a_fits && ++entry.wrong == 1) {
                    entry.first = a_seen;
                }
            }

            /**
             * a_object must be of a class whose RTTI name holds a_class; null fits where a_mayBeNull, uncounted.
             */
            void isClass(const std::string_view a_member, const void* a_object, const std::string_view a_class, const bool a_mayBeNull = true)
            {
                if (!a_object && a_mayBeNull) {
                    return;
                }
                const auto name = a_object ? className(a_object) : std::string("null");
                that(a_member, name.contains(a_class), name);
            }

            /**
             * Notes every member; the probe fails with those that didn't fit, or when none of a_needed was there to read.
             */
            Step result(Context& ctx, const std::vector<std::string_view>& a_needed) const
            {
                std::string wrong;
                for (const auto& [name, entry] : _entries) {
                    ctx.note(name, entry.wrong ? std::format("WRONG: {} of {}, first {}", entry.wrong, entry.seen, entry.first) : std::format("{} fit", entry.seen));
                    if (entry.wrong) {
                        wrong += std::format("{}{}: {}", wrong.empty() ? "" : "; ", name, entry.first);
                    }
                }
                for (const auto name : a_needed) {
                    if (!_entries.contains(std::string(name))) {
                        wrong += std::format("{}{} on nothing", wrong.empty() ? "" : "; ", name);
                    }
                }
                return wrong.empty() ? Step::pass(std::format("{} members", _entries.size())) : Step::fail(wrong);
            }

        private:
            struct Entry
            {
                std::uint32_t seen = 0;
                std::uint32_t wrong = 0;
                std::string first;
            };

            std::map<std::string, Entry> _entries;
        };

        // ------------------------------------------------------------------------------------------------ extra data

        void readCell(Census& a_census, RE::TESObjectCELL& a_cell, const RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraCellImageSpace>()) {
                a_census.isClass("ExtraCellImageSpace::imageSpace", extra->imageSpace, "TESImageSpace");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCellMusicType>()) {
                a_census.isClass("ExtraCellMusicType::musicType", extra->musicType, "BGSMusicType");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCellAcousticSpace>()) {
                a_census.isClass("ExtraCellAcousticSpace::acousticSpace", extra->acousticSpace, "BGSAcousticSpace");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCellGodRays>()) {
                a_census.isClass("ExtraCellGodRays::godRays", extra->godRays, "BGSGodRays");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCellWaterEnvMap>()) {
                a_census.isClass("ExtraCellWaterEnvMap::waterEnvMap", &extra->waterEnvMap, "TESTexture");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraCell3D>()) {
                a_census.isClass("ExtraCell3D::cellNode", extra->cellNode.get(), "Node");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRegionList>()) {
                const auto* list = a_cell.GetRegionList(false);
                a_census.that("ExtraRegionList::regionList", extra->regionList == list, "not what GetRegionList gives");
            }
        }

        void readReference(Census& a_census, const RE::ExtraDataList& a_list)
        {
            if (const auto* extra = a_list.GetByType<RE::ExtraLocationRefType>()) {
                for (const auto* type : extra->locationRefTypes) {
                    a_census.isClass("ExtraLocationRefType::locationRefTypes", type, "BGSLocationRefType", false);
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPrimitive>()) {
                a_census.isClass("ExtraPrimitive::primitive", extra->primitive, "BGSPrimitive", false);
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraPromotedRef>()) {
                for (const auto* owner : extra->promotedRefOwners) {
                    a_census.that("ExtraPromotedRef::promotedRefOwners", owner && RE::TESForm::GetFormByID(owner->GetFormID()) == owner, "not a form of the game's");
                }
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraEnchantment>()) {
                a_census.isClass("ExtraEnchantment::enchantment", extra->enchantment, "EnchantmentItem");
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraRank>()) {
                a_census.that("ExtraRank::rank", extra->rank < 256, std::format("{}", extra->rank));
            }
            if (const auto* extra = a_list.GetByType<RE::ExtraScale>()) {
                a_census.that("ExtraScale::scale", extra->scale > 0.0F && extra->scale < 100.0F, std::format("{}", extra->scale));
            }
        }

        /**
         * The extra data of every cell and reference the game has.
         */
        Step extraData(Context& ctx)
        {
            Census census;
            const auto [forms, lock] = RE::TESForm::GetAllForms();
            std::vector<RE::TESForm*> all;
            {
                const RE::BSAutoReadLock guard{ lock.get() };
                all.reserve(forms->size());
                for (const auto& [id, form] : *forms) {
                    if (form && (form->Is(RE::ENUM_FORM_ID::kCELL) || form->IsReference())) {
                        all.push_back(form);
                    }
                }
            }
            for (auto* form : all) {
                if (auto* cell = form->As<RE::TESObjectCELL>()) {
                    if (cell->extraList) {
                        readCell(census, *cell, *cell->extraList);
                    }
                } else if (const auto* reference = form->As<RE::TESObjectREFR>(); reference && reference->extraList) {
                    readReference(census, *reference->extraList);
                }
            }
            ctx.note("forms", std::format("{} cells and references", all.size()));
            return census.result(ctx,
                { "ExtraCellImageSpace::imageSpace", "ExtraCellMusicType::musicType", "ExtraLocationRefType::locationRefTypes", "ExtraPrimitive::primitive" });
        }

        REBENCH_PROBE("R25", "names-extradata", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the named members of extra data on every cell and reference of the game, by RTTI, GetRegionList and form",
            },
            [](Context& ctx) -> Step {
                return extraData(ctx);
            });

        // ------------------------------------------------------------------------------------------------- the scene

        /**
         * Calls a_visit on a_root and everything under it.
         */
        template <class Visit>
        void walk(RE::NiAVObject* a_root, Visit a_visit)
        {
            std::vector<RE::NiAVObject*> queue{ a_root };
            for (std::size_t i = 0; i < queue.size() && i < 50000; ++i) {
                if (!queue[i]) {
                    continue;
                }
                a_visit(*queue[i]);
                if (auto* node = queue[i]->IsNode()) {
                    for (auto& child : node->GetRuntimeData().children) {
                        queue.push_back(child.get());
                    }
                }
            }
        }

        void readMaterial(Census& a_census, RE::BSShaderProperty& a_property, const std::string& a_class)
        {
            auto* material = a_property.material;
            const auto name = className(material);
            constexpr std::string_view TEXTURE = "Texture";
            if (name == "BSLightingShaderMaterialEnvmap") {
                const auto& own = *static_cast<const RE::BSLightingShaderMaterialEnvmap*>(material);
                a_census.isClass(name + "::envTexture", own.envTexture.get(), TEXTURE);
                a_census.isClass(name + "::envMaskTexture", own.envMaskTexture.get(), TEXTURE);
                a_census.that(name + "::envMapScale", own.envMapScale >= 0.0F && own.envMapScale < 1000.0F, std::format("{}", own.envMapScale));
            } else if (name == "BSLightingShaderMaterialEye") {
                a_census.isClass(name + "::envTexture", static_cast<const RE::BSLightingShaderMaterialEye*>(material)->envTexture.get(), TEXTURE);
            } else if (name == "BSLightingShaderMaterialGlowmap") {
                a_census.isClass(name + "::glowTexture", static_cast<const RE::BSLightingShaderMaterialGlowmap*>(material)->glowTexture.get(), TEXTURE);
            } else if (name == "BSLightingShaderMaterialFace") {
                a_census.isClass(name + "::faceTexture", static_cast<const RE::BSLightingShaderMaterialFace*>(material)->faceTexture.get(), TEXTURE);
            } else if (name == "BSLightingShaderMaterialLODLandscape") {
                const auto& own = *static_cast<const RE::BSLightingShaderMaterialLODLandscape*>(material);
                a_census.isClass(name + "::parentDiffuseTexture", own.parentDiffuseTexture.get(), TEXTURE);
                a_census.isClass(name + "::parentNormalTexture", own.parentNormalTexture.get(), TEXTURE);
                a_census.isClass(name + "::landscapeNoiseTexture", own.landscapeNoiseTexture.get(), TEXTURE);
                a_census.isClass(name + "::landscapeDetailNormalTexture", own.landscapeDetailNormalTexture.get(), TEXTURE);
            } else if (name == "BSLightingShaderMaterialLandscape") {
                const auto& own = *static_cast<const RE::BSLightingShaderMaterialLandscape*>(material);
                a_census.that(name + "::landscapeTextureCount", own.landscapeTextureCount <= 3, std::format("{}", own.landscapeTextureCount));
                for (std::uint32_t i = 0; i < 3; ++i) {
                    a_census.isClass(name + "::landscapeDiffuseTextures", own.landscapeDiffuseTextures[i].get(), TEXTURE);
                    a_census.isClass(name + "::landscapeNormalTextures", own.landscapeNormalTextures[i].get(), TEXTURE);
                    a_census.isClass(name + "::landscapeSmoothSpecTextures", own.landscapeSmoothSpecTextures[i].get(), TEXTURE);
                    a_census.that(name + "::wetnessSpecScale",
                        std::isfinite(own.wetnessSpecScale[i]) && std::abs(own.wetnessSpecScale[i]) < 1000.0F,
                        std::format("{}", own.wetnessSpecScale[i]));
                }
                a_census.isClass(name + "::landscapeLODBlendTexture", own.landscapeLODBlendTexture.get(), TEXTURE);
                a_census.isClass(name + "::landscapeNoiseTexture", own.landscapeNoiseTexture.get(), TEXTURE);
                a_census.isClass(name + "::landscapeDetailNormalTexture", own.landscapeDetailNormalTexture.get(), TEXTURE);
            }
            if (a_class == "BSSkyShaderProperty") {
                const auto& own = static_cast<const RE::BSSkyShaderProperty&>(a_property);
                a_census.isClass(a_class + "::secondTexture", own.secondTexture.get(), TEXTURE);
                a_census.isClass(a_class + "::thirdTexture", own.thirdTexture.get(), TEXTURE);
                a_census.that(a_class + "::fadeValue", own.fadeValue >= -0.01F && own.fadeValue <= 1.01F, std::format("{}", own.fadeValue));
            } else if (a_class == "BSWaterShaderProperty") {
                const auto& normal = static_cast<const RE::BSWaterShaderProperty&>(a_property).waterPlane.normal;
                const float length = std::sqrt(normal.x * normal.x + normal.y * normal.y + normal.z * normal.z);
                a_census.that(a_class + "::waterPlane", isNear(length, 1.0F, 0.01F), std::format("a normal of {}", length));
            }
        }

        void readExtras(Census& a_census, RE::NiAVObject& a_object)
        {
            for (std::uint32_t i = 0; a_object.extra && i < a_object.extra->size(); ++i) {
                const auto* extra = (*a_object.extra)[i];
                const auto name = className(extra);
                if (name == "NiFloatsExtraData") {
                    const auto& own = *static_cast<const RE::NiFloatsExtraData*>(extra);
                    a_census.that(name + "::data",
                        own.size < 0x1000 && (own.size == 0 || (own.data && std::all_of(
                                                                                own.data,
                                                                                own.data + own.size,
                                                                                [](const float a_value) {
                                                                                    return std::isfinite(a_value);
                                                                                }))),
                        std::format("{} values", own.size));
                } else if (name == "NiIntegersExtraData") {
                    const auto& own = *static_cast<const RE::NiIntegersExtraData*>(extra);
                    a_census.that(name + "::data", own.size < 0x1000 && (own.size == 0 || own.data), std::format("{} values", own.size));
                } else if (name == "NiStringsExtraData") {
                    const auto& own = *static_cast<const RE::NiStringsExtraData*>(extra);
                    std::string first;
                    const bool sane = own.size < 0x1000 && (own.size == 0 || own.data);
                    for (std::uint32_t j = 0; sane && j < own.size; ++j) {
                        first += std::string(own.data[j] ? own.data[j] : "") + ",";
                    }
                    a_census.that(name + "::data",
                        sane && std::ranges::all_of(first,
                                    [](const char a_char) {
                                        return a_char >= ' ' && a_char <= '~';
                                    }),
                        std::format("{}: {}", own.size, first));
                } else if (name == "BSFaceGenBaseMorphExtraData") {
                    const auto& own = *static_cast<const RE::BSFaceGenBaseMorphExtraData*>(extra);
                    const auto* shape = a_object.IsTriShape();
                    const auto vertices = shape ? shape->GetTriShapeRuntimeData().numVertices : 0U;
                    a_census.that(name + "::vertexCount",
                        (own.vertexCount == 0 || own.vertexCount == vertices) && own.modelVertexCount >= own.vertexCount && own.vertexData,
                        std::format("{} and {} of {}", own.vertexCount, own.modelVertexCount, vertices));
                }
            }
        }

        void readLights(Census& a_census, const RE::ShadowSceneNode& a_scene)
        {
            const auto associations = [&](const RE::BSLight& a_light) {
                a_census.that("BSLight::associationHead",
                    (a_light.associationHead == nullptr) == (a_light.associationCount == 0) && (a_light.associationTail == nullptr) == (a_light.associationCount == 0),
                    std::format("{} of them, head {}, tail {}", a_light.associationCount, a_light.associationHead != nullptr, a_light.associationTail != nullptr));
            };
            for (const auto* list : { &a_scene.nonShadowLights, &a_scene.shadowLights }) {
                for (const auto& light : *list) {
                    if (light) {
                        associations(*light);
                    }
                }
            }
            if (a_scene.sunLight && className(a_scene.sunLight->light.get()) == "NiDirectionalLight") {
                const auto& direction = static_cast<const RE::NiDirectionalLight*>(a_scene.sunLight->light.get())->direction;
                const float length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
                a_census.that("NiDirectionalLight::direction", isNear(length, 1.0F, 0.01F), std::format("{} long", length));
            }
            if (const auto* sun = a_scene.directionalShadowLight) {
                a_census.isClass("BSShadowDirectionalLight::shadowCamera", sun->shadowCamera.get(), "NiCamera");
                a_census.isClass("BSShadowDirectionalLight::cullingProcess", sun->cullingProcess, "BSGeometryListCullingProcess");
                const auto& splits = sun->splitDistances;
                a_census.that("BSShadowDirectionalLight::splitDistances",
                    std::ranges::all_of(splits,
                        [](const float a_split) {
                            return std::isfinite(a_split) && a_split >= 0.0F;
                        }),
                    std::format("{} {} {} {}", splits[0], splits[1], splits[2], splits[3]));
            }
        }

        void readSky(Census& a_census)
        {
            const auto* sky = RE::Sky::GetSingleton();
            if (!sky) {
                return;
            }
            if (const auto* clouds = sky->clouds) {
                a_census.that("Clouds::numLayers", clouds->numLayers <= 32, std::format("{}", clouds->numLayers));
                for (std::uint32_t i = 0; i < std::min<std::uint32_t>(clouds->numLayers, 32); ++i) {
                    a_census.isClass("Clouds::clouds", clouds->clouds[i].get(), "TriShape");
                    a_census.isClass("Clouds::incomingTextures", clouds->incomingTextures[i].get(), "Texture");
                    a_census.that("Clouds::alphas", clouds->alphas[i] >= 0.0F && clouds->alphas[i] <= 1.01F, std::format("{} at {}", clouds->alphas[i], i));
                }
            }
            if (const auto* stars = sky->stars) {
                a_census.isClass("Stars::starsNode", stars->starsNode.get(), "Node");
                a_census.that("Stars::alpha", stars->alpha >= 0.0F && stars->alpha <= 1.01F, std::format("{}", stars->alpha));
            }
            if (sky->root) {
                walk(sky->root.get(), [&](RE::NiAVObject& a_object) {
                    if (auto* geometry = a_object.IsGeometry()) {
                        auto* property = geometry->GetRuntimeData().properties[1].get();
                        const auto name = className(property);
                        if (name.ends_with("ShaderProperty")) {
                            readMaterial(a_census, *static_cast<RE::BSShaderProperty*>(property), name);
                        }
                    }
                });
            }
        }

        /**
         * The world's scene, the player's 3D and the sky.
         */
        Step scene(Context& ctx)
        {
            auto* state = RE::BSShaderManager::State::GetSingleton();
            auto* root = state ? state->GetShadowSceneNode(RE::BSShaderManager::eSceneGraphEnum::kWorld) : nullptr;
            if (className(root) != "ShadowSceneNode") {
                return Step::fail("the world's scene root is a " + className(root));
            }
            Census census;
            const auto read = [&](RE::NiAVObject& a_object) {
                readExtras(census, a_object);
                if (className(&a_object) == "BSFaceGenNiNode") {
                    census.isClass("BSFaceGenNiNode::faceGenAnimationData", static_cast<const RE::BSFaceGenNiNode&>(a_object).faceGenAnimationData, "BSFaceGenAnimationData");
                }
                if (auto* geometry = a_object.IsGeometry()) {
                    auto* property = geometry->GetRuntimeData().properties[1].get();
                    const auto name = className(property);
                    if (name.ends_with("ShaderProperty")) {
                        readMaterial(census, *static_cast<RE::BSShaderProperty*>(property), name);
                    }
                }
            };
            walk(root, read);
            walk(RE::PlayerCharacter::GetSingleton()->Get3D(false), read);
            readLights(census, *root);
            readSky(census);
            return census.result(ctx, { "BSLightingShaderMaterialEnvmap::envTexture", "BSLight::associationHead", "NiDirectionalLight::direction" });
        }

        REBENCH_PROBE("R25", "names-scene", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "the named members of the materials, shader properties, extra data and lights in the world's scene, and of the sky's objects, by RTTI and range",
            },
            [](Context& ctx) -> Step {
                return scene(ctx);
            });

        // ------------------------------------------------------------------------------------------------ singletons

        void checkStories(Checks& a_checks)
        {
            const auto& teller = *RE::BGSStoryTeller::GetSingleton();
            std::uint32_t started = 0;
            std::uint32_t running = 0;
            for (auto* quest : teller.runningQuests) {
                const bool isQuest = quest && quest->Is(RE::ENUM_FORM_ID::kQUST);
                started += isQuest && teller.GetIsQuestStarted(quest) ? 1 : 0;
                running += isQuest && quest->IsRunning() ? 1 : 0;
            }
            const auto count = teller.runningQuests.size();
            a_checks.that(count > 0 && started == count && running * 2 > count,
                "BGSStoryTeller::runningQuests",
                std::format("{}, {} started by GetIsQuestStarted, {} running", count, started, running));
            const auto quests = [](const RE::BSTArray<RE::TESQuest*>& a_quests) {
                return std::ranges::all_of(a_quests, [](const RE::TESQuest* a_quest) {
                    return a_quest && a_quest->Is(RE::ENUM_FORM_ID::kQUST);
                });
            };
            a_checks.that(quests(teller.queuedStartQuests) && quests(teller.queuedStopQuests) && quests(teller.infoClearQuests) && quests(teller.helloTopicQuests) &&
                              quests(teller.greetingTopicQuests),
                "BGSStoryTeller's other quest arrays",
                std::format("{} to start, {} to stop, {} to clear, {} with a hello, {} with a greeting",
                    teller.queuedStartQuests.size(),
                    teller.queuedStopQuests.size(),
                    teller.infoClearQuests.size(),
                    teller.helloTopicQuests.size(),
                    teller.greetingTopicQuests.size()));
            a_checks.that(teller.startUpQuestsInitted, "BGSStoryTeller::startUpQuestsInitted", std::format("{}", teller.startUpQuestsInitted));
            a_checks.note("BGSStoryTeller::questStageWaitMap", std::format("{} quests wait", teller.questStageWaitMap.size()));
        }

        void checkCameras(Checks& a_checks)
        {
            const auto& camera = *RE::PlayerCamera::GetSingleton();
            const auto* first = static_cast<const RE::FirstPersonState*>(camera.cameraStates[RE::CameraStates::kFirstPerson].get());
            const auto control = first && first->firstPersonPOVControl ? className(first->firstPersonPOVControl) : std::string("null");
            const auto object = first && first->firstPersonCameraObject ? className(first->firstPersonCameraObject) : std::string("null");
            a_checks.that(first && (control == "null" || control.contains("Node")) && (object == "null" || object.starts_with("Ni") || object.starts_with("BS")),
                "FirstPersonState::firstPersonPOVControl, firstPersonCameraObject",
                std::format("a {} named {}, a {}", control, control == "null" ? "" : first->firstPersonPOVControl->name.c_str(), object));
            const auto* dialogue = static_cast<const RE::DialogueCameraState*>(camera.cameraStates[RE::CameraStates::kDialogue].get());
            const auto range = [](const auto a_action) {
                return a_action >= 0 && a_action < 4;
            };
            a_checks.that(dialogue && (dialogue->cameraPath != nullptr) == (dialogue->cameraList != nullptr) && range(dialogue->dialogueCameraAction) &&
                              range(dialogue->dialogueNewCameraAction) && !dialogue->playerControlsReenabled,
                "DialogueCameraState (no scene)",
                dialogue ? std::format("path {}, list {}, actions {} and {}, controls given back {}",
                               dialogue->cameraPath != nullptr,
                               dialogue->cameraList != nullptr,
                               dialogue->dialogueCameraAction,
                               dialogue->dialogueNewCameraAction,
                               dialogue->playerControlsReenabled)
                         : "no state");
        }

        void checkInput(Checks& a_checks)
        {
            const auto* input = RE::BSInputDeviceManager::GetSingleton();
            const auto* pad = input ? static_cast<const RE::BSGamepadDevice*>(input->GetGamepad()) : nullptr;
            a_checks.that(pad && pad->forceGamepadID >= -1 && pad->forceGamepadID < 4 && pad->connected == input->IsGamepadConnected(),
                "BSGamepadDevice::forceGamepadID, connected",
                pad ? std::format("{}, connected {} and {} by IsGamepadConnected", pad->forceGamepadID, pad->connected, input->IsGamepadConnected()) : "no gamepad");
            const auto* keyboard =
                input ? static_cast<const RE::BSPCKeyboardDevice*>(input->devices[std::to_underlying(RE::BSInputDeviceManager::BS_DEVICES::kKeyboard)]) : nullptr;
            const auto* bytes = keyboard ? reinterpret_cast<const std::uint8_t*>(keyboard->currKeyStates) : nullptr;
            a_checks.that(bytes && std::all_of(bytes,
                                       bytes + sizeof(keyboard->currKeyStates),
                                       [](const std::uint8_t a_state) {
                                           return a_state <= 1;
                                       }),
                "BSPCKeyboardDevice::currKeyStates",
                bytes ? std::format("{} keys down", std::count(bytes, bytes + sizeof(keyboard->currKeyStates), std::uint8_t{ 1 })) : "no keyboard");
        }

        void checkCasters(Checks& a_checks)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            std::uint32_t seen = 0;
            std::string wrong;
            for (const auto* caster : player.magicCasters) {
                if (caster) {
                    ++seen;
                    if (const auto name = className(&caster->castingArtData); name != "RefAttachTechniqueInput") {
                        wrong = name;
                    }
                }
            }
            a_checks.that(seen > 0 && wrong.empty(), "ActorMagicCaster::castingArtData", std::format("{} casters{}{}", seen, wrong.empty() ? "" : ", one's is a ", wrong));
        }

        /**
         * The tint templates of the player's race: each mask and texture set names textures, and blends in one of the known ways.
         */
        void checkTints(Checks& a_checks)
        {
            std::uint32_t masks = 0;
            std::uint32_t sets = 0;
            std::string wrong;
            const auto judge = [&wrong](const RE::BSFixedString& a_texture, const std::uint32_t a_blend, const std::uint16_t a_id) {
                const std::string_view path = a_texture.c_str();
                if ((!path.empty() && !path.ends_with(".dds") && !path.ends_with(".DDS")) || a_blend > 4) {
                    wrong = std::format("{} has \"{}\", blend {}", a_id, path, a_blend);
                }
                return !path.empty();
            };
            for (const auto* face : RE::PlayerCharacter::GetSingleton()->race->faceRelatedData) {
                for (const auto* group : face && face->tintingTemplate ? face->tintingTemplate->groups : RE::BSTArray<RE::BGSCharacterTint::Template::Group*>()) {
                    for (const auto* entry : group->entries) {
                        const auto name = className(entry);
                        if (name.ends_with("Mask")) {
                            const auto& mask = *static_cast<const RE::BGSCharacterTint::Template::Mask*>(entry);
                            masks += judge(mask.maskTexture, mask.blendOp, mask.uniqueID);
                        } else if (name.ends_with("TextureSet")) {
                            const auto& set = *static_cast<const RE::BGSCharacterTint::Template::TextureSet*>(entry);
                            sets += judge(set.diffuseTexture, set.blendOp, set.uniqueID);
                            judge(set.normalTexture, set.blendOp, set.uniqueID);
                            judge(set.specularTexture, set.blendOp, set.uniqueID);
                            if (!(set.defaultValue >= 0.0F && set.defaultValue <= 1.0F)) {
                                wrong = std::format("{} has the default {}", set.uniqueID, set.defaultValue);
                            }
                        }
                    }
                }
            }
            a_checks.that(masks > 0 && wrong.empty(),
                "BGSCharacterTint::Template::Mask::maskTexture",
                std::format("{} name a texture{}{}", masks, wrong.empty() ? "" : "; ", wrong));
            a_checks.that(sets > 0 && wrong.empty(),
                "BGSCharacterTint::Template::TextureSet::diffuseTexture",
                std::format("{} name a texture{}{}", sets, wrong.empty() ? "" : "; ", wrong));
        }

        REBENCH_PROBE("R25", "names-singletons", Safety::Safe,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 5,
                .description =
                    "the named members of the story teller, the first person and dialogue camera states, the gamepad, the keyboard, the player's casters and his race's tints, "
                    "against GetIsQuestStarted, IsRunning, IsGamepadConnected and RTTI",
            },
            [](Context& ctx) -> Step {
                Checks checks;
                checkStories(checks);
                checkCameras(checks);
                checkInput(checks);
                checkCasters(checks);
                checkTints(checks);
                checks.report(ctx);
                return checks.result();
            });

        // --------------------------------------------------------------------------------------------------- effects

        struct EffectRun
        {
            RE::ObjectRefHandle settler;
            std::shared_ptr<Heard<RE::TESActiveEffectApplyRemoveEvent>> effects;
            std::shared_ptr<Heard<RE::TESSpellCastEvent>> casts;
            std::vector<RE::EffectSetting*> flagged;
            std::uint32_t since = 0;
            std::uint32_t phase = 0;
        };

        /**
         * Med-X cast by a settler on himself and dispelled: the event that says so, both times. The game sends it only for an
         * effect whose form has flag 22, which Med-X's effects have for the run.
         */
        Step effects(Context& ctx)
        {
            constexpr std::uint32_t MED_X = 0x33779;
            constexpr auto INSTANT = static_cast<RE::MagicSystem::CastingSource>(3);
            constexpr std::uint32_t SENDS_EVENT = 1U << 22;
            auto& run = ctx.state<EffectRun>();
            const auto finish = [&](Step a_outcome) {
                run.effects.reset();
                run.casts.reset();
                for (auto* setting : run.flagged) {
                    setting->formFlags &= ~SENDS_EVENT;
                }
                removeSettler(ctx, run.settler);
                return a_outcome;
            };
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return run.settler ? Step::next() : Step::fail("the settler wasn't placed");
            }
            const auto reference = run.settler.get();
            auto* actor = reference ? reference->As<RE::Actor>() : nullptr;
            auto* medX = RE::TESForm::GetFormByID<RE::AlchemyItem>(MED_X);
            if (!actor || !medX) {
                return finish(Step::fail("the settler or Med-X is gone"));
            }
            if (run.phase == 0) {
                if (!actor->Get3D() || ctx.step() < 30) {
                    return ctx.step() < 400 ? Step::next() : finish(Step::fail("his 3D never loaded"));
                }
                for (const auto* item : medX->listOfEffects) {
                    auto* setting = item ? item->effectSetting : nullptr;
                    if (setting && (setting->formFlags & SENDS_EVENT) == 0) {
                        setting->formFlags |= SENDS_EVENT;
                        run.flagged.push_back(setting);
                    }
                }
                run.effects = std::make_shared<Heard<RE::TESActiveEffectApplyRemoveEvent>>(RE::TESActiveEffectApplyRemoveEvent::GetEventSource());
                run.casts = std::make_shared<Heard<RE::TESSpellCastEvent>>(RE::TESSpellCastEvent::GetEventSource());
                actor->GetMagicCaster(INSTANT)->CastSpellImmediate(medX, true, actor, 1.0F, false, 0.0F, actor);
                run.phase = 1;
                run.since = ctx.step();
                return Step::next();
            }
            std::uint32_t applied = 0;
            std::uint32_t removed = 0;
            std::uint32_t uniqueID = 0;
            for (const auto& event : run.effects->events()) {
                if (event.targetRef == reference && event.casterRef == reference) {
                    ++(event.applied ? applied : removed);
                    uniqueID = event.activeEffectUniqueID;
                }
            }
            if (run.phase == 1) {
                if (applied == 0) {
                    return ctx.step() - run.since < 90 ? Step::next() : finish(Step::fail("no event says the effect is on"));
                }
                actor->Dispel(medX, RE::ActorHandle{}, nullptr);
                run.phase = 2;
                run.since = ctx.step();
                return Step::next();
            }
            if (removed == 0 && ctx.step() - run.since < 90) {
                return Step::next();
            }
            std::string casts;
            for (const auto& event : run.casts->events()) {
                casts += std::format("{:08X} by {:08X}; ", event.spellFormID, event.ref ? event.ref->GetFormID() : 0);
            }
            ctx.note("TESActiveEffectApplyRemoveEvent", std::format("{} applied, {} removed, unique ID {}", applied, removed, uniqueID));
            ctx.note("TESSpellCastEvent", casts.empty() ? "none" : casts);
            return finish(removed > 0 ? Step::pass() : Step::fail("no event says the effect is off"));
        }

        REBENCH_PROBE("R25", "names-effect-event", Safety::Mutating,
            {
                .kind = Kind::Layout,
                .needs = { "world" },
                .frameBudget = 700,
                .description = "Med-X cast by a settler of the probe's on himself and dispelled: TESActiveEffectApplyRemoveEvent names him twice, applied true and false",
            },
            [](Context& ctx) -> Step {
                return effects(ctx);
            });
    }
}
