// Calls on objects the bench makes itself: a triangle of a navmesh, a culler, a holotape's texts, fade nodes, paired animations, models.

#include <array>
#include <cstdint>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "RE/Bethesda/BGSFootIkRaycastInterfaceDB.h"
#include "RE/Bethesda/BGSSynchronizedAnimationInstance.h"
#include "RE/Bethesda/BGSSynchronizedAnimationManager.h"
#include "RE/Bethesda/BSExtraData.h"
#include "RE/Bethesda/BSFadeNode.h"
#include "RE/Bethesda/BSInputDeviceManager.h"
#include "RE/Bethesda/BSModelDB.h"
#include "RE/Bethesda/FormComponents.h"
#include "RE/Bethesda/IMenu.h"
#include "RE/Bethesda/Main.h"
#include "RE/Bethesda/NavMesh.h"
#include "RE/Bethesda/PlayerCharacter.h"
#include "RE/Bethesda/TESBoundObjects.h"
#include "RE/NetImmerse/NiCamera.h"
#include "RE/NetImmerse/NiCullingProcess.h"
#include "RE/NetImmerse/NiNode.h"

#include "core/probes/R43_common.h"

namespace re_bench::probe::r43
{
    namespace
    {
        // ---- the edge a line leaves a triangle by

        /**
         * One triangle of an own navmesh and lines from its middle over each edge, one that ends inside, and one over the edge it came in by.
         */
        void judgeEdge(Checks& a_tally)
        {
            constexpr auto BINDING = "BSNavmesh::FindInterectingEdge2";

            // what the engine writes: the kind of the crossing, the edge, and the place
            struct Result
            {
                std::int32_t kind = 77;
                std::int32_t edge = 77;
                RE::NiPoint3 place;
                std::array<std::uint32_t, 8> rest{};
            };

            constexpr std::int32_t CROSSED = 3;
            constexpr std::uint16_t TRIANGLE = 1;
            Blank<RE::BSNavmesh> own;
            auto& mesh = *own;
            for (const auto& place : { RE::NiPoint3(900.0F, 900.0F, 0.0F), RE::NiPoint3(0.0F, 0.0F, 5.0F), RE::NiPoint3(90.0F, 0.0F, 5.0F), RE::NiPoint3(0.0F, 90.0F, 5.0F) }) {
                mesh.vertices.push_back(RE::BSNavmeshVertex{ .location = place });
            }
            // the first is far from the lines: only the number of the triangle tells them apart
            mesh.triangles.push_back(RE::BSNavmeshTriangle{ .vertices = { 0, 0, 0 } });
            mesh.triangles.push_back(RE::BSNavmeshTriangle{ .vertices = { 1, 2, 3 } });
            const RE::NiPoint3 middle(20.0F, 20.0F, 5.0F);

            struct Case
            {
                RE::NiPoint3 to;
                std::int32_t cameBy;
                std::int32_t edge;
                RE::NiPoint3 place;
            };

            const std::array cases{
                Case{ { 20.0F, -20.0F, 5.0F }, -1, 0, { 20.0F, 0.0F, 5.0F } },
                Case{ { 70.0F, 70.0F, 5.0F }, -1, 1, { 45.0F, 45.0F, 5.0F } },
                Case{ { -20.0F, 20.0F, 5.0F }, -1, 2, { 0.0F, 20.0F, 5.0F } },
                Case{ { 25.0F, 22.0F, 5.0F }, -1, -1, {} },
                Case{ { 20.0F, -20.0F, 5.0F }, 0, -1, {} },
            };
            for (const auto& one : cases) {
                Result result;
                mesh.FindInterectingEdge2(reinterpret_cast<RE::BSNavMeshInternal::FIEResult&>(result), TRIANGLE, one.cameBy, middle, one.to);
                const bool crosses = one.edge >= 0;
                const bool holds = result.edge == one.edge && result.kind == (crosses ? CROSSED : 0) &&
                                   (!crosses || (isNear(result.place.x, one.place.x, 0.01F) && isNear(result.place.y, one.place.y, 0.01F)));
                a_tally.check(BINDING, holds, [&] {
                    return std::format("from the middle to ({}, {}), come in by edge {}: kind {} and edge {} at ({}, {}), not edge {} at ({}, {})",
                        one.to.x,
                        one.to.y,
                        one.cameBy,
                        result.kind,
                        result.edge,
                        result.place.x,
                        result.place.y,
                        one.edge,
                        one.place.x,
                        one.place.y);
                });
            }
            mesh.vertices.clear();
            mesh.vertices.shrink_to_fit();
            mesh.triangles.clear();
            mesh.triangles.shrink_to_fit();
        }

