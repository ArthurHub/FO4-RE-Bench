// The VR: checked sweep, area worldforms: forms and cells of the probe's own, quest aliases and journal, scenes,
// locations, the sky, fade nodes, voice paths, the decal manager, workshop scrap and build counts, and two load-time hook
// IDs. Each probe works on what it made or puts back what it changed, and checks through something other than the
// binding: a tested binding, an engine invariant, the field the engine writes, RTTI.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/common/CommonUtils.h"
#include "core/game/Placing.h"
#include "core/probe/Probe.h"
#include "core/re/Rtti.h"

namespace re_bench::probe::sweep_worldforms
{
    namespace
    {
        using Check = std::optional<std::string>;

        constexpr std::uint32_t STIMPAK = 0x23736;
        constexpr std::uint32_t COMMONWEALTH = 0x3C;
        constexpr std::uint32_t DEFAULT_CLIMATE = 0x15F;
        constexpr std::uint32_t PLAYER_ALIAS = 0xFFFFFFFE;
        constexpr std::uint32_t PLACING_FRAMES = 2;

        std::string className(const void* object)
        {
            const auto rtti = object ? re::rttiName(object) : std::nullopt;
            return rtti ? rtti->name : "null";
        }

        std::string text(const RE::BSStringT<char>& a_text)
        {
            return a_text.c_str() ? std::string(a_text.c_str()) : std::string();
        }

        /**
         * Places a_object 120 units in front of the player (a_side to the right), as a reference the probe owns.
         */
        RE::NiPointer<RE::TESObjectREFR> placeOwn(Context& ctx, RE::TESBoundObject& a_object, const float a_side)
        {
            const auto& player = *RE::PlayerCharacter::GetSingleton();
            const float heading = player.data.angle.z;
            auto position = player.data.location;
            position.x += std::sin(heading) * 120.0f + std::cos(heading) * a_side;
            position.y += std::cos(heading) * 120.0f - std::sin(heading) * a_side;
            position.z += 60.0f;
            const auto handle = f4cf::game::placeInWorld(a_object, position, 0.0f);
            auto reference = handle ? handle.get() : RE::NiPointer<RE::TESObjectREFR>();
            if (reference) {
                ctx.ownRef(reference->GetFormID());
            }
            return reference;
        }

        void removeOwn(Context& ctx, RE::NiPointer<RE::TESObjectREFR>& a_reference)
        {
            if (a_reference) {
                ctx.destroyRef(a_reference->GetFormID(), [&] {
                    f4cf::game::deleteReference(*a_reference);
                });
                a_reference = nullptr;
            }
        }

        /**
         * The probe's placed references, kept across its steps; finish() deletes them.
         */
        struct Placed
        {
            std::vector<RE::NiPointer<RE::TESObjectREFR>> references;
        };

        Step finish(Context& ctx, Placed& a_placed, const Check& a_bad, std::string_view a_passed)
        {
            for (auto& reference : a_placed.references) {
                removeOwn(ctx, reference);
            }
            a_placed = {};
            return a_bad ? Step::fail(*a_bad) : Step::pass(std::string(a_passed));
        }

        /**
         * Places a_count stimpaks on the first step; true once they are there (the step after).
         */
        std::optional<Check> placeStimpaks(Context& ctx, Placed& a_placed, const std::size_t a_count)
        {
            if (ctx.step() == 0) {
                auto* stimpak = RE::TESForm::GetFormByID<RE::TESBoundObject>(STIMPAK);
                if (!stimpak) {
                    return Check{ "there is no stimpak" };
                }
                for (std::size_t i = 0; i < a_count; ++i) {
                    auto reference = placeOwn(ctx, *stimpak, 40.0f * static_cast<float>(i));
                    if (!reference) {
                        return Check{ "a stimpak wasn't placed" };
                    }
                    a_placed.references.push_back(std::move(reference));
                }
                return std::nullopt;
            }
            return ctx.step() < PLACING_FRAMES ? std::nullopt : std::optional<Check>{ Check{} };
        }
    }

    // ---------------------------------------------------------------------------------------------- forms of the probe's own
    namespace
    {
        /**
         * SetFile with a master and two files of the probe's own that aren't: a file that isn't a master goes after those
         * there are, a master takes the place of the ones that aren't. The form ends without files.
         */
        Check checkFileOrder(Context& ctx, RE::TESObjectMISC& a_made, RE::TESFile& a_master)
        {
            // zeroed: no flag, so no master, and no thread-safe parent
            struct alignas(16) Storage
            {
                std::array<std::byte, sizeof(RE::TESFile)> bytes{};
            };

            static const auto storage = std::make_unique<std::array<Storage, 2>>();
            const std::array own{ reinterpret_cast<RE::TESFile*>((*storage)[0].bytes.data()), reinterpret_cast<RE::TESFile*>((*storage)[1].bytes.data()) };
            const auto files = [&] {
                std::string text;
                const auto* list = a_made.sourceFiles.array;
                for (std::uint32_t i = 0; list && i < list->size(); ++i) {
                    const auto* file = (*list)[i];
                    text += file == &a_master ? "M" : file == own[0] ? "a" : file == own[1] ? "b" : "?";
                }
                return text;
            };
            std::array<std::string, 5> seen;
            a_made.SetFile(own[0]);
            a_made.SetFile(own[1]);
            seen[0] = files();
            a_made.SetFile(&a_master);
            seen[1] = files();
            a_made.SetFile(own[0]);
            seen[2] = files();
            a_made.SetFile(nullptr);
            seen[3] = files();
            a_made.SetFile(nullptr);
            seen[4] = files();
            ctx.note("files after a, b, M(aster), a, null, null", std::format("{} {} {} {} '{}'", seen[0], seen[1], seen[2], seen[3], seen[4]));
            if (seen != std::array<std::string, 5>{ "ab", "M", "Ma", "M", "" }) {
                return "SetFile doesn't add a file that isn't a master, or a master doesn't take their place";
            }
            return std::nullopt;
        }

        /**
         * A misc item made by its form factory: the TESForm constructor gives it the data handler's next ID and puts it
         * in the form map (VR 0x158A60 calls GetNextID, then inserts it). CopyAllComponents copies another misc item's
         * name, model and value into it; SetFile adds Fallout4.esm to its files and SetFile(null) takes the last off.
         */
        Check checkMadeForm(Context& ctx, RE::TESDataHandler& a_data, RE::TESObjectMISC& a_made)
        {
            const auto id = a_made.GetFormID();
            ctx.note("made", std::format("TESObjectMISC {:08X}", id));
            if ((id >> 24) != 0xFF || RE::TESForm::GetFormByID(id) != &a_made) {
                return std::format("the factory's form {:08X} has no FF ID in the form map", id);
            }
            if (!a_data.IsFormIDInUse(id) || !a_data.IsFormIDInUse(0x14)) {
                return "IsFormIDInUse is false for the made form or the player";
            }

            RE::TESObjectMISC* source = nullptr;
            for (auto* misc : a_data.GetFormArray<RE::TESObjectMISC>()) {
                if (misc && misc != &a_made && std::strlen(misc->GetFullName()) > 0 && std::strlen(misc->GetModel()) > 0 && misc->GetFormValue() > 0) {
                    source = misc;
                    break;
                }
            }
            if (!source) {
                return "no misc item with a name, a model and a value";
            }
            a_made.CopyAllComponents(source);
            ctx.note("copied", std::format("{:08X} '{}' {} {}", source->GetFormID(), source->GetFullName(), source->GetModel(), source->GetFormValue()));
            if (std::string_view(a_made.GetFullName()) != source->GetFullName() || std::string_view(a_made.GetModel()) != source->GetModel() ||
                a_made.GetFormValue() != source->GetFormValue()) {
                return std::format("CopyAllComponents gave '{}' {} {}", a_made.GetFullName(), a_made.GetModel(), a_made.GetFormValue());
            }

            auto* esm = const_cast<RE::TESFile*>(a_data.LookupModByName("Fallout4.esm"));
            if (!esm) {
                return "Fallout4.esm isn't loaded";
            }
            const auto* before = a_made.GetFile(0);
            if (before) {
                // the constructor gave it the data handler's active file (VR 0x158B64): the sequence below assumes none
                return std::format("the made form came with the file {}", before->GetFilename());
            }
            a_made.SetFile(esm);
            const auto* set = a_made.GetFile(0);
            const auto* last = a_made.GetFile(-1);
            a_made.SetFile(nullptr);
            const auto* after = a_made.GetFile(0);
            ctx.note("files", std::format("{} -> {} -> {}", before ? before->GetFilename() : "none", set ? set->GetFilename() : "none", after ? after->GetFilename() : "none"));
            if (before || set != esm || last != esm || after) {
                return "SetFile(Fallout4.esm) didn't make it the form's only file, or SetFile(null) didn't take it off";
            }
            return checkFileOrder(ctx, a_made, *esm);
        }

