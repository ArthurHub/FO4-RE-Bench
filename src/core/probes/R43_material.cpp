// Calls on a material's text, the blood on a weapon and the list of plugins, all the bench's own.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>

#include "RE/Bethesda/BGSTextureSet.h"
#include "RE/Bethesda/BSTempEffect.h"
#include "RE/Bethesda/TESDataHandler.h"
#include "RE/Bethesda/TESFile.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        /**
         * An own material's text, read as a lighting material and as an effect: the values that both have, and the ones only the first has.
         * The end of the data lets its textures go.
         */
        void judgeMaterial(Checks& a_tally)
        {
            constexpr auto READ = "BSShaderData::LoadFromJSONStream";
            constexpr auto TEXT = R"({"bTileU": true, "bTileV": false, "fUOffset": 0.25, "fVOffset": 0.5, "fUScale": 2.0, "fVScale": 3.0, "fAlpha": 0.75,
                "bTwoSided": true, "bSpecularEnabled": true, "fSpecularMult": 1.5, "fSmoothness": 0.625, "fFresnelPower": 4.5})";
            constexpr auto SHORT = R"({"bTileU": false})";
            constexpr float UNREAD = -77.0F;
            using Shader = RE::BSShaderManager::ShaderEnum;
            for (const auto shader : { Shader::kLighting, Shader::kEffect }) {
                Blank<RE::BSShaderData> own;
                own->ctor();
                own->smoothness = UNREAD;
                own->fresnelPower_ShaderDataEntry = UNREAD;
                own->specularMult = UNREAD;
                const bool lights = shader == Shader::kLighting;
                const auto clamp = [&] {
                    return static_cast<std::uint32_t>(own->clampMode.underlying());
                };
                const bool reads = own->LoadFromJSONStream(TEXT, shader);
                const bool both = isNear(own->uvOffset.x, 0.25F) && isNear(own->uvOffset.y, 0.5F) && isNear(own->uvScale.x, 2.0F) && isNear(own->uvScale.y, 3.0F) &&
                                  isNear(own->alpha, 0.75F) && own->twoSided && clamp() == 2;
                a_tally.check(READ, reads && both && own->textureSet, [&] {
                    return std::format("read {}: offset ({}, {}), scale ({}, {}), alpha {}, two sides {}, clamp {}, textures {}",
                        reads,
                        own->uvOffset.x,
                        own->uvOffset.y,
                        own->uvScale.x,
                        own->uvScale.y,
                        own->alpha,
                        own->twoSided,
                        clamp(),
                        own->textureSet != nullptr);
                });
                a_tally.check(READ,
                    isNear(own->smoothness, lights ? 0.625F : UNREAD) && isNear(own->fresnelPower_ShaderDataEntry, lights ? 4.5F : UNREAD) &&
                        isNear(own->specularMult, lights ? 1.5F : UNREAD),
                    [&] {
                        return std::format("as {}: smoothness {}, fresnel {}, specular {}",
                            lights ? "a lighting material" : "an effect",
                            own->smoothness,
                            own->fresnelPower_ShaderDataEntry,
                            own->specularMult);
                    });
                const bool again = own->LoadFromJSONStream(SHORT, shader);
                a_tally.check(READ,
                    again && isNear(own->uvScale.x, 2.0F) && isNear(own->alpha, 1.0F) && !own->twoSided && clamp() == 1,
                    "a text with one value doesn't leave the scale and put the rest to what they are by default");
                a_tally.check(READ, !own->LoadFromJSONStream("REBench", shader), "a text that isn't a material is read");

                const auto textures = own->textureSet;
                if (!textures) {
                    return;
                }
                const auto references = textures->refCount;
                own->dtor();
                a_tally.check("BSShaderData::dtor", textures->refCount == references - 1, [&] {
                    return std::format("the textures have {} references and then {}", references, textures->refCount);
                });
            }
        }

        /**
         * The engine makes an effect for a weapon's 3D the first time it is asked for one, and gives the same one after that. Cleared, the
         * weapon gets a new one, and another weapon keeps its own.
         */
        void judgeBlood(Checks& a_tally)
        {
            using Blood = RE::BSTempEffectWeaponBlood;
            using getEffect_t = Blood*(RE::NiAVObject*);
            static const REL::Relocation<getEffect_t*> getEffect{ REL::RelocationID(479919, 2212157) };
            const RE::NiPointer<RE::NiNode> weapon(new RE::NiNode(0));
            const RE::NiPointer<RE::NiNode> other(new RE::NiNode(0));
            // held, so that no new effect can get the place of an old one
            const RE::NiPointer<Blood> first(getEffect(weapon.get()));
            const RE::NiPointer<Blood> others(getEffect(other.get()));
            const bool stays = first && others && first != others && first->weapon.get() == weapon.get() && getEffect(weapon.get()) == first.get();
            Blood::ClearEffectForWeapon(weapon.get());
            const RE::NiPointer<Blood> second(getEffect(weapon.get()));
            const bool goes = second && second != first;
            const bool leaves = getEffect(other.get()) == others.get();
            Blood::ClearEffectForWeapon(weapon.get());
            Blood::ClearEffectForWeapon(other.get());
            a_tally.check("BSTempEffectWeaponBlood::ClearEffectForWeapon", stays && goes && leaves, [&] {
                return std::format("the weapon keeps its effect until then: {}; after it, it has {} effect, and the other weapon {}",
                    stays,
                    goes ? "a new" : "the same",
                    leaves ? "its own" : "another one");
            });
        }

        /**
         * Own files on the lists of an own data handler: each gets its number in the order it comes, one that is there already is left alone,
         * and on flat a small file counts on a list of its own.
         */
        void judgeFiles(Checks& a_tally)
        {
#ifdef ENABLE_FALLOUT_VR
            // where the function reads the number of files: a loader of small files writes its own code here
            constexpr std::array<std::uint8_t, 6> READS_COUNT{ 0x8B, 0x89, 0xC0, 0x0F, 0x00, 0x00 };
            static const REL::Relocation<const std::uint8_t*> function{ REL::ID(118217) };
            if (!std::equal(READS_COUNT.begin(), READS_COUNT.end(), function.get() + 9)) {
                return a_tally.leave({ "TESDataHandler::AddCompiledFile" }, "a loader of small files has put its own code there");
            }
#endif
            constexpr std::uint8_t NONE = 0xFF;
            constexpr std::uint16_t NO_SMALL = 0x7777;
            // the start of a handler, with its lists
            const auto handler = std::make_unique<std::array<std::uintptr_t, 0x300>>();
            const auto own = std::make_unique<std::array<Blank<RE::TESFile>, 4>>();
            std::array<RE::TESFile*, 4> files{};
            for (std::size_t i = 0; i < files.size(); ++i) {
                files[i] = &*(*own)[i];
                files[i]->compileIndex = NONE;
                files[i]->smallFileCompileIndex = NO_SMALL;
            }
            files[2]->flags.set(RE::TESFile::RecordFlag::kSmallFile);
            auto* const target = reinterpret_cast<RE::TESDataHandler*>(handler->data());
            for (auto* file : { files[0], files[1], files[1], files[2], files[2], files[3] }) {
                target->AddCompiledFile(file);
            }
#ifdef ENABLE_FALLOUT_VR
            constexpr std::array<std::uint8_t, 4> INDICES{ 0, 1, 2, 3 };
            const bool listed = at<std::uint32_t>(target, 0xFC0) == files.size() && std::equal(files.begin(), files.end(), &at<RE::TESFile*>(target, 0xFC8));
            const bool numbered = files[2]->smallFileCompileIndex == NO_SMALL;
#else
            constexpr std::array<std::uint8_t, 4> INDICES{ 0, 1, 0xFE, 2 };
            auto& lists = target->compiledFileCollection;
            const bool listed = std::ranges::equal(lists.files, std::array{ files[0], files[1], files[3] }) && std::ranges::equal(lists.smallFiles, std::array{ files[2] });
            const bool numbered = files[2]->smallFileCompileIndex == 0 && files[3]->smallFileCompileIndex == 0;
            lists.files.clear();
            lists.files.shrink_to_fit();
            lists.smallFiles.clear();
            lists.smallFiles.shrink_to_fit();
#endif
            const bool indexed = std::ranges::equal(files, INDICES, {}, [](const RE::TESFile* a_file) {
                return a_file->compileIndex;
            });
            a_tally.check("TESDataHandler::AddCompiledFile", listed && numbered && indexed, [&] {
                return std::format("on their lists: {}, the small file's number: {}, the files' numbers {}, {}, {} and {}",
                    listed,
                    files[2]->smallFileCompileIndex,
                    files[0]->compileIndex,
                    files[1]->compileIndex,
                    files[2]->compileIndex,
                    files[3]->compileIndex);
            });
        }

        Step ownMaterial(Context& ctx)
        {
            Checks tally;
            judgeMaterial(tally);
            judgeBlood(tally);
            judgeFiles(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-material", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an own material's text is read and let go, an own weapon's blood wiped off, and own files get their numbers",
            },
            ownMaterial);
    }
}