        // ---- the culler

        RE::NiAVObject* t_culled = nullptr;

        void keepCulled(void*, RE::NiAVObject* a_object)
        {
            t_culled = a_object;
        }

        /**
         * An own node goes to the process function of an own culler, and doesn't while it is culled by the application.
         */
        void judgeCull(Checks& a_tally)
        {
            // FO4VR's vtable has two slots more before it
#ifdef ENABLE_FALLOUT_VR
            constexpr std::size_t PROCESS = 0x1B;
#else
            constexpr std::size_t PROCESS = 0x19;
#endif
            std::array<std::uintptr_t, 0x30> table{};
            table[PROCESS] = reinterpret_cast<std::uintptr_t>(&keepCulled);
            std::array<std::uintptr_t, 0x40> culler{ reinterpret_cast<std::uintptr_t>(table.data()) };
            const RE::NiPointer<RE::NiNode> node(new RE::NiNode(0));
            for (const bool hidden : { false, true, false }) {
                node->SetAppCulled(hidden);
                t_culled = nullptr;
                node->Cull(*reinterpret_cast<RE::NiCullingProcess*>(culler.data()));
                a_tally.answer("NiAVObject::Cull", t_culled == node.get(), !hidden, [] {
                    return std::string("whether the culler gets the node");
                });
            }
        }

        // ---- the texts of a terminal

        /**
         * A pair of a tag and a form on an own list of extras: the holotape's menu finds the form by its tag when the terminal it is open on
         * has them, and the tag in a text becomes what the form says of itself.
         */
        void judgeTextPairs(Checks& a_tally)
        {
            constexpr auto FORM = "HolotapeMenu::GetTextReplaceForm";
            constexpr auto TEXT = "ExtraTextDisplayData::ReplaceTagsInString";
            // the reference the holotape's menu is open on
            static const REL::Relocation<RE::TESObjectREFR**> terminal{ REL::RelocationID(790431, 2697079, 790431, 4804454) };
            const auto* form = findForm<RE::TESObjectWEAP>([](RE::TESObjectWEAP& a_weapon) {
                const auto name = RE::TESFullName::GetFullName(a_weapon);
                const auto* tagged = a_weapon.GetTextForParsedSubTag("Name");
                return !name.empty() && tagged && name == tagged;
            });
            if (!form) {
                return a_tally.leave({ FORM, TEXT }, "no weapon's tag gives its name");
            }
            RE::BSTArray<RE::BSTTuple<RE::BSFixedString, RE::TESForm*>> pairs;
            pairs.emplace_back(RE::BSFixedString("REBench"), const_cast<RE::TESObjectWEAP*>(form));
            auto* extra = r38::makeExtra<RE::ExtraTextDisplayData>();
            extra->textPairs = &pairs;

            const std::string name(RE::TESFullName::GetFullName(*form));
            RE::BSStringT<char> text;
            text.Set("one <Token.Name=REBench> two", 0);
            extra->ReplaceTagsInString(text);
            a_tally.check(TEXT, text.c_str() == "one " + name + " two", [&] {
                return std::format("the text is \"{}\"", text.c_str());
            });
            RE::BSStringT<char> plain;
            plain.Set("one two", 0);
            extra->ReplaceTagsInString(plain);
            a_tally.check(TEXT, std::string_view(plain.c_str()) == "one two", "a text without tags changes");

            auto* list = new RE::ExtraDataList;
            list->AddExtra(extra);
            Blank<RE::TESObjectREFR> reference;
            at<RE::ExtraDataList*>(&*reference, 0x100) = list;
            {
                const Swapped swap(*terminal, &*reference);
                a_tally.pointer(FORM, RE::HolotapeMenu::GetTextReplaceForm(nullptr, "REBench"), static_cast<const RE::TESForm*>(form));
                a_tally.pointer(FORM, RE::HolotapeMenu::GetTextReplaceForm(nullptr, "REBenchNone"), static_cast<const RE::TESForm*>(nullptr));
                *terminal = nullptr;
                a_tally.pointer(FORM, RE::HolotapeMenu::GetTextReplaceForm(nullptr, "REBench"), static_cast<const RE::TESForm*>(nullptr));
            }
            extra->textPairs = nullptr;
            r38::destroyList(list);
        }

