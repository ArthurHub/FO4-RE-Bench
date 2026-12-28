// Round 35 (R35b): functions no probe has called: what a settlement counts and can move, an actor's refraction, the constants of a frame, and
// Havok's part of a NIF written.

#include <Windows.h>
#include <d3d11.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/ActorValueInfo.h"
#include "RE/Bethesda/BSGraphics.h"
#include "RE/Bethesda/Workshop.h"
#include "RE/Bethesda/bhkStream.h"
#include "RE/Havok/hkSerializeUtil.h"
#include "RE/NetImmerse/NiStream.h"

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/probes/DCommon.h"
#include "core/probes/R28_common.h"
#include "core/re/DrawPass.h"

namespace re_bench::probe::r35b_calls
{
    namespace
    {
        using d_common::className;
        using d_common::placeSettler;
        using d_common::removeSettler;
        using Why = std::optional<std::string>;

        // ----------------------------------------------------------------------------------------- what a settlement counts

        /**
         * The value a form's property sheet gives an actor value, 0 without one.
         */
        float propertyOf(const RE::TESForm& form, const RE::ActorValueInfo* value)
        {
            const auto* sheet = form.As<RE::BGSPropertySheet>();
            if (!sheet || !sheet->properties || !value) {
                return 0.0F;
            }
            const auto found = std::ranges::find_if(*sheet->properties, [&](const auto& property) {
                return property.first == value;
            });
            return found == sheet->properties->end() ? 0.0F : found->second.f;
        }

        /**
         * The value a workshop's own things have, which IsResourceObject asks for.
         */
        const RE::ActorValueInfo* resourceValue()
        {
            for (const auto* value : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::ActorValueInfo>()) {
                if (value && std::string_view(value->GetFormEditorID()) == "WorkshopResourceObject") {
                    return value;
                }
            }
            return nullptr;
        }

        /**
         * The first object of a type that a workshop's recipe makes and that `isRight` takes; null for none.
         */
        template <class Predicate>
        RE::TESBoundObject* recipeObject(const RE::ENUM_FORM_ID type, Predicate isRight)
        {
            for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
                auto* created = recipe ? recipe->GetCreatedItem() : nullptr;
                auto* object = created && created->GetFormType() == type ? created->As<RE::TESBoundObject>() : nullptr;
                const char* bench = object && recipe->benchKeyword ? recipe->benchKeyword->GetFormEditorID() : nullptr;
                if (bench && std::string_view(bench).starts_with("Workshop") && isRight(*object)) {
                    return object;
                }
            }
            return nullptr;
        }

