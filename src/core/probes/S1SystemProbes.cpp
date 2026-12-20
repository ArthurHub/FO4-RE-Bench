// Slice S1: the layouts of the graphics, UI, script and resource classes, checked on the engine's own objects.

#include "core/common/CommonUtils.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe
{
    /**
     * A bool member's byte as it is in memory: a wrong offset shows as a value that is neither 0 nor 1.
     */
    static std::uint32_t rawByte(const bool& flag)
    {
        return *reinterpret_cast<const std::uint8_t*>(&flag);
    }

    /**
     * BSTimer's clock goes up behind lastTime while firstTime stays, and the members at UI's end have the values they
     * have while the game draws menus. On 1.11.x both classes have them elsewhere.
     */
    Step checkTimerAndUi(Context& ctx)
    {
        struct Seen
        {
            std::uint64_t lastTime = 0;
            std::uint64_t firstTime = 0;
        };

        auto& seen = ctx.state<Seen>();
        const auto* timer = RE::BSTimer::GetSingleton();
        const auto lastTime = timer->GetMember(&RE::BSTimer::lastTime);
        const auto firstTime = timer->GetMember(&RE::BSTimer::firstTime);
        if (ctx.step() == 0) {
            seen = { .lastTime = lastTime, .firstTime = firstTime };
            return Step::next();
        }
        if (ctx.step() < 10) {
            return Step::next();
        }
        ctx.note("lastTime", std::format("{} to {}", seen.lastTime, lastTime));
        ctx.note("firstTime", std::to_string(firstTime));
        if (firstTime != seen.firstTime) {
            return Step::fail("firstTime is not constant");
        }
        // milliseconds: ten frames take more than none and less than a minute
        if (lastTime <= seen.lastTime || lastTime - seen.lastTime > 60000) {
            return Step::fail("lastTime is no clock");
        }
        if (timer->GetMember(&RE::BSTimer::disableCounter) != 0) {
            return Step::fail("the running timer reads as disabled");
        }
        if (rawByte(timer->GetMember(&RE::BSTimer::useGlobalTimeMultiplierTarget)) > 1) {
            return Step::fail("useGlobalTimeMultiplierTarget is no bool");
        }

        const auto* ui = RE::UI::GetSingleton();
        const auto visible = rawByte(ui->GetMember(&RE::UI::menuSystemVisible));
        const auto closing = rawByte(ui->GetMember(&RE::UI::closingAllMenus));
        const auto screenshot = rawByte(ui->GetMember(&RE::UI::freezeFrameScreenshotReady));
        ctx.note("ui", std::format("menuSystemVisible {}, closingAllMenus {}, freezeFrameScreenshotReady {}", visible, closing, screenshot));
        if (visible != 1 || closing != 0 || screenshot > 1) {
            return Step::fail("UI's last members don't read right");
        }
        return Step::pass();
    }

    REBENCH_PROBE("S1", "timer-and-ui", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 30,
            .description = "BSTimer::lastTime is a clock and firstTime constant; UI's last three flags have their values while menus are shown",
        },
        checkTimerAndUi);

    /**
     * GameVM's queue pointers, near its end, point at the two queues it has itself, and GameScript::BasicEventHandler,
     * found among the sinks of TESActivateEvent, points back at GameVM's own members
     */
    Step checkGameVm(Context& ctx)
    {
        using RE::GameVM;
        const auto* vm = GameVM::GetSingleton();
        const auto isOneOf = [&](const auto* queue, const auto& first, const auto& second) {
            return queue == &first || queue == &second;
        };
        const auto& safe1 = vm->GetMember(&GameVM::renderSafeFunctorQueue1);
        const auto& safe2 = vm->GetMember(&GameVM::renderSafeFunctorQueue2);
        if (!isOneOf(vm->GetMember(&GameVM::renderSafeQueueToReadFrom), safe1, safe2) || !isOneOf(vm->GetMember(&GameVM::renderSafeQueueToWriteTo), safe1, safe2)) {
            return Step::fail("the render safe queue pointers point at neither queue");
        }
        const auto& post1 = vm->GetMember(&GameVM::postRenderFunctorQueue1);
        const auto& post2 = vm->GetMember(&GameVM::postRenderFunctorQueue2);
        if (!isOneOf(vm->GetMember(&GameVM::postRenderQueueToReadFrom), post1, post2) || !isOneOf(vm->GetMember(&GameVM::postRenderQueueToWriteTo), post1, post2)) {
            return Step::fail("the post render queue pointers point at neither queue");
        }
        if (rawByte(vm->GetMember(&GameVM::frozen)) > 1 || rawByte(vm->GetMember(&GameVM::saveLoad)) > 1) {
            return Step::fail("frozen or saveLoad is no bool");
        }

        // the event source's sinks, which are private: behind its lock
        using Sink = RE::BSTEventSink<RE::TESActivateEvent>;
        const auto* source = RE::TESActivateEvent::GetEventSource();
        const auto& sinks = *reinterpret_cast<const RE::BSTArray<Sink*>*>(reinterpret_cast<const std::byte*>(source) + 0x08);
        for (auto* sink : sinks) {
            const auto rtti = re::rttiName(sink);
            if (!rtti || rtti->name != "GameScript::BasicEventHandler") {
                continue;
            }
            // the cast takes the sink's place among the bases from the declaration
            const auto* handler = static_cast<const RE::GameScript::BasicEventHandler*>(sink);
            ctx.note("sinks", std::to_string(sinks.size()));
            if (handler->gameVM != vm || handler->fragmentSystem != &vm->fragmentSystem || handler->handlePolicy != &vm->handlePolicy ||
                handler->objectBindPolicy != &vm->objectBindPolicy || handler->vm.get() != vm->impl.get()) {
                return Step::fail("BasicEventHandler's members are not GameVM's");
            }
            return Step::pass();
        }
        return Step::fail("no sink of TESActivateEvent is a GameScript::BasicEventHandler");
    }

    REBENCH_PROBE("S1", "game-vm", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "GameVM's queue pointers point at its own queues, and BasicEventHandler's members at GameVM's",
        },
        checkGameVm);

    /**
     * The game's utility shader, by RTTI, has its shaders' file name, and each of its vertex and pixel shaders is kept
     * under its own ID
     */
    Step checkShader(Context& ctx)
    {
        static REL::Relocation<RE::BSShader**> utilityShader{ REL::VariantID(707795, 2712586, 0x6879478, 4807617) };
        const auto* shader = *utilityShader;
        const auto rtti = re::rttiName(shader);
        if (!rtti || rtti->name != "BSUtilityShader") {
            return Step::fail(std::format("the utility shader is {}", rtti ? rtti->name : "no object"));
        }
        const auto& vertexShaders = shader->GetMember(&RE::BSShader::vertexShaders);
        const auto& pixelShaders = shader->GetMember(&RE::BSShader::pixelShaders);
        ctx.note("type", std::to_string(shader->shaderType));
        ctx.note("shaders", std::format("{} vertex, {} pixel", vertexShaders.size(), pixelShaders.size()));
        if (vertexShaders.empty() || pixelShaders.empty() || vertexShaders.size() > 65536 || pixelShaders.size() > 65536) {
            return Step::fail("it has no shaders, or too many");
        }
        for (const auto* vertexShader : vertexShaders) {
            if (!vertexShader || !vertexShader->shader || *vertexShaders.find(const_cast<RE::BSGraphics::VertexShader*>(vertexShader)) != vertexShader) {
                return Step::fail("a vertex shader is not under its own ID");
            }
        }
        const std::string_view file = shader->GetMember(&RE::BSShader::fxpFilename);
        ctx.note("file", std::string(file));
        return file == "Utility" ? Step::pass() : Step::fail("fxpFilename is another one");
    }

    REBENCH_PROBE("S1", "shader", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "the engine's BSUtilityShader, by RTTI, has the file name 'Utility' and its vertex shaders under their own IDs",
        },
        checkShader);

    /**
     * Every texture set form has the material data its constructor gives it or its record has: a scale that isn't 0, a
     * known address mode, flags that are bools. BSShaderData is 0x18 shorter on VR.
     */
    Step checkTextureSets(Context& ctx)
    {
        const auto& sets = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSTextureSet>();
        ctx.note("texture sets", std::to_string(sets.size()));
        if (sets.empty()) {
            return Step::fail("no texture set is loaded");
        }
        for (const auto* set : sets) {
            const auto& data = set->materialData;
            const bool isRight = common::fNotEqual(data.uvScale.x, 0) && common::fNotEqual(data.uvScale.y, 0) && std::abs(data.uvScale.x) < 1000 &&
                                 std::abs(data.uvScale.y) < 1000 && rawByte(data.softEnabled) <= 1 && rawByte(data.grayscaleToPaletteColor) <= 1 &&
                                 rawByte(data.environmentMapping) <= 1 && std::to_underlying(data.clampMode.get()) >= 0 && std::to_underlying(data.clampMode.get()) <= 3;
            if (!isRight) {
                return Step::fail(
                    std::format("{:08X}: scale {} x {}, address mode {}", set->GetFormID(), data.uvScale.x, data.uvScale.y, std::to_underlying(data.clampMode.get())));
            }
        }
        return Step::pass(std::format("{} texture sets", sets.size()));
    }

    REBENCH_PROBE("S1", "texture-sets", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "each BGSTextureSet's material data has a texture scale, an address mode and flags that can be",
        },
        checkTextureSets);

    /**
     * The lighting shader properties of the player's 3D, by RTTI: emitColor points at a color, and the levels of detail
     * and the scale behind it are numbers they can be. VR has them 0xE8 further.
     */
    Step checkLightingProperties(Context& ctx)
    {
        auto* root = RE::PlayerCharacter::GetSingleton()->Get3D();
        if (!root) {
            return Step::fail("the player has no 3D");
        }
        int checked = 0;
        std::string wrong;
        RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* geometry) {
            for (const auto& owned : geometry->GetRuntimeData().properties) {
                const auto rtti = re::rttiName(owned.get());
                if (!rtti || rtti->name != "BSLightingShaderProperty") {
                    continue;
                }
                const auto* property = static_cast<const RE::BSLightingShaderProperty*>(owned.get());
                const auto isLevel = [](const float value) {
                    return value >= 0 && value <= 1;
                };
                const auto color = property->emitColor ? REL::guarded_read<RE::NiColor>(property->emitColor) : std::nullopt;
                const bool isRight = color && color->r >= 0 && color->r <= 100 && color->g >= 0 && color->g <= 100 && color->b >= 0 && color->b <= 100 &&
                                     property->emitColorScale >= 0 && property->emitColorScale <= 1000 && isLevel(property->specularLODFade) && isLevel(property->envmapLODFade);
                if (!isRight) {
                    wrong =
                        std::format("{}: emit scale {}, LOD fades {} and {}", geometry->name.c_str(), property->emitColorScale, property->specularLODFade, property->envmapLODFade);
                    return RE::BSVisit::BSVisitControl::kStop;
                }
                ++checked;
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        ctx.note("properties", std::to_string(checked));
        if (!wrong.empty()) {
            return Step::fail(wrong);
        }
        return checked > 0 ? Step::pass() : Step::fail("the player's 3D has no lighting shader property");
    }

    REBENCH_PROBE("S1", "lighting-properties", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSLightingShaderProperty's emit color, its scale and the LOD fades on each geometry of the player's 3D",
        },
        checkLightingProperties);

    /**
     * ExtraLight keeps the light itself: for each reference of the player's cell that has one, both pointers are the
     * lights they are declared as, by RTTI, and the renderer's light is for the scene's
     */
    Step checkExtraLights(Context& ctx)
    {
        auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
        if (!cell) {
            return Step::fail("the player is in no cell");
        }
        int lights = 0;
        const RE::BSAutoLock lock{ cell->spinLock };
        for (const auto& reference : cell->references) {
            const auto* extra = reference && reference->extraList ? reference->extraList->GetByType<RE::ExtraLight>() : nullptr;
            if (!extra || !extra->lightData.light) {
                continue;
            }
            const auto light = re::rttiName(extra->lightData.light.get());
            if (!light || !light->name.starts_with("Ni") || !light->name.ends_with("Light")) {
                return Step::fail(std::format("{:08X}: the light is {}", reference->GetFormID(), light ? light->name : "no object"));
            }
            if (const auto* bsLight = extra->lightData.bsLight.get()) {
                const auto rtti = re::rttiName(bsLight);
                if (!rtti || !rtti->name.starts_with("BS") || !rtti->name.ends_with("Light")) {
                    return Step::fail(std::format("{:08X}: the renderer's light is {}", reference->GetFormID(), rtti ? rtti->name : "no object"));
                }
                if (bsLight->light != extra->lightData.light) {
                    return Step::fail(std::format("{:08X}: the renderer's light is for another light", reference->GetFormID()));
                }
            }
            if (extra->lightData.wantDimmer < 0 || extra->lightData.wantDimmer > 1000) {
                return Step::fail(std::format("{:08X}: wantDimmer is {}", reference->GetFormID(), extra->lightData.wantDimmer));
            }
            ++lights;
        }
        ctx.note("lights", std::to_string(lights));
        return lights > 0 ? Step::pass() : Step::fail("no light with 3D in the player's cell: go to a cell that has one");
    }

    REBENCH_PROBE("S1", "extra-lights", Safety::Safe,
        {
            .kind = Kind::Layout,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "ExtraLight of the lights in the player's cell: the light and the renderer's light, by RTTI, belong together",
        },
        checkExtraLights);

    /**
     * BGSSaveLoadManager's thread object is in place by RTTI and runs, and a file out of an archive is read by a
     * ReaderStream whose sizes, flags and source fit each other
     */
    Step checkSaveManagerAndStream(Context& ctx)
    {
        const auto* manager = RE::BGSSaveLoadManager::GetSingleton();
        const auto thread = re::rttiName(&manager->saveLoadTasksThread);
        if (!thread || thread->name != "BGSSaveLoadThread" || rawByte(manager->saveLoadTasksThread.running) != 1) {
            return Step::fail(std::format("the save manager's thread is {}", thread ? thread->name : "no object"));
        }
#ifdef ENABLE_FALLOUT_VR
        if (rawByte(manager->queuedLoadIsWaiting) != 0) {
            return Step::fail("a load is waiting");
        }
#endif

        // a mod's loose file may stand in for any one of them
        std::unique_ptr<const RE::BSResourceNiBinaryStream> file;
        for (const char* path : { "Interface\\HUDMenu.swf", "Interface\\CreditsMenu.swf", "Interface\\SleepWaitMenu.swf", "Meshes\\Marker_Error.nif" }) {
            file = std::make_unique<const RE::BSResourceNiBinaryStream>(path);
            const auto rtti = re::rttiName(file->stream.get());
            ctx.note("stream", std::format("{}: {}", path, rtti ? rtti->name : "none"));
            if (rtti && rtti->name == "BSResource::Archive2::ReaderStream") {
                break;
            }
            file.reset();
        }
        if (!file) {
            return Step::fail("none of the files is read from an archive: loose files override them");
        }
        using Reader = RE::BSResource::Archive2::ReaderStream;
        const auto* stream = static_cast<const Reader*>(file->stream.get());
        const auto compressed = stream->GetMember(&Reader::compressedSize);
        const auto uncompressed = stream->GetMember(&Reader::uncompressedSize);
        const auto source = re::rttiName(stream->GetMember(&Reader::source).get());
        ctx.note("sizes", std::format("{} compressed, {} uncompressed", compressed, uncompressed));
        ctx.note("source", source ? source->name : "none");
        if (!source || !source->name.contains("Stream")) {
            return Step::fail("the archive's own stream is no stream");
        }
        if (uncompressed == 0 || uncompressed > 0x10000000 || compressed > uncompressed || stream->IsCompressed() != (compressed != 0)) {
            return Step::fail("the sizes and flags don't fit each other");
        }
        // the base's members: a reader's total size is the uncompressed one, and the probe's own reference is counted
        const auto references = (stream->GetFlags() & Reader::kRefCountMask) / Reader::kRefCountBeg;
        ctx.note("total size", std::format("{}, {} references", stream->GetTotalSize(), references));
        if (stream->GetTotalSize() != uncompressed || references == 0 || references > 1000 || stream->IsWritable()) {
            return Step::fail("the stream's total size, reference count or writable flag is wrong");
        }
        return Step::pass();
    }

    REBENCH_PROBE("S1", "save-manager-and-stream", Safety::Safe,
        {
            .kind = Kind::Layout,
            .frameBudget = 10,
            .description = "BGSSaveLoadManager's thread by RTTI; the ReaderStream of a file out of an archive: source, sizes and flags",
        },
        checkSaveManagerAndStream);
}