        // ---- the cursor of the Pip-Boy

#ifndef ENABLE_FALLOUT_VR
        bool sayYes(void*)
        {
            return true;
        }
#endif

        /**
         * An own menu with a gamepad in use shows its cursor on the map's page alone, and there only without a question on the screen.
         * FO4VR never shows it.
         */
        void judgeCursor(Checks& a_tally)
        {
            constexpr auto CURSOR = "PipboyMenu::RefreshCursor";
            constexpr std::uint32_t USES_CURSOR = 4;
            Blank<RE::PipboyMenu> own;
            auto& flags = at<std::uint32_t>(&own->menuFlags, 0);
#ifdef ENABLE_FALLOUT_VR
            own->pipboyCursorEnabled = true;
            flags = USES_CURSOR | 0x100;
            own->RefreshCursor();
            a_tally.check(CURSOR, !own->pipboyCursorEnabled && flags == 0x100, [&] {
                return std::format("the cursor is {} and the flags {:#x}", own->pipboyCursorEnabled, flags);
            });
#else
            auto* devices = RE::BSInputDeviceManager::GetSingleton();
            std::array<std::uintptr_t, 16> table{};
            table[3] = reinterpret_cast<std::uintptr_t>(&sayYes);
            std::array<std::uintptr_t, 0x80> gamepad{ reinterpret_cast<std::uintptr_t>(table.data()) };
            constexpr std::size_t GAMEPAD = 2;
            const Swapped device(devices->devices[GAMEPAD], reinterpret_cast<RE::BSInputDevice*>(gamepad.data()));
            if (!devices->QUsingGamepad()) {
                return a_tally.leave({ CURSOR, "PipboyMenu::GetCurrentPage" }, "the own gamepad isn't taken for one in use");
            }
            auto& page = RE::PipboyMenu::GetCurrentPage();
            const Swapped keep(page, std::uint32_t{ 0 });

            struct Case
            {
                std::uint32_t page;
                bool question;
                bool shown;
            };

            for (const auto& one :
                { Case{ 3, false, true }, Case{ 3, true, false }, Case{ 3, false, true }, Case{ 2, false, false }, Case{ 3, false, true }, Case{ 0, false, false } }) {
                page = one.page;
                own->showingModalMessage = one.question;
                flags = 0x100;
                own->RefreshCursor();
                const auto wrong = [&] {
                    return std::format("on page {} {} a question: the cursor {}, the flags {:#x}", one.page, one.question ? "with" : "without", own->pipboyCursorEnabled, flags);
                };
                const bool holds = own->pipboyCursorEnabled == one.shown && flags == (one.shown ? 0x100 | USES_CURSOR : 0x100);
                a_tally.check(CURSOR, holds, wrong);
                if (!one.question) {
                    a_tally.check("PipboyMenu::GetCurrentPage", own->pipboyCursorEnabled == one.shown, wrong);
                }
            }
#endif
        }

        // ---- fading