        /**
         * A misc item no recipe makes, whose components all have something to scrap to.
         */
        RE::TESBoundObject* junk()
        {
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (misc && misc->componentData && !misc->componentData->empty() && std::strlen(misc->GetModel()) > 0 &&
                    std::ranges::all_of(*misc->componentData, [](const auto& entry) {
                        return entry.first && entry.first->GetFormType() == RE::ENUM_FORM_ID::kCMPO && static_cast<const RE::BGSComponent*>(entry.first)->scrapItem;
                    })) {
                    return misc;
                }
            }
            return nullptr;
        }

        /**
         * A thing the probe places, and what the two functions have to say of it. Where one says nothing certain, it isn't judged.
         */
        struct Item
        {
            const char* name = "";
            RE::TESBoundObject* base = nullptr;
            std::optional<bool> isResource;
            std::optional<bool> isMovable;
            RE::ObjectRefHandle placed;
        };

        struct ItemsRun
        {
            std::vector<Item> items;
            std::uint32_t placedAt = 0;
        };

        /**
         * The probe's items by their records: a bed, a thing with the resource value and one without, junk, a marker, a settler.
         */
        std::vector<Item> chooseItems()
        {
            constexpr RE::TESFormID MARKER = 0x3B;
            constexpr RE::TESFormID SETTLER = 0x20593;
            const auto* bed = RE::ActorValue::GetSingleton()->resourceBed;
            const auto* value = resourceValue();
            const auto hasValue = [&](const RE::TESBoundObject& object) {
                return !common::fEqual(propertyOf(object, value), 0.0F);
            };
            std::vector<Item> items{
                { .name = "bed",
                    .base = recipeObject(RE::ENUM_FORM_ID::kFURN,
                        [&](const RE::TESBoundObject& object) {
                            return propertyOf(object, bed) > 0.0F;
                        }),
                    .isResource = true,
                    .isMovable = true },
                { .name = "junk", .base = junk(), .isResource = std::nullopt, .isMovable = true },
                { .name = "marker", .base = RE::TESForm::GetFormByID<RE::TESObjectSTAT>(MARKER), .isResource = false, .isMovable = false },
                { .name = "settler", .base = RE::TESForm::GetFormByID<RE::TESNPC>(SETTLER), .isResource = true, .isMovable = false },
            };
            if (value) {
                items.push_back({ .name = "with the value", .base = recipeObject(RE::ENUM_FORM_ID::kACTI, hasValue), .isResource = true, .isMovable = true });
                items.push_back({ .name = "without it", .base = recipeObject(RE::ENUM_FORM_ID::kACTI, std::not_fn(hasValue)), .isResource = false, .isMovable = true });
            }
            return items;
        }

        void removeItems(Context& ctx, std::vector<Item>& items)
        {
            for (auto& item : items) {
                if (const auto reference = item.placed ? item.placed.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                    ctx.destroyRef(reference->GetFormID(), [&] {
                        f4cf::game::deleteReference(*reference);
                    });
                }
                item.placed = {};
            }
        }

        /**
         * IsResourceObject and ItemCanBeMoved on things placed ahead of the player in a row, against what their records say.
         */
        Step workshopItems(Context& ctx)
        {
            constexpr std::uint32_t PLACING_FRAMES = 60;
            auto& run = ctx.state<ItemsRun>();
            if (ctx.step() == 0) {
                run.items = chooseItems();
                const auto& at = RE::PlayerCharacter::GetSingleton()->data;
                float side = -200.0F;
                for (auto& item : run.items) {
                    side += 80.0F;
                    if (!item.base) {
                        ctx.note(item.name, "no such record");
                        continue;
                    }
                    const float x = std::sin(at.angle.z) * 250.0F + std::cos(at.angle.z) * side;
                    const float y = std::cos(at.angle.z) * 250.0F - std::sin(at.angle.z) * side;
                    item.placed = f4cf::game::placeInWorld(*item.base, { at.location.x + x, at.location.y + y, at.location.z + 10.0F }, 0.0F);
                    if (const auto reference = item.placed ? item.placed.get() : RE::NiPointer<RE::TESObjectREFR>()) {
                        ctx.ownRef(reference->GetFormID());
                    }
                }
                return Step::next();
            }
            if (ctx.frame() < PLACING_FRAMES) {
                return Step::next();
            }
            std::string wrong;
            std::array<std::uint32_t, 2> resources{};
            std::array<std::uint32_t, 2> movables{};
            for (const auto& item : run.items) {
                const auto reference = item.placed ? item.placed.get() : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    continue;
                }
                const bool isResource = RE::Workshop::IsResourceObject(*reference);
                const bool isMovable = RE::Workshop::ItemCanBeMoved(*reference);
                ctx.note(item.name, std::format("{:08X}: resource {}, movable {}", item.base->GetFormID(), isResource, isMovable));
                if (item.isResource) {
                    ++resources[*item.isResource ? 1 : 0];
                    wrong += isResource == *item.isResource ? "" : std::format(" IsResourceObject of the {}", item.name);
                }
                if (item.isMovable) {
                    ++movables[*item.isMovable ? 1 : 0];
                    wrong += isMovable == *item.isMovable ? "" : std::format(" ItemCanBeMoved of the {}", item.name);
                }
            }
            removeItems(ctx, run.items);
            if (!wrong.empty()) {
                return Step::fail("wrong:" + wrong);
            }
            const bool isBoth = resources[0] > 0 && resources[1] > 0 && movables[0] > 0 && movables[1] > 0;
            return isBoth ? Step::pass() : Step::fail("too few things were placed to see both answers");
        }

        REBENCH_PROBE("R35b", "workshop-items", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 200,
                .description = "Workshop::IsResourceObject and ItemCanBeMoved on a bed, junk, a marker, a settler and activators of the probe's own, by their records",
            },
            [](Context& ctx) -> Step {
                return workshopItems(ctx);
            });

        // -------------------------------------------------------------------------------------------------- an actor's refraction

        /**
         * How many of a body's lit shapes refract with this strength.
         */
        std::uint32_t countRefracting(RE::NiAVObject* root, const float power)
        {
            std::uint32_t count = 0;
            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* shape) {
                const auto* property = shape->GetRuntimeData().properties[1].get();
                if (className(property) == "BSLightingShaderProperty") {
                    const auto* material = static_cast<const RE::BSLightingShaderMaterialBase*>(static_cast<const RE::BSLightingShaderProperty*>(property)->material);
                    count += material && common::fEqual(material->refractionPower, power, 0.001F) ? 1 : 0;
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return count;
        }

        struct RefractionRun
        {
            RE::ObjectRefHandle settler;
            std::uint32_t loadedAt = 0;
        };

        /**
         * The engine's own switch makes a settler refract, which his shapes' materials show, and ends it again; IsRefractive follows.
         */
        Step refractive(Context& ctx)
        {
            constexpr std::uint32_t LOADING_FRAMES = 400;
            constexpr std::uint32_t SETTLING_FRAMES = 30;
            constexpr float POWER = 0.5625F;
            auto& run = ctx.state<RefractionRun>();
            if (ctx.step() == 0) {
                run.settler = placeSettler(ctx);
                return Step::next();
            }
            const auto reference = run.settler ? run.settler.get() : RE::NiPointer<RE::TESObjectREFR>();
            auto* settler = reference ? reference->As<RE::Actor>() : nullptr;
            if (!settler || !settler->Get3D()) {
                run.loadedAt = 0;
                if (ctx.frame() < LOADING_FRAMES) {
                    return Step::next();
                }
                removeSettler(ctx, run.settler);
                return Step::fail("the settler never loaded");
            }
            run.loadedAt = run.loadedAt == 0 ? ctx.frame() : run.loadedAt;
            if (ctx.frame() - run.loadedAt < SETTLING_FRAMES) {
                return Step::next();
            }
            const bool isBefore = settler->IsRefractive();
            const auto shapesBefore = countRefracting(settler->Get3D(), POWER);
            settler->SetRefraction(true, POWER);
            const bool isOn = settler->IsRefractive();
            const auto shapesOn = countRefracting(settler->Get3D(), POWER);
            settler->SetRefraction(false, 0.0F);
            const bool isAfter = settler->IsRefractive();
            const auto shapesAfter = countRefracting(settler->Get3D(), POWER);
            removeSettler(ctx, run.settler);
            ctx.note("IsRefractive", std::format("{}, on {}, after {}", isBefore, isOn, isAfter));
            ctx.note("shapes with the strength", std::format("{}, on {}, after {}", shapesBefore, shapesOn, shapesAfter));
            if (shapesBefore != 0 || shapesOn == 0) {
                return Step::fail("SetRefraction gave no shape its strength: nothing to compare with");
            }
            return !isBefore && isOn && !isAfter ? Step::pass() : Step::fail("IsRefractive doesn't follow the settler's refraction");
        }

        REBENCH_PROBE("R35b", "refractive", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 500,
                .description = "Actor::IsRefractive before, while and after a settler of the probe's own refracts, as his materials show",
            },
            [](Context& ctx) -> Step {
                return refractive(ctx);
            });

        // -------------------------------------------------------------------------------------------------- the constants of a frame

        using Bytes = std::vector<std::byte>;
        using Matrix = std::array<float, 16>;

        /**
         * A buffer's bytes, read back through a copy; none when Direct3D refuses.
         */
        Bytes readBuffer(const f4cf::render::DrawFrame& frame, ID3D11Buffer* buffer)
        {
            D3D11_BUFFER_DESC desc{};
            buffer->GetDesc(&desc);
            const auto size = desc.ByteWidth;
            desc.Usage = D3D11_USAGE_STAGING;
            desc.BindFlags = 0;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            desc.MiscFlags = 0;
            Bytes bytes;
            ID3D11Buffer* copy = nullptr;
            if (FAILED(frame.device->CreateBuffer(&desc, nullptr, &copy))) {
                return bytes;
            }
            frame.context->CopyResource(copy, buffer);
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(frame.context->Map(copy, 0, D3D11_MAP_READ, 0, &mapped))) {
                const auto* from = static_cast<const std::byte*>(mapped.pData);
                bytes.assign(from, from + size);
                frame.context->Unmap(copy, 0);
            }
            copy->Release();
            return bytes;
        }

        bool writeBuffer(const f4cf::render::DrawFrame& frame, ID3D11Buffer* buffer, const Bytes& bytes)
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(frame.context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                return false;
            }
            std::memcpy(mapped.pData, bytes.data(), bytes.size());
            frame.context->Unmap(buffer, 0);
            return true;
        }

        /**
         * The camera's matrix with its rows and columns exchanged, as the shaders have it.
         */
        Matrix transposed(const __m128 (&matrix)[4])
        {
            Matrix from{};
            std::memcpy(from.data(), &matrix, sizeof(from));
            Matrix to{};
            for (std::size_t row = 0; row < 4; ++row) {
                for (std::size_t column = 0; column < 4; ++column) {
                    to[column * 4 + row] = from[row * 4 + column];
                }
            }
            return to;
        }

        /**
         * The matrices the buffer has to begin with, in its order: view, projection, both together; on VR the last two for each eye.
         */
        std::vector<Matrix> cameraMatrices(RE::BSGraphics::Context& context)
        {
            const auto* eyes = context.shadowState.GetViewData();
#ifdef ENABLE_FALLOUT_VR
            return { transposed(eyes[0].viewMat), transposed(eyes[0].projMat), transposed(eyes[1].projMat), transposed(eyes[0].viewProjMat), transposed(eyes[1].viewProjMat) };
#else
            return { transposed(eyes[0].viewMat), transposed(eyes[0].projMat), transposed(eyes[0].viewProjMat) };
#endif
        }

        /**
         * The buffer the constants go to.
         */
        ID3D11Buffer* perFrameBuffer(RE::BSGraphics::Context& context)
        {
#ifdef ENABLE_FALLOUT_VR
            // *read* in SetPerFrameConstants: VR's context has it here, in a part the header doesn't map
            constexpr std::size_t PLACE = 0x1EA8;
            return *reinterpret_cast<ID3D11Buffer**>(reinterpret_cast<std::uintptr_t>(&context) + PLACE);
#else
            return reinterpret_cast<ID3D11Buffer*>(context.perFrameConstantBuffer);
#endif
        }

        /**
         * The frame's constants overwritten, set again by the engine and read back from Direct3D: they begin with the camera's matrices. The
         * bytes that were there come back after.
         */
        Why perFrameConstants(Context& ctx, const f4cf::render::DrawFrame& frame)
        {
            // Renderer::Begin sets it and End clears it, and SetPerFrameConstants does nothing while it is false
            static const REL::Relocation<bool*> isInFrame{ REL::VariantID(241424, 2704655, 0x65A2B50) };
            auto* context = RE::BSGraphics::GetCurrentContext();
            auto* buffer = context ? perFrameBuffer(*context) : nullptr;
            if (!buffer || !context->shadowState.GetViewData()) {
                return "the renderer has no buffer or no camera now";
            }
            const auto before = readBuffer(frame, buffer);
            const auto wanted = cameraMatrices(*context);
            const auto size = wanted.size() * sizeof(Matrix);
            if (before.size() < size) {
                return std::format("the buffer has {} bytes, the matrices need {}", before.size(), size);
            }
            if (!writeBuffer(frame, buffer, Bytes(before.size(), std::byte{ 0xCD }))) {
                return "the buffer can't be written";
            }
            const bool wasInFrame = *isInFrame;
            *isInFrame = true;
            RE::BSGraphics::Renderer::GetSingleton()->SetPerFrameConstants();
            *isInFrame = wasInFrame;
            const auto after = readBuffer(frame, buffer);
            const bool isBack = writeBuffer(frame, buffer, before);
            std::uint32_t right = 0;
            for (std::size_t i = 0; i < wanted.size() && after.size() == before.size(); ++i) {
                right += std::memcmp(after.data() + i * sizeof(Matrix), wanted[i].data(), sizeof(Matrix)) == 0 ? 1 : 0;
            }
            const bool isCamera = std::ranges::any_of(wanted.front(), [](const float value) {
                return std::abs(value) > 0.001F;
            });
            ctx.note("SetPerFrameConstants", std::format("{} bytes, {} of {} matrices are the camera's; in the frame {}", before.size(), right, wanted.size(), wasInFrame));
            if (!isBack || !isCamera) {
                return !isBack ? "the bytes of before weren't written back" : "the camera's view is empty: nothing to compare with";
            }
            return right == wanted.size() ? std::nullopt : Why("the buffer doesn't begin with the camera's matrices");
        }

        REBENCH_PROBE("R35b", "per-frame-constants", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 150,
                .description = "Renderer::SetPerFrameConstants inside a draw: the overwritten constant buffer has the camera's matrices again, read back from Direct3D",
            },
            [](Context& ctx) -> Step {
                return re::runInDrawPass(ctx, [&ctx](const f4cf::render::DrawFrame& frame) {
                    return perFrameConstants(ctx, frame);
                });
            });

        // ---------------------------------------------------------------------------------------------- Havok's part of a NIF

        /**
         * A stream that keeps what is written to it.
         */
        class MemoryStream : public RE::NiBinaryStream
        {
        public:
            explicit operator bool() const override
            {
                return true;
            }

            void Seek(std::ptrdiff_t) override
            {}

            std::size_t DoRead(void*, std::size_t) override
            {
                return 0;
            }

            std::size_t DoWrite(const void* buffer, const std::size_t size) override
            {
                const auto* from = static_cast<const char*>(buffer);
                bytes.insert(bytes.end(), from, from + size);
                return size;
            }

            std::vector<char> bytes;
        };

        struct Saved
        {
            std::uint32_t answer = 0;
            std::uint32_t size = 0;
            std::vector<char> packfile;
        };

        /**
         * SaveBinary of an object into a stream of the probe's own, taken apart: its answer, the size it wrote first, and the rest.
         */
        std::optional<Saved> save(RE::NiStream& stream, const void* object, const RE::hkClass& type)
        {
            MemoryStream memory;
            stream.ostr = &memory;
            Saved saved{ .answer = RE::bhkStream::SaveBinary(stream, object, type) };
            stream.ostr = nullptr;
            if (memory.bytes.size() < sizeof(saved.size)) {
                return std::nullopt;
            }
            std::memcpy(&saved.size, memory.bytes.data(), sizeof(saved.size));
            saved.packfile.assign(memory.bytes.begin() + sizeof(saved.size), memory.bytes.end());
            return saved;
        }

        /**
         * The force of the motor in a packfile, read by Havok's own loader; none when it finds no motor.
         */
        std::optional<float> forceIn(std::vector<char>& packfile, const char* className)
        {
            RE::hkSerializeUtil::ErrorDetails error;
            auto* resource = RE::hkSerializeUtil::LoadOnHeap(packfile.data(), static_cast<std::int32_t>(packfile.size()), &error);
            if (!resource) {
                return std::nullopt;
            }
            const auto* motor = static_cast<const RE::hkpPositionConstraintMotor*>(resource->GetContentsPointer(className, RE::hkTypeInfoRegistry::GetSingleton()));
            const auto force = motor ? std::optional(motor->maxForce) : std::nullopt;
            resource->RemoveReference();
            return force;
        }

        Why checkSaved(Context& ctx, RE::NiStream& stream, const RE::hkpPositionConstraintMotor& motor, const RE::hkClass& type, const char* name)
        {
            using Layout = RE::bhkStream::SaveBinaryLayout;
            // the bytes of a pointer follow two words of magic, the user tag and the version
            constexpr std::size_t POINTER_BYTES = 0x10;
            const auto layout = RE::bhkStream::GetSaveTargetLayout();
            RE::bhkStream::SetSaveTargetLayout(Layout::k64Bit);
            auto own = save(stream, &motor, type);
            const auto nothing = save(stream, nullptr, type);
            RE::bhkStream::SetSaveTargetLayout(Layout::k32Bit);
            const auto narrow = save(stream, &motor, type);
            RE::bhkStream::SetSaveTargetLayout(layout);

            for (const std::optional<Saved>* saved : { static_cast<const std::optional<Saved>*>(&own), &nothing, &narrow }) {
                if (!*saved || (*saved)->answer != (*saved)->packfile.size() + sizeof(std::uint32_t) || (*saved)->size != (*saved)->packfile.size()) {
                    return *saved ? std::format("SaveBinary answers {} and writes the size {} before {} bytes", (*saved)->answer, (*saved)->size, (*saved)->packfile.size())
                                  : std::string("SaveBinary writes no size");
                }
            }
            if (!nothing->packfile.empty() || own->packfile.size() <= POINTER_BYTES || narrow->packfile.size() <= POINTER_BYTES) {
                return std::format("null gives {} bytes, a motor {} and {}", nothing->packfile.size(), own->packfile.size(), narrow->packfile.size());
            }
            const int pointer = own->packfile[POINTER_BYTES];
            const int narrowPointer = narrow->packfile[POINTER_BYTES];
            const auto force = forceIn(own->packfile, name);
            ctx.note("bhkStream::SaveBinary",
                std::format("{} bytes with pointers of {}, {} with {}, null {}; the force read back {}",
                    own->answer,
                    pointer,
                    narrow->answer,
                    narrowPointer,
                    nothing->answer,
                    force ? std::format("{}", *force) : "none"));
            if (pointer != 8 || narrowPointer != 4) {
                return "the packfiles aren't in the layouts asked for";
            }
            return force && common::fEqual(*force, motor.maxForce, 0.01F) ? std::nullopt : Why("Havok's loader doesn't find the motor in it");
        }

        Step bhkStreamSave(Context& ctx)
        {
            constexpr auto CLASS = "hkpPositionConstraintMotor";
            const auto* names = RE::hkDefaultClassNameRegistry::GetSingleton();
            const auto* type = names ? names->GetClassByName(CLASS) : nullptr;
            if (!type || !r28::hasHavokHeap()) {
                return Step::skip("no Havok heap on this thread, or no class for a motor");
            }
            auto* stream = RE::NiStream::Create();
            if (!stream) {
                return Step::fail("no NiStream");
            }
            auto* motor = RE::hkpPositionConstraintMotor::Create(123.0F);
            const auto problem = checkSaved(ctx, *stream, *motor, *type, CLASS);
            motor->RemoveReference();
            stream->Destroy();
            return problem ? Step::fail(*problem) : Step::pass();
        }

        REBENCH_PROBE("R35b", "bhk-stream-save", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .frameBudget = 5,
                .description = "bhkStream::SaveBinary of a motor of the probe's own, in two layouts, and of null, into memory: the size, the header, and Havok's own loader",
            },
            [](Context& ctx) -> Step {
                return bhkStreamSave(ctx);
            });
    }
}