        /**
         * The data handler's released form IDs, through CL's GetRuntimeData: 0xFF0 on 1.10.163, 0xFF8 on 1.10.984 and
         * 1.11.x (RemoveIDFromDataHandler NG/AE 2192310 pushes onto +0xFF8), 0x17C0 on VR.
         */
        RE::BSTArray<std::uint32_t>& releasedIDs(RE::TESDataHandler& a_data)
        {
            return a_data.GetRuntimeData().releasedFormIDArray;
        }

        /**
         * AddFormToDataHandler puts the form in its type's array, ReleaseForm takes it out (VR 0x1168C0: formArrays at
         * 0x68 + type * 0x18). RemoveFromDataStructures takes it out of the form map and gives its ID back: the data
         * handler's releasedFormIDArray ends with it (RemoveIDFromDataHandler, VR 0x11D370, pushes onto +0x17C0, the
         * runtime data's VR offset). RemoveIDFromDataHandler alone pushes an FF ID again and ignores another.
         */
        Check checkReleases(Context& ctx, RE::TESDataHandler& a_data, RE::TESObjectMISC& a_made)
        {
            const auto id = a_made.GetFormID();
            auto& miscs = a_data.GetFormArray<RE::TESObjectMISC>();
            const auto holds = [&] {
                return std::ranges::find(miscs, &a_made) != miscs.end();
            };
            if (!a_data.AddFormToDataHandler(&a_made) || !holds()) {
                return "AddFormToDataHandler didn't put the made form in the misc array";
            }
            a_data.ReleaseForm(&a_made);
            if (holds()) {
                return "ReleaseForm left the made form in the misc array";
            }

            auto& released = releasedIDs(a_data);
            const auto count = released.size();
            a_made.RemoveFromDataStructures();
            const bool gone = RE::TESForm::GetFormByID(id) == nullptr;
            const bool pushed = released.size() == count + 1 && released.back() == id;
            ctx.note("released IDs", std::format("{} before, {} after RemoveFromDataStructures", count, released.size()));
            if (!gone || !pushed) {
                return std::format("RemoveFromDataStructures: in the form map {}, ID pushed onto releasedFormIDArray {}", !gone, pushed);
            }
            if (a_data.IsFormIDInUse(id)) {
                ctx.note("IsFormIDInUse", "true for the released ID (the save or the unloaded set holds it)");
            }
            released.pop_back();
            a_data.RemoveIDFromDataHandler(0x14);
            const bool ignored = released.size() == count;
            a_data.RemoveIDFromDataHandler(id);
            if (!ignored || released.size() != count + 1 || released.back() != id) {
                return std::format("RemoveIDFromDataHandler: the player's ID ignored {}, the made ID pushed {}", ignored, released.size() == count + 1);
            }
            return std::nullopt;
        }

        /**
         * NewCell makes an exterior cell of the Commonwealth at a free grid place (it returns null for a null world: VR
         * 0x11A79A), which GetCellFromKey (tested) then finds; ReleaseForm takes it out of the world again (VR 0x1169E9,
         * TESWorldSpace::RemoveCell) and RemoveFromDataStructures out of the form map.
         */
        Check checkNewCell(Context& ctx, RE::TESDataHandler& a_data)
        {
            auto* world = RE::TESForm::GetFormByID<RE::TESWorldSpace>(COMMONWEALTH);
            if (!world) {
                return "there is no Commonwealth";
            }
            std::int32_t x = 0, y = 0;
            std::uint32_t key = 0;
            bool free = false;
            for (std::int32_t at = 90; at < 120 && !free; ++at) {
                x = at;
                y = -at;
                key = (static_cast<std::uint32_t>(x) << 16) | (static_cast<std::uint32_t>(y) & 0xFFFF);
                free = world->GetCellFromKey(key) == nullptr;
            }
            if (!free) {
                return "no free grid place in the Commonwealth";
            }
            char name[] = "REBenchSweepCell";
            if (a_data.NewCell(name, x, y, nullptr)) {
                return "NewCell made a cell with no world";
            }
            auto* cell = a_data.NewCell(name, x, y, world);
            if (!cell) {
                return "NewCell made no cell";
            }
            const auto id = cell->GetFormID();
            ctx.note("cell", std::format("{:08X} at {}, {} ({})", id, x, y, className(cell)));
            const bool found = world->GetCellFromKey(key) == cell;
            const bool right = className(cell) == "TESObjectCELL" && !cell->IsInterior() && (id >> 24) == 0xFF && RE::TESForm::GetFormByID(id) == cell;
            a_data.ReleaseForm(cell);
            const bool released = world->GetCellFromKey(key) == nullptr;
            cell->RemoveFromDataStructures();
            if (!found || !right || !released) {
                return std::format("NewCell: in the world {}, an exterior cell with an FF ID {}; ReleaseForm took it out {}", found, right, released);
            }
            return std::nullopt;
        }

        /**
         * GetFormTypeFromString against the form type enum and the game's own forms of each type: a code of any case gives
         * its type, an unknown one kNONE (VR 0x15A470 compares without case over the 0x9F entries).
         */
        Check checkFormTypes(Context& ctx, RE::TESDataHandler& a_data)
        {
            struct Code
            {
                const char* upper;
                const char* lower;
                RE::ENUM_FORM_ID type;
            };

            constexpr Code CODES[] = {
                { "WEAP", "weap", RE::ENUM_FORM_ID::kWEAP },
                { "NPC_", "npc_", RE::ENUM_FORM_ID::kNPC_ },
                { "CELL", "cell", RE::ENUM_FORM_ID::kCELL },
                { "QUST", "qust", RE::ENUM_FORM_ID::kQUST },
                { "VTYP", "vtyp", RE::ENUM_FORM_ID::kVTYP },
                { "SCEN", "scen", RE::ENUM_FORM_ID::kSCEN },
            };
            for (const auto& code : CODES) {
                const auto upper = RE::TESForm::GetFormTypeFromString(code.upper);
                const auto lower = RE::TESForm::GetFormTypeFromString(code.lower);
                const auto& forms = a_data.formArrays[std::to_underlying(code.type)];
                const auto* first = forms.empty() ? nullptr : forms.front();
                if (upper != code.type || lower != code.type || (first && first->GetFormType() != upper)) {
                    return std::format("GetFormTypeFromString({}) gives {:X} / {:X}, its forms are {:X}",
                        code.upper,
                        std::to_underlying(upper),
                        std::to_underlying(lower),
                        first ? std::to_underlying(first->GetFormType()) : 0);
                }
            }
            if (RE::TESForm::GetFormTypeFromString("ZZZQ") != RE::ENUM_FORM_ID::kNONE) {
                return "GetFormTypeFromString of an unknown code isn't kNONE";
            }
            ctx.note("form types", std::format("{} codes", std::size(CODES)));
            return std::nullopt;
        }