        /**
         * An own fade node far beyond its fade distance: the culler's test finds it too far while fading is on, and not while it is off.
         */
        void judgeFading(Checks& a_tally)
        {
            auto* camera = RE::Main::WorldRootCamera();
            const RE::NiPointer<RE::BSFadeNode> node(RE::BSFadeNode::Create());
            if (!camera || !node) {
                return a_tally.leave({ "BSFadeNode::GetFadeEnabled" }, "no camera");
            }
            node->Init();
            node->worldBound.fRadius = 50.0F;
            node->GetFadeNodeRuntimeData().boundRadius = 50.0F;
            node->world.translate = camera->world.translate + RE::NiPoint3(1.0e6F, 0.0F, 0.0F);
            node->SetRange(4.0F, 8.0F);
            auto& enabled = RE::BSFadeNode::GetFadeEnabled();
            const Swapped keep(enabled, true);
            const bool on = node->CheckFadeRadius(camera);
            enabled = false;
            const bool off = node->CheckFadeRadius(camera);
            a_tally.check("BSFadeNode::GetFadeEnabled", !on && off, [&] {
                return std::format("within its fade distance is {} with fading, {} without", on, off);
            });
        }

        // ---- who plays in the same paired animation

        /**
         * A character of a paired animation, as far as the questions read it.
         */
        struct Character
        {
            std::array<std::byte, 0x108> before{};
            RE::ObjectRefHandle handle;
            std::array<std::byte, 0x36> between{};
            bool known = true;
            std::array<std::byte, 0xD> after{};
        };

        static_assert(sizeof(Character) == 0x150);
        static_assert(offsetof(Character, known) == 0x142);

        /**
         * Two animations of an own manager, one of a pair and one of a single reference, and handles that belong to none.
         */
        void judgeScenes(Checks& a_tally)
        {
            constexpr auto ALL = "BGSSynchronizedAnimationManager::FindSceneCharacters";
            constexpr auto SAME = "BGSSynchronizedAnimationManager::AreReferencesInSameScene";
            const auto handles = [] {
                // numbers alone: nothing looks up what they name
                std::array<RE::ObjectRefHandle, 4> all;
                for (std::uint32_t i = 0; i < all.size(); ++i) {
                    at<std::uint32_t>(&all[i], 0) = 0x1000 + i;
                }
                return all;
            }();
            std::array<Character, 2> pair;
            pair[0].handle = handles[0];
            pair[1].handle = handles[1];
            std::array<Character, 1> single;
            single[0].handle = handles[2];
            std::array<Blank<RE::BGSSynchronizedAnimationInstance>, 2> scenes;
            const auto fill = [](RE::BGSSynchronizedAnimationInstance& a_scene, Character* a_characters, const std::uint32_t a_count) {
                at<Character*>(&a_scene, 0x10) = a_characters;
                at<std::uint32_t>(&a_scene, 0x18) = a_count;
                at<std::uint32_t>(&a_scene, 0x20) = a_count;
            };
            fill(*scenes[0], single.data(), 1);
            fill(*scenes[1], pair.data(), 2);
            Blank<RE::BGSSynchronizedAnimationManager> manager;
            std::array<RE::BGSSynchronizedAnimationInstance*, 2> list{ &*scenes[0], &*scenes[1] };
            at<void*>(&manager->currentSynchAnims, 0) = list.data();
            at<std::uint32_t>(&manager->currentSynchAnims, 0x8) = 2;
            at<std::uint32_t>(&manager->currentSynchAnims, 0x10) = 2;

            const auto look = [&](const RE::ObjectRefHandle& a_who, const std::vector<RE::ObjectRefHandle>& a_wanted) {
                RE::BSScrapArray<RE::ObjectRefHandle> found;
                const bool answer = manager->FindSceneCharacters(a_who, found);
                bool same = found.size() == a_wanted.size();
                for (std::uint32_t i = 0; same && i < found.size(); ++i) {
                    same = found[i] == a_wanted[i];
                }
                a_tally.check(ALL, answer == !a_wanted.empty() && same, [&] {
                    return std::format("answers {} with {} characters, not {}", answer, found.size(), a_wanted.size());
                });
            };
            look(handles[0], { handles[0], handles[1] });
            look(handles[1], { handles[0], handles[1] });
            look(handles[2], { handles[2] });
            look(handles[3], {});
            const auto together = [&](const std::size_t a_one, const std::size_t a_other, const bool a_wanted) {
                a_tally.answer(SAME, manager->AreReferencesInSameScene(handles[a_one], handles[a_other]), a_wanted, [&] {
                    return std::format("for {} and {}", a_one, a_other);
                });
            };
            together(0, 1, true);
            together(1, 0, true);
            together(0, 2, false);
            together(2, 1, false);
            together(3, 0, false);
        }

        // ---- the cached rays of the feet

        /**
         * The object built in own memory is the class's, is the game's one until the bench puts that back, and has its 50 rays.
         */
        void judgeFootRays(Checks& a_tally)
        {
            constexpr std::uint32_t RAYS = 50;
            static const REL::Relocation<RE::BGSFootIkRaycastInterfaceDB**> singleton{ REL::VariantID(1127541, 2690997, 0x5A38C30, 4798290) };
            auto* before = *singleton;
            // the memory of its two lists stays
            Blank<RE::BGSFootIkRaycastInterfaceDB> own;
            auto* made = own->ctor();
            const auto* now = *singleton;
            *singleton = before;
            const auto count = readAt<std::uint32_t>(made, 0x50);
            a_tally.check("BGSFootIkRaycastInterfaceDB::ctor",
                made == &*own && now == made && now != before && className(made) == "BGSFootIkRaycastInterfaceDB" && count == RAYS && readAt<void*>(made, 0x40),
                [&] {
                    return std::format("a {} with {} rays, the game's one {}", className(made), count, now == made);
                });
        }

        // ---- models asked for together

        /**
         * A list of model handles of the bench's own. What it asks for is loaded already, so that no loader comes back to it; the handle in it
         * keeps the model for the session.
         */
        void judgeModelRequest(Checks& a_tally)
        {
            constexpr auto BINDING = "BSModelDB::QueuedHandles::AddRequest";
            constexpr std::size_t MODEL = 0x20;
            auto* form = findForm<RE::TESObjectMISC>([](RE::TESObjectMISC& a_object) {
                const auto* model = a_object.GetModel();
                return model && *model;
            });
            if (!form) {
                return a_tally.leave({ BINDING }, "no object has a model");
            }
            const std::string wanted(form->GetModel());
            const RE::BSModelDB::DBTraits::ArgsType args{};
            RE::NiPointer<RE::NiNode> model;
            if (RE::BSModelDB::Demand(wanted.c_str(), std::addressof(model), args) != RE::BSResource::ErrorCode::kNone || !model) {
                return a_tally.leave({ BINDING }, "the model can't be loaded");
            }
            Blank<RE::BSModelDB::QueuedHandles> own;
            std::construct_at(&own->entries);
            own->pending = 0xFFFFFFFF;
            const auto none = own->AddRequest("REBench\\None.nif", args);
            const auto empty = own->AddRequest("", args);
            const auto before = own->entries.size();
            const auto result = own->AddRequest(wanted.c_str(), args);
            const auto* entry = own->entries.empty() ? nullptr : own->entries[0].entry;
            const auto* found = entry ? readAt<RE::NiNode*>(entry, MODEL) : nullptr;
            a_tally.check(BINDING, none != RE::BSResource::ErrorCode::kNone && empty == RE::BSResource::ErrorCode::kNone && before == 0, [&] {
                return std::format("a model that isn't there gives {}, no path {}, and the list has {}", std::to_underlying(none), std::to_underlying(empty), before);
            });
            a_tally.check(BINDING, result == RE::BSResource::ErrorCode::kNone && own->entries.size() == 1 && found == model.get() && own->busyCount == 0, [&] {
                return std::format("{} gives {}, the list has {} with the model {}, {} busy",
                    wanted,
                    std::to_underlying(result),
                    own->entries.size(),
                    found == model.get(),
                    own->busyCount);
            });
        }

        Step ownThings(Context& ctx)
        {
            Checks tally;
            judgeEdge(tally);
            judgeCull(tally);
            judgeTextPairs(tally);
            judgeCursor(tally);
            judgeFading(tally);
            judgeScenes(tally);
            judgeFootRays(tally);
            judgeModelRequest(tally);
            return tally.result(ctx);
        }

        REBENCH_PROBE("R43", "own-things", Safety::Mutating,
            {
                .kind = Kind::Call,
                .needs = { "world" },
                .description = "an own navmesh, culler, terminal text, menu, fade node, paired animation and model list are used as their functions say",
            },
            ownThings);
    }
}