        Step checkOwnForms(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* factory = RE::ConcreteFormFactory<RE::TESObjectMISC>::GetFormFactory();
            if (!data || !factory) {
                return Step::fail("no data handler or misc factory");
            }
            Check bad = checkFormTypes(ctx, *data);
            if (!bad) {
                // never freed: its ID is given back, and the engine may hand that ID out again
                auto* made = factory->Create();
                bad = made ? checkMadeForm(ctx, *data, *made) : Check{ "the misc factory made nothing" };
                if (!bad) {
                    bad = checkReleases(ctx, *data, *made);
                }
            }
            if (!bad) {
                bad = checkNewCell(ctx, *data);
            }
            return bad ? Step::fail(*bad) : Step::pass();
        }
    }

    // A misc item made by its factory, copied from another, given a file, added to and released from the data handler, and
    // taken out of the form map; a cell made in the Commonwealth and released; form type codes
    REBENCH_PROBE("Sweep", "worldforms-own-forms", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESForm::CopyAllComponents, SetFile, RemoveFromDataStructures, GetFormTypeFromString; TESDataHandler::IsFormIDInUse, ReleaseForm, "
                           "RemoveIDFromDataHandler, NewCell and GetRuntimeData's releasedFormIDArray, on a misc item and a cell of the probe's own",
        },
        checkOwnForms);

    // ---------------------------------------------------------------------------------------------- load-time hook IDs
    namespace
    {
        /**
         * Whether the code at a_function has a call or jump (E8 or E9) to a_target within a_bytes.
         */
        bool reaches(const std::uintptr_t a_function, const std::uintptr_t a_target, const std::size_t a_bytes)
        {
            if (!a_function || !a_target) {
                return false;
            }
            const auto* code = reinterpret_cast<const std::uint8_t*>(a_function);
            for (std::size_t i = 0; i + 5 <= a_bytes; ++i) {
                if (code[i] == 0xE8 || code[i] == 0xE9) {
                    std::int32_t rel = 0;
                    std::memcpy(&rel, code + i + 1, 4);
                    if (a_function + i + 5 + rel == a_target) {
                        return true;
                    }
                }
            }
            return false;
        }

        /**
         * The callers on VR, matched to their 1.10.163 functions by IDMatch (similarity 1.0); neither is in the VR
         * Address Library, so each is VariantID(og, 0, vr), read on VR only.
         */
        Step checkLoaderEdges(Context& ctx)
        {
            if (!REL::Module::IsVR()) {
                ctx.note("edges", "read on VR only");
                return Step::pass();
            }
            // OG 683614 calls LoadAllChildDataForAllQuests at +0x42B; OG 1499951 TESTexture's chunk loader at +0x38
            static REL::Relocation<std::uintptr_t> questLoader{ REL::VariantID(683614, 0, 0x7EA7E0) };
            static REL::Relocation<std::uintptr_t> textureLoader{ REL::VariantID(1499951, 0, 0x2731E0) };
            const bool quests = reaches(questLoader.address(), RE::TESQuest::LoadAllChildDataForAllQuestsID.address(), 0x450);
            const bool textures = reaches(textureLoader.address(), RE::TESTexture::LoadTextureChunkID.address(), 0x60);
            ctx.note("edges", std::format("quests {}, textures {}", quests, textures));
            return quests && textures ? Step::pass() : Step::fail("a load-time hook ID isn't its caller's callee");
        }
    }

    // The two load-time hook IDs are the callees of their callers' calls (VR)
    REBENCH_PROBE("Sweep", "worldforms-loader-edges", Safety::Safe,
        {
            .kind = Kind::Read,
            .frameBudget = 10,
            .description = "TESQuest::LoadAllChildDataForAllQuestsID and TESTexture::LoadTextureChunkID are called by their VR callers (OG 683614, 1499951)",
        },
        checkLoaderEdges);

    // ---------------------------------------------------------------------------------------------- quest aliases and journal
    namespace
    {
        using AliasFlag = RE::BGSBaseAlias::FLAGS;

        // an alias with any of these would reserve, name, protect or keep the reference: none is picked
        constexpr std::uint32_t AVOIDED_FLAGS = std::to_underlying(AliasFlag::kReserves) | std::to_underlying(AliasFlag::kQuestObject) | std::to_underlying(AliasFlag::kEssential) |
                                                std::to_underlying(AliasFlag::kStoreName) | std::to_underlying(AliasFlag::kProtected) | std::to_underlying(AliasFlag::kUsesNames);

        /**
         * A reference alias (by RTTI, not a collection) of a quest whose aliasedHandles has its slot and holds nothing
         * there: StoreRefHandleInAlias writes the slot without a size check (VR 0x5C5B00). Quests that don't run first.
         */
        struct AliasPick
        {
            RE::TESQuest* quest = nullptr;
            RE::BGSRefAlias* alias = nullptr;
            std::uint32_t index = 0;
        };

        std::optional<AliasPick> pickAlias()
        {
            for (const bool running : { false, true }) {
                for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                    if (!quest || ((quest->data.flags & 1) != 0) != running) {
                        continue;
                    }
                    for (std::uint32_t i = 0; i < quest->aliases.size(); ++i) {
                        auto* base = quest->aliases[i];
                        if (!base || className(base) != "BGSRefAlias" || (base->flags.underlying() & AVOIDED_FLAGS) != 0) {
                            continue;
                        }
                        if (quest->GetAliasIndex(base->aliasID) != i || quest->aliasedHandles.size() <= i || !quest->aliasedHandles[i].empty()) {
                            continue;
                        }
                        return AliasPick{ quest, static_cast<RE::BGSRefAlias*>(base), i };
                    }
                }
            }
            return std::nullopt;
        }

        /**
         * Whether a reference's alias list (ForEachAlias, tested) has the alias.
         */
        class AliasFinder : public RE::TESObjectREFRDef::IAliasFunctor
        {
        public:
            explicit AliasFinder(const RE::BGSRefAlias* a_wanted)
                : wanted(a_wanted)
            {}

            std::uint32_t Visit(RE::BGSRefAlias* a_alias) override
            {
                found = found || a_alias == wanted;
                return 1;
            }

            const RE::BGSRefAlias* wanted;
            bool found = false;
        };

        bool inAlias(RE::TESObjectREFR& a_ref, const RE::BGSRefAlias* a_alias)
        {
            AliasFinder finder{ a_alias };
            a_ref.ForEachAlias(finder);
            return finder.found;
        }

        std::uint32_t aliased(RE::TESQuest& a_quest, const std::uint32_t a_aliasID)
        {
            RE::ObjectRefHandle held;
            a_quest.GetAliasedRef(&held, a_aliasID);
            return held.native_handle();
        }

        bool promoted(const RE::TESQuest& a_quest, const RE::ObjectRefHandle& a_handle)
        {
            return std::ranges::any_of(a_quest.promotedRefsArray, [&](const RE::ObjectRefHandle& a_held) {
                return a_held.native_handle() == a_handle.native_handle();
            });
        }

        /**
         * The handle writers on the picked alias, each read back through GetAliasedRef / IsAliasedRef (tested), then the
         * alias data on stimpak B through ForEachAlias / HasAlias (tested): ApplyToRef adds it, ClearAliasFromRef takes it
         * off, AddAliasToRef adds it and B's handle to promotedRefsArray, but leaves the handles alone. The alias is
         * emptied again and totalRefsAliased put back.
         */
        Check checkAliasWrites(Context& ctx, const AliasPick& a_pick, RE::TESObjectREFR& a_first, RE::TESObjectREFR& a_second)
        {
            auto& quest = *a_pick.quest;
            auto& alias = *a_pick.alias;
            const auto id = alias.aliasID;
            const RE::ObjectRefHandle first{ &a_first };
            const RE::ObjectRefHandle second{ &a_second };
            const auto total = quest.totalRefsAliased;
            ctx.note("alias",
                std::format("quest {:08X} '{}', alias {} at {}, quest running {}", quest.GetFormID(), quest.GetFormEditorID(), id, a_pick.index, (quest.data.flags & 1) != 0));
            if (aliased(quest, id) != 0) {
                return "the picked alias holds a reference";
            }
            const auto locked = [&](const auto& a_call) {
                quest.aliasAccessLock.lock_write();
                a_call();
                quest.aliasAccessLock.unlock_write();
            };
            Check bad;
            locked([&] {
                quest.StoreRefHandleInAlias(id, first);
            });
            // VR and 1.10.163 count the first fill (VR 0x5C5B45); 1.10.984 and later don't in this function
            const bool counted = REL::Module::IsNG() || quest.totalRefsAliased == total + 1;
            ctx.note("totalRefsAliased", std::format("{} -> {}", total, quest.totalRefsAliased));
            if (aliased(quest, id) != first.native_handle() || !quest.IsAliasedRef(id, first) || !counted) {
                bad = std::format("StoreRefHandleInAlias: the alias holds {:X}, totalRefsAliased {} from {}", aliased(quest, id), quest.totalRefsAliased, total);
            }
            if (!bad) {
                locked([&] {
                    quest.SwapAliasedRefsAt(a_pick.index, second, second);
                });
                const bool kept = aliased(quest, id) == first.native_handle();
                locked([&] {
                    quest.SwapAliasedRefsAt(a_pick.index, first, second);
                });
                if (!kept || aliased(quest, id) != second.native_handle()) {
                    bad = std::format("SwapAliasedRefsAt: a handle it doesn't hold changed it {}, the held one swapped {}", !kept, aliased(quest, id) == second.native_handle());
                }
            }
            if (!bad) {
                locked([&] {
                    quest.SwapAliasedRefs(alias, second, first);
                });
                if (aliased(quest, id) != first.native_handle()) {
                    bad = "SwapAliasedRefs didn't swap the alias's handle back";
                }
            }
            if (!bad) {
                const bool before = a_second.HasAlias();
                alias.ApplyToRef(second, false);
                const bool applied = inAlias(a_second, &alias) && a_second.HasAlias();
                quest.ClearAliasFromRef(alias, a_second);
                const bool cleared = !inAlias(a_second, &alias) && !a_second.HasAlias();
                if (before || !applied || !cleared) {
                    bad = std::format("ApplyToRef gave B the alias {}, ClearAliasFromRef took it off {} (B had one before: {})", applied, cleared, before);
                }
            }
            if (!bad) {
                quest.AddAliasToRef(alias, a_second);
                const bool data = inAlias(a_second, &alias);
                const bool isPromoted = promoted(quest, second);
                const bool handlesKept = aliased(quest, id) == first.native_handle();
                quest.ClearAliasFromRef(alias, a_second);
                if (!data || !isPromoted || !handlesKept || inAlias(a_second, &alias)) {
                    bad = std::format("AddAliasToRef: alias data {}, promoted handle {}, handles kept {}; cleared again {}",
                        data,
                        isPromoted,
                        handlesKept,
                        !inAlias(a_second, &alias));
                }
            }
            locked([&] {
                quest.StoreRefHandleInAlias(id, RE::ObjectRefHandle{});
            });
            quest.totalRefsAliased = total;
            auto& promotedRefs = quest.promotedRefsArray;
            for (auto it = promotedRefs.begin(); it != promotedRefs.end();) {
                it = it->native_handle() == second.native_handle() ? promotedRefs.erase(it) : std::next(it);
            }
            if (!bad && aliased(quest, id) != 0) {
                bad = "the alias wasn't emptied again";
            }
            return bad;
        }

        RE::BGSQuestInstanceText* currentInstance(const RE::TESQuest& a_quest)
        {
            for (auto* instance : a_quest.instanceData) {
                if (instance && instance->id == a_quest.currentInstanceID) {
                    return instance;
                }
            }
            return nullptr;
        }

        /**
         * A stage item's journal text as the tested bindings make it: GetJournalTextForStageItem, then ParseString.
         */
        std::string journalText(RE::TESQuest& a_quest, const std::uint16_t a_stage, const std::uint8_t a_item, const std::uint32_t a_instanceID)
        {
            RE::BSStringT<char> entry;
            a_quest.GetJournalTextForStageItem(entry, a_stage, a_item);
            RE::BGSQuestInstanceText::ParseString(&entry, &a_quest, a_instanceID);
            return text(entry);
        }

        /**
         * SetCurrentJournalText moves the current instance to another stage item with log text: the instance's fields
         * and GetCurrentJournalText (tested) follow; then it is put back.
         */
        Check checkJournal(Context& ctx)
        {
            for (auto* quest : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESQuest>()) {
                auto* instance = quest ? currentInstance(*quest) : nullptr;
                if (!instance) {
                    continue;
                }
                const auto oldStage = instance->journalStage;
                const auto oldItem = static_cast<std::uint8_t>(instance->journalStageItem);
                const auto oldText = journalText(*quest, oldStage, oldItem, instance->id);
                for (auto* stage : quest->stages) {
                    if (!stage) {
                        continue;
                    }
                    for (const auto* item : stage->items) {
                        const auto index = stage->data.index;
                        const auto expected = journalText(*quest, index, item->index, instance->id);
                        if (expected.empty() || expected == oldText) {
                            continue;
                        }
                        quest->SetCurrentJournalText(index, item->index);
                        RE::BSStringT<char> now;
                        quest->GetCurrentJournalText(now);
                        const bool moved = instance->journalStage == index && instance->journalStageItem == item->index && text(now) == expected;
                        quest->SetCurrentJournalText(oldStage, oldItem);
                        RE::BSStringT<char> back;
                        quest->GetCurrentJournalText(back);
                        ctx.note("journal", std::format("quest {:08X}: stage {} item {} -> {} {}", quest->GetFormID(), oldStage, oldItem, index, item->index));
                        if (!moved || instance->journalStage != oldStage || text(back) != oldText) {
                            return std::format("SetCurrentJournalText: moved {}, put back {}", moved, text(back) == oldText);
                        }
                        return std::nullopt;
                    }
                }
            }
            return "no quest instance with a second stage item that has log text";
        }

        Step checkQuests(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            const auto ready = placeStimpaks(ctx, placed, 2);
            if (!ready) {
                return Step::next();
            }
            Check bad = *ready;
            if (!bad) {
                const auto pick = pickAlias();
                bad = pick ? checkAliasWrites(ctx, *pick, *placed.references[0], *placed.references[1]) : Check{ "no empty reference alias with a handle slot" };
            }
            if (!bad) {
                bad = checkJournal(ctx);
            }
            return finish(ctx, placed, bad, "the alias writers and the journal setter hold");
        }
    }

    // Two placed stimpaks in an empty reference alias of a quest: stored, swapped, given and taken the alias's data, then
    // the alias emptied again; a quest instance's journal stage moved and put back
    REBENCH_PROBE("Sweep", "worldforms-quest-aliases", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "TESQuest::StoreRefHandleInAlias, SwapAliasedRefsAt, SwapAliasedRefs, AddAliasToRef, ClearAliasFromRef, SetCurrentJournalText; "
                           "BGSRefAlias::ApplyToRef, read back through GetAliasedRef, IsAliasedRef, ForEachAlias, HasAlias and GetCurrentJournalText",
        },
        checkQuests);

    // ---------------------------------------------------------------------------------------------- scenes
    namespace
    {
        constexpr std::uint8_t RUNNING = 1;
        constexpr std::uint8_t COMPLETE = 2;

        std::uint8_t statusOf(const RE::BGSSceneAction* a_action)
        {
            return a_action->status.underlying();
        }

        void setStatus(RE::BGSSceneAction* a_action, const std::uint8_t a_status)
        {
            *reinterpret_cast<std::uint8_t*>(&a_action->status) = a_status;
        }

        bool idle(const RE::BGSScene* a_scene)
        {
            return a_scene && !a_scene->templateScene && (a_scene->niFlags.flags & 0x1) == 0 && std::ranges::none_of(a_scene->actions, [](const RE::BGSSceneAction* a_action) {
                return a_action && (statusOf(a_action) & RUNNING);
            });
        }

        /**
         * EndPhase on phase 0 of an idle scene with its fragment marked queued (scriptEndRun), so none is queued: an
         * inactive phase answers false; an active one false until runEnd, then true with the three flags cleared (VR
         * 0x58A0E0). The phase is put back.
         */
        Check checkEndPhase(Context& ctx, RE::BGSScene& a_scene)
        {
            auto* phase = a_scene.phases[0];
            const auto active = phase->active;
            const auto queued = phase->scriptEndRun;
            const auto runEnd = phase->runEnd;
            phase->active = false;
            phase->scriptEndRun = true;
            phase->runEnd = true;
            const bool inactive = !phase->EndPhase(&a_scene, 0, true) && !phase->active && phase->runEnd;
            phase->active = true;
            phase->runEnd = false;
            const bool waits = !phase->EndPhase(&a_scene, 0, true) && phase->active;
            phase->runEnd = true;
            const bool ends = phase->EndPhase(&a_scene, 0, true) && !phase->active && !phase->scriptEndRun && !phase->runEnd;
            phase->active = active;
            phase->scriptEndRun = queued;
            phase->runEnd = runEnd;
            ctx.note("EndPhase", std::format("scene {:08X}: inactive {}, waiting {}, ended {}", a_scene.GetFormID(), inactive, waits, ends));
            return inactive && waits && ends ? std::nullopt : Check{ "EndPhase didn't answer as the phase's flags say" };
        }

        /**
         * SetCurrentActionComplete on a start-scene action given to the player's alias ID (0xFFFFFFFE, which
         * GetAliasedRef answers with the player) and marked running: another type leaves it running, its own type ends it
         * through EndAction (running off, complete on for an action that doesn't loop). The action is put back.
         */
        Check checkActionComplete(Context& ctx, RE::BGSScene& a_scene, RE::BGSSceneActionStartScene& a_action)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto actor = a_action.actorID;
            const auto status = statusOf(&a_action);
            auto* const started = a_action.scene;
            const auto startPhase = a_action.sceneStartPhase;
            a_action.actorID = PLAYER_ALIAS;
            setStatus(&a_action, RUNNING);
            a_scene.SetCurrentActionComplete(player, RE::BGSSceneAction::kTimer);
            const bool otherType = statusOf(&a_action) == RUNNING;
            a_scene.SetCurrentActionComplete(player, RE::BGSSceneAction::kStartScene);
            const auto ended = statusOf(&a_action);
            a_action.actorID = actor;
            setStatus(&a_action, status);
            a_action.scene = started;
            a_action.sceneStartPhase = startPhase;
            ctx.note("SetCurrentActionComplete", std::format("scene {:08X}: status {} after the timer type, {} after its own", a_scene.GetFormID(), otherType ? 1 : 0, ended));
            return otherType && (ended & RUNNING) == 0 && (ended & COMPLETE) != 0 ? std::nullopt
                                                                                  : Check{ "SetCurrentActionComplete didn't end the player's action of that type alone" };
        }

        Step checkScenes(Context& ctx)
        {
            RE::BGSScene* phaseScene = nullptr;
            RE::BGSScene* actionScene = nullptr;
            RE::BGSSceneActionStartScene* startAction = nullptr;
            for (auto* scene : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSScene>()) {
                if (!idle(scene)) {
                    continue;
                }
                if (!phaseScene && !scene->phases.empty() && scene->phases[0]) {
                    phaseScene = scene;
                }
                if (!actionScene && scene->parentQuest) {
                    for (auto* action : scene->actions) {
                        if (action && action->GetActionType() == RE::BGSSceneAction::kStartScene && !action->QIsLooping() && className(action) == "BGSSceneActionStartScene") {
                            actionScene = scene;
                            startAction = static_cast<RE::BGSSceneActionStartScene*>(action);
                            break;
                        }
                    }
                }
            }
            if (!phaseScene || !actionScene) {
                return Step::fail("no idle scene with a phase, or none with a start-scene action and a quest");
            }
            Check bad = checkEndPhase(ctx, *phaseScene);
            if (!bad) {
                bad = checkActionComplete(ctx, *actionScene, *startAction);
            }
            return bad ? Step::fail(*bad) : Step::pass();
        }
    }

    // A phase of an idle scene ended through its flags, an action of one ended for the player, each put back
    REBENCH_PROBE("Sweep", "worldforms-scenes", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BGSScenePhase::EndPhase against the phase's active / scriptEndRun / runEnd flags; BGSScene::SetCurrentActionComplete ends "
                           "a start-scene action the player plays, by type",
        },
        checkScenes);

    // ---------------------------------------------------------------------------------------------- locations
    namespace
    {
        static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kLocation) == 0x89);

        /**
         * SetLocationCleared on a location never cleared: false keeps both flags off, true sets cleared and everCleared,
         * false clears cleared alone (VR 0x365820 writes 0x134, ORs 0x135). Both are put back.
         */
        Check checkCleared(Context& ctx)
        {
            RE::BGSLocation* location = nullptr;
            for (auto* candidate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSLocation>()) {
                if (candidate && !candidate->cleared && !candidate->everCleared) {
                    location = candidate;
                    break;
                }
            }
            if (!location) {
                return "no location that was never cleared";
            }
            location->SetLocationCleared(false);
            const bool kept = !location->cleared && !location->everCleared;
            location->SetLocationCleared(true);
            const bool set = location->cleared && location->everCleared;
            location->SetLocationCleared(false);
            const bool unset = !location->cleared && location->everCleared;
            location->everCleared = false;
            ctx.note("cleared", std::format("location {:08X}: {} {} {}", location->GetFormID(), kept, set, unset));
            return kept && set && unset ? std::nullopt : Check{ "SetLocationCleared didn't set cleared / everCleared as it should" };
        }

        /**
         * AddNewSpecialRef on a placed (created) stimpak: the location's newSpecialRefs gets (type, its form ID), the
         * stimpak an ExtraLocation of the location and an ExtraLocationRefType (RTTI). The entry is taken out again.
         */
        Check checkSpecialRef(Context& ctx, RE::TESObjectREFR& a_ref)
        {
            auto& data = *RE::TESDataHandler::GetSingleton();
            auto& locations = data.GetFormArray<RE::BGSLocation>();
            auto& types = data.GetFormArray<RE::BGSLocationRefType>();
            auto* location = locations.empty() ? nullptr : locations.front();
            auto* type = types.empty() ? nullptr : types.front();
            if (!location || !type || !a_ref.extraList) {
                return "no location, location ref type or extra list";
            }
            location->AddNewSpecialRef(&a_ref, type);
            auto& special = location->newSpecialRefs;
            const auto entry = std::ranges::find_if(special, [&](const auto& a_entry) {
                return a_entry.first == type && a_entry.second == a_ref.GetFormID();
            });
            const bool listed = entry != special.end();
            if (listed) {
                special.erase(entry);
            }
            const auto* extraLocation = a_ref.extraList->GetByType(RE::EXTRA_DATA_TYPE::kLocation);
            const auto* extraType = a_ref.extraList->GetByType(RE::EXTRA_DATA_TYPE::kLocationRefType);
            const bool marked = className(extraLocation) == "ExtraLocation" && static_cast<const RE::ExtraLocation*>(extraLocation)->location == location &&
                                className(extraType) == "ExtraLocationRefType";
            ctx.note("special ref",
                std::format("location {:08X}, type {:08X}: listed {}, extras {} / {}",
                    location->GetFormID(),
                    type->GetFormID(),
                    listed,
                    className(extraLocation),
                    className(extraType)));
            return listed && marked ? std::nullopt : Check{ "AddNewSpecialRef didn't list the reference or mark it" };
        }

        Step checkLocations(Context& ctx)
        {
            auto& placed = ctx.state<Placed>();
            const auto ready = placeStimpaks(ctx, placed, 1);
            if (!ready) {
                return Step::next();
            }
            Check bad = *ready;
            if (!bad) {
                bad = checkCleared(ctx);
            }
            if (!bad) {
                bad = checkSpecialRef(ctx, *placed.references[0]);
            }
            return finish(ctx, placed, bad, "SetLocationCleared and AddNewSpecialRef hold");
        }
    }

    // A location cleared and put back; a placed stimpak made a special reference of a location
    REBENCH_PROBE("Sweep", "worldforms-locations", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "BGSLocation::SetLocationCleared (cleared, everCleared) and AddNewSpecialRef (newSpecialRefs, ExtraLocation, ExtraLocationRefType)",
        },
        checkLocations);

    // ---------------------------------------------------------------------------------------------- the sky
    namespace
    {
        using SkyFlag = RE::Sky::Flags;

        /**
         * ReleaseWeatherOverride with an override of the probe's: it is dropped and kReleaseWeatherOverride set (VR
         * 0x63E320, flags at VR 0x384); with none, the flags stay. On flat this runs CL's inline copy, not the binding.
         * Override and flags are put back.
         */
        Check checkWeatherOverride(Context& ctx, RE::Sky& a_sky)
        {
            auto& weathers = RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESWeather>();
            auto* weather = weathers.empty() ? nullptr : weathers.front();
            if (!weather) {
                return "no weather";
            }
            auto* const oldOverride = a_sky.overrideWeather;
            const auto oldFlags = a_sky.flags;
            a_sky.overrideWeather = weather;
            a_sky.flags.reset(SkyFlag::kReleaseWeatherOverride);
            a_sky.ReleaseWeatherOverride();
            const bool released = a_sky.overrideWeather == nullptr && a_sky.flags.all(SkyFlag::kReleaseWeatherOverride);
            a_sky.flags.reset(SkyFlag::kReleaseWeatherOverride);
            a_sky.ReleaseWeatherOverride();
            const bool untouched = a_sky.overrideWeather == nullptr && a_sky.flags.none(SkyFlag::kReleaseWeatherOverride);
            a_sky.overrideWeather = oldOverride;
            a_sky.flags = oldFlags;
            ctx.note("ReleaseWeatherOverride", std::format("released {}, no override left alone {}", released, untouched));
            return released && untouched ? std::nullopt : Check{ "ReleaseWeatherOverride didn't drop the override and set the flag" };
        }

        /**
         * SetCurrentClimate to another climate makes it current; null with a_force gives the default climate 0x15F (VR
         * 0x63DB8F). The first climate is put back when there was one.
         */
        Check checkClimate(Context& ctx, RE::Sky& a_sky)
        {
            auto* const old = a_sky.currentClimate;
            auto* defaultClimate = RE::TESForm::GetFormByID<RE::TESClimate>(DEFAULT_CLIMATE);
            RE::TESClimate* other = nullptr;
            for (auto* climate : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESClimate>()) {
                if (climate && climate != old && climate != defaultClimate) {
                    other = climate;
                    break;
                }
            }
            if (!other || !defaultClimate) {
                return "no second climate or no default climate";
            }
            a_sky.SetCurrentClimate(other, false);
            const bool set = a_sky.currentClimate == other;
            a_sky.SetCurrentClimate(nullptr, true);
            const bool defaulted = a_sky.currentClimate == defaultClimate;
            if (old) {
                a_sky.SetCurrentClimate(old, true);
            }
            ctx.note("SetCurrentClimate", std::format("{:08X} set {}, null gives the default {}, back to {:08X}", other->GetFormID(), set, defaulted, old ? old->GetFormID() : 0));
            return set && defaulted ? std::nullopt : Check{ "SetCurrentClimate didn't make the climate current" };
        }

        /**
         * A BSSimpleList node as the engine lays it out: the item, then the next node.
         */
        struct SoundNode
        {
            RE::SkySound* item;
            SoundNode* next;
        };

        static_assert(sizeof(SoundNode) == sizeof(RE::BSSimpleList<RE::SkySound*>));

        /**
         * ClearSounds(false) on the sky's sound list with an empty node of the probe's at its end: it releases the
         * sounds up to the first empty node, frees every node after the root and keeps the list (VR 0x6420D0).
         */
        Check checkSounds(Context& ctx, RE::Sky& a_sky)
        {
            auto* list = a_sky.skySoundList;
            if (!list) {
                return "the sky has no sound list";
            }
            auto* root = reinterpret_cast<SoundNode*>(list);
            auto* tail = root;
            std::uint32_t nodes = 0;
            while (tail->next) {
                tail = tail->next;
                ++nodes;
            }
            auto* added = static_cast<SoundNode*>(RE::malloc(sizeof(SoundNode)));
            if (!added) {
                return "no memory for a node";
            }
            added->item = nullptr;
            added->next = nullptr;
            tail->next = added;
            a_sky.ClearSounds(false);
            const bool cleared = a_sky.skySoundList == list && !root->item && !root->next;
            ctx.note("ClearSounds", std::format("{} nodes after the root before, the list kept and emptied {}", nodes + 1, cleared));
            return cleared ? std::nullopt : Check{ "ClearSounds(false) didn't empty the sound list" };
        }

        Step checkSky(Context& ctx)
        {
            auto* sky = RE::Sky::GetSingleton();
            if (!sky) {
                return Step::fail("no sky");
            }
            Check bad = checkWeatherOverride(ctx, *sky);
            if (!bad) {
                bad = checkClimate(ctx, *sky);
            }
            if (!bad) {
                bad = checkSounds(ctx, *sky);
            }
            return bad ? Step::fail(*bad) : Step::pass();
        }
    }

    // The sky's override released, its climate set and its sound list cleared, each read back from the sky's fields
    REBENCH_PROBE("Sweep", "worldforms-sky", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "Sky::ReleaseWeatherOverride (VR's binding), SetCurrentClimate (the default climate for null) and ClearSounds(false), read back "
                           "from overrideWeather, flags, currentClimate and skySoundList",
        },
        checkSky);

    // ---------------------------------------------------------------------------------------------- fade nodes
    namespace
    {
        /**
         * The renderer's frame count the culling steps read, and the LOD factor ShouldUpdate multiplies with (read off
         * OnVisibleFrameOnly and ShouldUpdate on all four exes).
         */
        std::int32_t frameCount()
        {
            static REL::Relocation<std::int32_t*> frame{ REL::RelocationID(734919, 2677788, 734919, 4784456) };
            return *frame;
        }

        float lodFactor()
        {
            static REL::Relocation<float*> factor{ REL::RelocationID(515159, 2677786, 515159, 4784454) };
            return *factor;
        }

        constexpr std::uint64_t FADED_IN = 1ull << 37;
        constexpr std::uint64_t ALWAYS_UPDATE = 1ull << 15;

        /**
         * The four culling steps on a fade node of the probe's own (BSFadeNode::Create, tested): OnVisibleFrameOnly
         * stores the frame count; OnVisibleFadeInOnly sets the fades to 1 and flag bit 37 for a node unseen for 20
         * frames and leaves a recent one; DetermineMeshLODLevel keeps the current level as previousMeshLODLevel and moves
         * meshLODFadingLevel; ShouldUpdate with scale 0 is factor * farDistSqr >= 0, and true with flag bit 15.
         */
        Step checkFadeNode(Context& ctx)
        {
            RE::NiPointer<RE::BSFadeNode> node{ RE::BSFadeNode::Create() };
            auto* camera = RE::Main::WorldRootCamera();
            if (!node || !camera) {
                return Step::fail("no fade node of the probe's or no world camera");
            }
            auto& data = node->GetFadeNodeRuntimeData();
            const auto frame = frameCount();
            data.frameCounter = -1000;
            node->OnVisibleFrameOnly();
            // the render thread may move the count on between the reads
            const bool counted = data.frameCounter >= frame && data.frameCounter <= frameCount();

            const auto resetFades = [&](const std::int32_t a_frame) {
                data.frameCounter = a_frame;
                data.currentFade = 0.0f;
                data.currentDecalFade = 0.0f;
                data.previousMaxA = 0.0f;
                node->flags.flags &= ~FADED_IN;
            };
            resetFades(frame - 100);
            node->OnVisibleFadeInOnly();
            const bool fadedIn = common::fEqual(data.currentFade, 1.0f) && common::fEqual(data.currentDecalFade, 1.0f) && common::fEqual(data.previousMaxA, 1.0f) &&
                                 (node->flags.flags & FADED_IN) != 0;
            resetFades(frame);
            node->OnVisibleFadeInOnly();
            const bool recentKept = common::fEqual(data.currentFade, 0.0f) && (node->flags.flags & FADED_IN) == 0;

            data.frameCounter = frame - 100;
            node->currentMeshLODLevel = 7;
            node->previousMeshLODLevel = 0;
            node->meshLODFadingLevel = 9;
            node->DetermineMeshLODLevel(1000.0f);
            const bool lod = node->previousMeshLODLevel == 7 && node->meshLODFadingLevel >= 0 && node->meshLODFadingLevel <= 4;
            ctx.note("mesh LOD", std::format("current {}, previous {}, fading {}", node->currentMeshLODLevel, node->previousMeshLODLevel, node->meshLODFadingLevel));

            const float factor = lodFactor();
            node->flags.flags &= ~ALWAYS_UPDATE;
            data.farDistSqr = 1.0f;
            const bool nearOne = node->ShouldUpdate(camera, 0.0f);
            data.farDistSqr = -1.0f;
            const bool farOne = node->ShouldUpdate(camera, 0.0f);
            node->flags.flags |= ALWAYS_UPDATE;
            const bool forced = node->ShouldUpdate(camera, 0.0f);
            const bool update = nearOne == (factor >= 0.0f) && farOne == (-factor >= 0.0f) && forced;
            ctx.note("ShouldUpdate", std::format("factor {}: {} for +1, {} for -1, {} with bit 15", factor, nearOne, farOne, forced));
            if (common::fEqual(factor, 0.0f)) {
                ctx.note("ShouldUpdate's factor", "0: the two distances don't tell apart");
            }
            ctx.note("frame", std::format("{}: stored {}, faded in {}, a recent one kept {}", frame, counted, fadedIn, recentKept));
            if (!counted || !fadedIn || !recentKept || !lod || !update) {
                return Step::fail(std::format("frame {}, fade in {}, recent kept {}, LOD {}, ShouldUpdate {}", counted, fadedIn, recentKept, lod, update));
            }
            return Step::pass();
        }
    }

    // A fade node of the probe's own through the culler's four steps, each read back from its fields
    REBENCH_PROBE("Sweep", "worldforms-fade-node", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "BSFadeNode::OnVisibleFrameOnly, OnVisibleFadeInOnly, DetermineMeshLODLevel and ShouldUpdate on a fade node of the probe's own, "
                           "against the frame count and LOD factor globals and the node's fields",
        },
        checkFadeNode);

    // ---------------------------------------------------------------------------------------------- texture, voice, decals
    namespace
    {
        /**
         * SetTextureName on the first TESTexture with a name: an eyes form's, else a menu icon's or a world space's map
         * (Fallout4.esm's one eyes form has no texture). textureName takes the new name, then the old.
         */
        Check checkTextureName(Context& ctx)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            RE::TESTexture* texture = nullptr;
            RE::TESForm* owner = nullptr;
            const auto take = [&](RE::TESForm* a_form, RE::TESTexture& a_texture) {
                const char* name = a_texture.textureName.c_str();
                if (!texture && name && *name) {
                    texture = &a_texture;
                    owner = a_form;
                }
            };
            for (auto* form : data->GetFormArray<RE::TESEyes>()) {
                if (form) {
                    take(form, *form);
                }
            }
            for (auto* form : data->GetFormArray<RE::BGSMenuIcon>()) {
                if (form) {
                    take(form, *form);
                }
            }
            for (auto* form : data->GetFormArray<RE::TESWorldSpace>()) {
                if (form) {
                    take(form, *form);
                }
            }
            if (!texture) {
                return "no eyes form, menu icon or world space with a texture";
            }
            const std::string old = texture->textureName.c_str();
            constexpr std::string_view MINE = "REBench\\SweepTexture.dds";
            texture->SetTextureName(MINE.data());
            const std::string set = texture->textureName.c_str(); // a copy: the pool's string may go once the old name is back
            const bool changed = set == MINE;
            texture->SetTextureName(old.c_str());
            ctx.note("texture", std::format("form {:08X} (type {}) '{}': set '{}'", owner->GetFormID(), static_cast<int>(owner->GetFormType()), old, set));
            return changed && std::string_view(texture->textureName.c_str()) == old ? std::nullopt : Check{ "SetTextureName didn't set textureName" };
        }

        /**
         * GetAudioFullPath for a Fallout4.esm info and a voice type: "Data\Sound\Voice\<file>\<voice type>\<name>.<ext>"
         * (VR 0x5FDEE0 and its builder 0x5FE420), where the name is GetAudioFileName's (tested) and the voice type's its
         * editor ID; false with no voice type.
         */
        Check checkVoicePath(Context& ctx)
        {
            auto& data = *RE::TESDataHandler::GetSingleton();
            RE::BGSVoiceType* voice = nullptr;
            for (auto* candidate : data.GetFormArray<RE::BGSVoiceType>()) {
                if (candidate && std::strlen(candidate->GetFormEditorID()) > 0) {
                    voice = candidate;
                    break;
                }
            }
            if (!voice) {
                return "no voice type with an editor ID";
            }
            RE::TESResponse response{};
            response.data.responseID = 2;
            for (auto* topic : data.GetFormArray<RE::TESTopic>()) {
                if (!topic || !topic->topicInfos || topic->numTopicInfos == 0) {
                    continue;
                }
                auto* info = topic->topicInfos[0];
                const auto* file = info ? info->GetFile(0) : nullptr;
                // the path names the file whose index the form ID has: one whose first file is another (an override) tells nothing
                if (!info || info->dataInfo || (info->GetFormID() >> 24) != 0 || !file || file->GetCompileIndex() != 0) {
                    continue;
                }
                char name[260] = {};
                response.GetAudioFileName(name, topic, info, false);
                char path[260] = {};
                const bool made = response.GetAudioFullPath(path, voice, topic, info);
                char none[260] = {};
                const bool withoutVoice = response.GetAudioFullPath(none, nullptr, topic, info);
                const auto expected = std::format("Data\\Sound\\Voice\\{}\\{}\\{}.", file->GetFilename(), voice->GetFormEditorID(), name);
                const std::string_view got = path;
                ctx.note("voice path", std::format("'{}'", got));
                if (!made || withoutVoice || !got.starts_with(expected) || got.size() <= expected.size()) {
                    return std::format("GetAudioFullPath gave {} '{}', not '{}<ext>' (without a voice type {})", made, got, expected, withoutVoice);
                }
                return std::nullopt;
            }
            return "no Fallout4.esm topic info to check";
        }

        /**
         * The decal manager the singleton gives is one: its constructor (VR 0x186B90, flat alike) stores itself in the
         * global and puts its skinned-decal queue's vtable at 0x80, whose RTTI names it (the manager has no vtable).
         */
        Check checkDecalManager(Context& ctx)
        {
            const auto* manager = RE::BGSDecalManager::GetSingleton();
            const auto rtti = manager ? re::rttiName(reinterpret_cast<const std::byte*>(manager) + 0x80) : std::nullopt;
            ctx.note("decal queue", rtti ? rtti->name : "no RTTI");
            if (!rtti || !rtti->decorated.contains("PendingSkinnedDecal@BGSDecalManager")) {
                return "the decal manager singleton has no skinned-decal queue at 0x80";
            }
            return std::nullopt;
        }

        Step checkNamesAndPaths(Context& ctx)
        {
            Check bad = checkTextureName(ctx);
            if (!bad) {
                bad = checkVoicePath(ctx);
            }
            if (!bad) {
                bad = checkDecalManager(ctx);
            }
            return bad ? Step::fail(*bad) : Step::pass();
        }
    }

    // A texture name set and put back, a voice file's path, the decal manager by its queue's RTTI
    REBENCH_PROBE("Sweep", "worldforms-names-paths", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 10,
            .description = "TESTexture::SetTextureName on a named texture: eyes, menu icon or world space map (put back); TESResponse::GetAudioFullPath "
                           "against GetAudioFileName and the voice "
                           "type's editor ID; BGSDecalManager::GetSingleton by its skinned-decal queue's RTTI",
        },
        checkNamesAndPaths);

    // ---------------------------------------------------------------------------------------------- workshop without workshop mode
    namespace
    {
        /**
         * GetBuildCount outside workshop mode: the wire node (Workshop::WireNode) answers 999 and leaves the stored count
         * alone; a node of the probe's own with no recipe or form answers 0 and zeroes it (999 in god mode), VR 0x216590.
         */
        Check checkBuildCount(Context& ctx)
        {
            static REL::Relocation<RE::Workshop::WorkshopMenuNode*> wireNode{ REL::RelocationID(450339, 2690085, 450339, 4797373) };
            const bool god = RE::PlayerCharacter::GetSingleton()->IsGodMode();
            std::uint32_t wireStored = 5;
            const auto wire = wireNode->GetBuildCount(wireStored);
            const auto own = std::make_unique<RE::Workshop::WorkshopMenuNode>();
            std::uint32_t ownStored = 5;
            const auto count = own->GetBuildCount(ownStored);
            ctx.note("build counts", std::format("wire node {} ({}), own node {} ({}), god mode {}", wire, wireStored, count, ownStored, god));
            const bool ownRight = god ? count == 999 : count == 0 && ownStored == 0;
            return wire == 999 && wireStored == 5 && ownRight ? std::nullopt : Check{ "GetBuildCount: the wire node or an empty node gave the wrong count" };
        }

        /**
         * CollectScrapRewards on a placed misc item with components: each reward is a component's scrap item (or the
         * component) from the item's componentData, with a count of at least 1 (VR 0x237C70 reads componentData at
         * 0x158; AdjustScrapComponentCount may lower a count).
         */
        Check checkScrapRewards(Context& ctx, RE::TESObjectREFR& a_junk, RE::TESObjectMISC& a_misc)
        {
            std::map<const RE::TESForm*, std::uint32_t> expected;
            for (const auto& [form, count] : *a_misc.componentData) {
                if (form && form->GetFormType() == RE::ENUM_FORM_ID::kCMPO && count.i > 0) {
                    const auto* component = static_cast<const RE::BGSComponent*>(form);
                    expected[component->scrapItem ? static_cast<const RE::TESForm*>(component->scrapItem) : form] += count.i;
                }
            }
            RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>> rewards;
            RE::Workshop::CollectScrapRewards(a_junk, rewards);
            std::string got;
            bool fits = !rewards.empty();
            for (const auto& [item, count] : rewards) {
                got += std::format(" {:08X} x{}", item ? item->GetFormID() : 0, count);
                const auto it = expected.find(item);
                fits = fits && it != expected.end() && count >= 1 && count <= it->second;
            }
            ctx.note("scrap", std::format("misc {:08X}, {} components expected; rewards{}", a_misc.GetFormID(), expected.size(), got));
            return fits ? std::nullopt : Check{ "CollectScrapRewards gave no reward or one that isn't the item's components" };
        }

        /**
         * A misc item whose components (all BGSComponent) have scrap items.
         */
        RE::TESObjectMISC* junkItem()
        {
            for (auto* misc : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectMISC>()) {
                if (!misc || !misc->componentData || misc->componentData->empty() || std::strlen(misc->GetModel()) == 0) {
                    continue;
                }
                const bool scraps = std::ranges::all_of(*misc->componentData, [](const auto& a_entry) {
                    return a_entry.first && a_entry.first->GetFormType() == RE::ENUM_FORM_ID::kCMPO && static_cast<const RE::BGSComponent*>(a_entry.first)->scrapItem;
                });
                if (scraps) {
                    return misc;
                }
            }
            return nullptr;
        }

        struct Junk
        {
            Placed placed;
            RE::TESObjectMISC* misc = nullptr;
        };

        Step checkWorkshopItems(Context& ctx)
        {
            auto& junk = ctx.state<Junk>();
            if (ctx.step() == 0) {
                junk.misc = junkItem();
                auto reference = junk.misc ? placeOwn(ctx, *junk.misc, 0.0f) : RE::NiPointer<RE::TESObjectREFR>();
                if (!reference) {
                    return Step::fail(junk.misc ? "the misc item wasn't placed" : "no misc item with scrap components");
                }
                junk.placed.references.push_back(std::move(reference));
                return Step::next();
            }
            if (ctx.step() < PLACING_FRAMES) {
                return Step::next();
            }
            Check bad = checkBuildCount(ctx);
            if (!bad) {
                bad = checkScrapRewards(ctx, *junk.placed.references[0], *junk.misc);
            }
            return finish(ctx, junk.placed, bad, "GetBuildCount and CollectScrapRewards hold outside workshop mode");
        }
    }

    // The workshop's build count of the wire node and of an empty node; the scrap rewards of a placed junk item
    REBENCH_PROBE("Sweep", "worldforms-workshop-items", Safety::Mutating,
        {
            .kind = Kind::Call,
            .needs = { "world" },
            .frameBudget = 30,
            .description = "Workshop::WorkshopMenuNode::GetBuildCount (999 for the wire node, 0 for an empty one) and Workshop::CollectScrapRewards "
                           "(a placed misc item's components' scrap items) outside workshop mode",
        },
        checkWorkshopItems);
}
